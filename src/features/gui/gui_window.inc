/* The window keeps its own PNG pixels, independent of the image variable. */
static Word make_icon(GuiRuntime *g,GuiImage *p,int small)
{
    Word metric=LOOKUP(g->user,GetSystemMetricsForDpi);
    int index=small?49:11;
    int size=metric?API(metric,int,int,Uint)(index,ui_dpi(g)):USER(GetSystemMetrics,int,int)(index);
    if (size<=0 || size>1024) return 0;
    GuiSurface s={0};
    if (!prepare_surface(g,&s,size,size)) return 0;
    Word side=p->width>p->height?p->width:p->height;
    int w=(p->width*size+side-1)/side,h=(p->height*size+side-1)/side;
    for (int y=0;y<h;y++) for (int x=0;x<w;x++)
        s.pixels[(y+(size-h)/2)*size+x+(size-w)/2]=p->pixels[y*p->height/h*p->width+x*p->width/w];
    API(g->graphics.SelectObject,Word,Word,Word)(s.dc,s.original);
    s.original=0;
    struct { Uint icon,x,y; Word mask,color; } info={.icon=1,.color=s.bitmap};
    info.mask=API(LOOKUP(g->gdi,CreateBitmap),Word,int,int,Uint,Uint,Word)(size,size,1,1,0);
    Word result=info.mask?USER(CreateIconIndirect,Word,void*)(&info):0;
    if (info.mask) API(g->graphics.DeleteObject,int,Word)(info.mask);
    release_surface(g,&s);
    return result;
}

static int exchange_icons(GuiRuntime *g,GuiImage *p)
{
    Word big=0,small=0;
    if (p) {
        if (load_graphics(g) || !(big=make_icon(g,p,0))) return 0;
        if (!(small=make_icon(g,p,1))) {
            USER(DestroyIcon,int,Word)(big);
            return 0;
        }
    }
    USER(SendMessageW,Word,Word,Uint,Word,Word)(g->hwnd,0x80,1,big);
    USER(SendMessageW,Word,Word,Uint,Word,Word)(g->hwnd,0x80,0,small);
    if (g->icon_big) USER(DestroyIcon,int,Word)(g->icon_big);
    if (g->icon_small) USER(DestroyIcon,int,Word)(g->icon_small);
    g->icon_big=big;
    g->icon_small=small;
    return 1;
}

static void style_control(GuiRuntime *g,Ui *c)
{
    if (!c->hwnd || !g->gdi) return;
    Word theme=g->theme_lib?LOOKUP(g->theme_lib,SetWindowTheme):0;
    if (theme && c->kind!=UI_PLOT)
        API(theme,int,Word,const Wide*,Word)(c->hwnd,g->dark?W("DarkMode_Explorer"):NULL,0);
    SEND(c,0x30,g->ui_font?g->ui_font:API(LOOKUP(g->gdi,GetStockObject),Word,int)(17),1);
}

static int system_dark(GuiRuntime *g)
{
    Word adv=load(g,W("advapi32.dll"));
    if (!adv) return 0;
    Word query=LOOKUP(adv,RegGetValueW);
    Uint light=1,size=sizeof(light);
    if (query) API(query,int,Word,const Wide*,const Wide*,Uint,Word,Uint*,Uint*)
        ((Word)(int64_t)(int)0x80000001,W("Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
         W("AppsUseLightTheme"),16,0,&light,&size);
    API(LOOKUP(g->kernel,FreeLibrary),int,Word)(adv);
    return !light;
}

static void refresh_theme(GuiRuntime *g)
{
    if (g->applying_theme || !g->hwnd) return;
    g->applying_theme=1;
    if (!g->theme_lib) g->theme_lib=load(g,W("uxtheme.dll"));
    if (!g->dwm) g->dwm=load(g,W("dwmapi.dll"));
    if (!g->gdi) g->gdi=load(g,W("gdi32.dll"));
    struct { Uint size,flags; Word scheme; } hc={.size=sizeof(hc)};
    int allow=USER(SystemParametersInfoW,int,Uint,Uint,void*,Uint)(0x42,sizeof(hc),&hc,0) && !(hc.flags&1);
    g->dark=allow && (g->theme==2 || (!g->theme && system_dark(g)));
    Word attr=g->dwm?LOOKUP(g->dwm,DwmSetWindowAttribute):0;
    if (attr) API(attr,int,Word,Uint,int*,Uint)(g->hwnd,20,&g->dark,4);
    Word old=g->ui_font;
    if (g->gdi) {
        if (g->dark && !g->dark_brush)
            g->dark_brush=API(LOOKUP(g->gdi,CreateSolidBrush),Word,Uint)(0x202020);
        /* NONCLIENTMETRICSW.lfMessageFont */
        Uint metrics[126]={sizeof(metrics)};
        Word get=LOOKUP(g->user,SystemParametersInfoForDpi);
        if (get && API(get,int,Uint,Uint,void*,Uint,Uint)(41,sizeof(metrics),metrics,0,ui_dpi(g)))
            g->ui_font=API(LOOKUP(g->gdi,CreateFontIndirectW),Word,void*)(metrics+102);
    }
    for (Ui *c=g->first;c;c=c->next) style_control(g,c);
    if (old && old!=g->ui_font) API(LOOKUP(g->gdi,DeleteObject),int,Word)(old);
    if (g->first) control_layout(g);
    USER(RedrawWindow,int,Word,Word,Word,Uint)(g->hwnd,0,0,0x85);
    g->applying_theme=0;
}

static void release_appearance(GuiRuntime *g)
{
    remove_notice(g);
    if (g->icon_big) USER(DestroyIcon,int,Word)(g->icon_big);
    if (g->icon_small) USER(DestroyIcon,int,Word)(g->icon_small);
    gui_free(g,g->icon_source);
    g->icon_source=NULL;
    if (g->dark_brush) API(LOOKUP(g->gdi,DeleteObject),int,Word)(g->dark_brush);
    if (g->ui_font) API(LOOKUP(g->gdi,DeleteObject),int,Word)(g->ui_font);
    g->icon_small=g->icon_big=g->dark_brush=g->ui_font=0;
    g->theme=g->dark=g->layered=g->topmost=0;
}

static int primary_size(GuiRuntime *g,int height)
{
    Word set=LOOKUP(g->user,SetThreadDpiAwarenessContext);
    Word prior=set?API(set,Word,Word)(-4):0;
    if (set && !prior) prior=API(set,Word,Word)(-3);
    struct { Uint size; Rect monitor,work; Uint flags; } info={.size=sizeof(info)};
    Word mon=USER(MonitorFromPoint,Word,Word,Uint)(0,1);
    int n=USER(GetMonitorInfoW,int,Word,void*)(mon,&info)?
        (height?info.monitor.bottom-info.monitor.top:info.monitor.right-info.monitor.left):
        USER(GetSystemMetrics,int,int)(height);
    if (prior) API(set,Word,Word)(prior);
    g->result=n;
    return n>0?0:failure(g,ERROR_WINDOW_OPERATION,"GetMonitorInfoW");
}

#pragma GCC push_options
#pragma GCC target("sse2")
static int set_opacity(GuiRuntime *g,Word value)
{
    double d=real(value);
    if (!finite_real(d) || d<0 || d>1) return failure(g,ERROR_WINDOW_OPERATION,"opacity");
    Uint alpha=(Uint)(d*255+0.5);
    Uint style=USER(GetWindowLongW,Uint,Word,int)(g->hwnd,-20);
    int add=d<1 && !(style&0x80000);
    if (add) {
        USER(SetWindowLongW,Uint,Word,int,Uint)(g->hwnd,-20,style|0x80000);
        if (!(USER(GetWindowLongW,Uint,Word,int)(g->hwnd,-20)&0x80000)) goto bad;
    }
    if (d==1 && g->layered) {
        if (!USER(SetWindowLongW,Uint,Word,int,Uint)(g->hwnd,-20,style&~0x80000)) goto bad;
        g->layered=0;
        USER(RedrawWindow,int,Word,Word,Word,Uint)(g->hwnd,0,0,0x485);
    } else if ((d<1 || (style&0x80000)) &&
        !USER(SetLayeredWindowAttributes,int,Word,Uint,Uint,Uint)(g->hwnd,0,alpha,2)) {
        if (add) USER(SetWindowLongW,Uint,Word,int,Uint)(g->hwnd,-20,style);
        goto bad;
    }
    if (add) g->layered=1;
    g->opacity=value;
    return 0;
bad:
    return failure(g,ERROR_WINDOW_OPERATION,"SetLayeredWindowAttributes");
}
#pragma GCC pop_options

static int window_request(GuiRuntime *g,const GuiRequest *q)
{
    if (q->id==BI_GUI_SCREEN_WIDTH || q->id==BI_GUI_SCREEN_HEIGHT)
        return primary_size(g,q->id==BI_GUI_SCREEN_HEIGHT);
    Word hwnd=g->hwnd;
    if (!hwnd) return failure(g,ERROR_WINDOW_OPERATION,0);
    Word value=ARG(0,0);
    switch (q->id) {
    case BI_GUI_NOTIFY: return post_notice(g,q);
    case UI_ICON: {
        GuiImage *src=(GuiImage *)value,*copy=NULL;
        if (src) {
            Word n=sizeof(*src)+src->width*src->height*4;
            copy=gui_alloc(g,n);
            if (!copy) return failure(g,ERROR_WINDOW_OPERATION,"VirtualAlloc");
            for (Word i=0;i<n;i++) ((unsigned char*)copy)[i]=((unsigned char*)src)[i];
        }
        if (!exchange_icons(g,copy)) {
            gui_free(g,copy);
            return failure(g,ERROR_WINDOW_OPERATION,"CreateIconIndirect");
        }
        gui_free(g,g->icon_source);
        g->icon_source=copy;
        break;
    }
    case UI_THEME:
        if (q->mask) { g->theme=value; refresh_theme(g); }
        g->result=g->theme;
        break;
    case UI_OPACITY:
        if (q->mask) return set_opacity(g,value);
        g->result=g->opacity;
        break;
    case UI_TOPMOST:
        if (q->mask) {
            if (!USER(SetWindowPos,int,Word,Word,int,int,int,int,Uint)(hwnd,value?-1:-2,0,0,0,0,0x13))
                return failure(g,ERROR_WINDOW_OPERATION,"SetWindowPos");
            g->topmost=value;
        }
        g->result=g->topmost;
        break;
    case UI_MINIMIZE:
        if (!USER(IsIconic,int,Word)(hwnd)) USER(ShowWindow,int,Word,int)(hwnd,6);
        break;
    case UI_MAXIMIZE:
        if (g->fullscreen && set_fullscreen(g,0)) return ERROR_WINDOW_OPERATION;
        USER(ShowWindow,int,Word,int)(hwnd,3);
        break;
    case UI_RESTORE:
        if (USER(IsIconic,int,Word)(hwnd)) USER(ShowWindow,int,Word,int)(hwnd,9);
        else {
            if (g->fullscreen && set_fullscreen(g,0)) return ERROR_WINDOW_OPERATION;
            if (USER(IsZoomed,int,Word)(hwnd)) USER(ShowWindow,int,Word,int)(hwnd,9);
        }
        break;
    default: return failure(g,ERROR_WINDOW_OPERATION,0);
    }
    return 0;
}

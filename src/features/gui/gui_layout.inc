static int ui_max(int a,int b) { return a>b?a:b; }
static int ui_scale(GuiRuntime *g,int size)
{
    return ((int64_t)size*g->dpi+48)/96;
}
static int ui_dpi(GuiRuntime *g)
{
    if (!g->dpi) {
        Word fn=LOOKUP(g->user,GetDpiForWindow);
        g->dpi=fn?API(fn,Uint,Word)(g->hwnd):96;
        if (!g->dpi) g->dpi=96;
    }
    return g->dpi;
}
#pragma GCC push_options
#pragma GCC target("sse2")
static Word scale_bits(int dpi) { return ((union {double d;Word w;}){.d=dpi/96.0}).w; }
#pragma GCC pop_options

static int control_place(GuiRuntime *g,Ui *c,const GuiRequest *q)
{
    Ui *p=c->parent;
    c->gap=ARG(25,8); c->pad=ARG(24,0);
    c->grow=ARG(19,0);
    c->row=ARG(20,-1); c->col=ARG(21,-1);
    c->rs=ARG(22,1); c->cs=ARG(23,1);
    if (c->gap<0 || c->pad<0 || c->gap>65535 || c->pad>65535 ||
        c->grow<0 || c->grow>1000 || (c->grow && (c->absolute || (p && p->kind==UI_ROW?c->width:c->height)))) return 0;
    if (c->kind==UI_GRID) {
        c->rows=ARG(0,0); c->cols=ARG(1,0);
        if (c->rows<1 || c->cols<1 || (Word)c->rows*c->cols>4096) return 0;
        c->cells=gui_alloc(g,c->rows*c->cols);
        c->tracks=gui_alloc(g,4*(c->rows+c->cols));
        if (!c->cells || !c->tracks) return 0;
    }
    if (c->absolute || !p || p->kind!=UI_GRID) return !(q->mask&0xf00000);
    if (c->grow || c->rs<1 || c->cs<1 || c->rs>p->rows || c->cs>p->cols) return 0;
    if (!(q->mask&0xf00000)) {
        int i=0;
        while (i<p->rows*p->cols && p->cells[i]) i++;
        c->row=i/p->cols; c->col=i%p->cols;
    }
    if (c->row<0 || c->col<0 || c->row>p->rows-c->rs || c->col>p->cols-c->cs) return 0;
    for (int i=0;i<c->rs;i++) for (int j=0;j<c->cs;j++)
        if (p->cells[(c->row+i)*p->cols+c->col+j]) return 0;
    return 1;
}
static int sum_tracks(int *a,int start,int count,int gap)
{
    int n=count?(count-1)*gap:0;
    for (int i=0;i<count;i++) n+=a[start+i];
    return n;
}
static void expand_tracks(int *a,int count,int extra)
{
    if (extra>0) for (int i=0;i<count;i++) a[i]+=extra/count+(i<extra%count);
}
static void measure(GuiRuntime *g,Ui *p)
{
    int w=0,h=0,n=0;
    p->weight=0;
    if (p->tracks) for (int i=0;i<p->rows+p->cols;i++) p->tracks[i]=0;
    for (Ui *c=p->child;c;c=c->sibling) {
        if (c->kind==UI_MENU || c->kind==UI_STATUS || (!c->visible && p->kind!=UI_GRID) || c->absolute) continue;
        if (p->kind==UI_GRID) {
            int *x=p->tracks+c->col,*y=p->tracks+p->cols+c->row;
            expand_tracks(x,c->cs,c->mw-sum_tracks(x,0,c->cs,p->gap));
            expand_tracks(y,c->rs,c->mh-sum_tracks(y,0,c->rs,p->gap));
        } else if (p->kind==UI_ROW) {
            w+=c->mw+(n?p->gap:0); h=ui_max(h,c->mh);
        } else {
            w=ui_max(w,c->mw); h+=c->mh+(n?p->gap:0);
        }
        n++; p->weight+=c->grow;
    }
    if (p->kind==UI_GRID) {
        w=sum_tracks(p->tracks,0,p->cols,p->gap);
        h=sum_tracks(p->tracks,p->cols,p->rows,p->gap);
    } else if (!p->child && p->hwnd) {
        w=160; h=32;
        if (p->kind==UI_LABEL || p->kind==UI_BUTTON || p->kind==UI_RADIO || p->kind==UI_CHECKBOX) {
            Wide *s=control_text(g,p);
            int size[2]={0,0};
            Word dc=USER(GetDC,Word,Word)(p->hwnd);
            if (s && dc) {
                Word select=LOOKUP(g->gdi,SelectObject);
                Word old=g->ui_font?API(select,Word,Word,Word)(dc,g->ui_font):0;
                API(LOOKUP(g->gdi,GetTextExtentPoint32W),int,Word,Wide*,int,int*)(dc,s,wide_length(s),size);
                if (old) API(select,Word,Word,Word)(dc,old);
            }
            if (dc) USER(ReleaseDC,int,Word,Word)(p->hwnd,dc);
            gui_free(g,s);
            w=ui_max(p->kind==UI_LABEL?1:80,size[0]*96/g->dpi+(p->kind==UI_LABEL?4:24));
            h=p->kind==UI_LABEL?24:32;
        }
    }
    if (p->kind==UI_PLOT) { w=480; h=300; }
    if (p->kind==UI_TABLE) { w=400; h=240; }
    if (p->kind==UI_TABS) { w=320; h=240; }
    p->nw=w+2*p->pad; p->nh=h+2*p->pad;
    p->mw=p->width?p->width:p->nw; p->mh=p->height?p->height:p->nh;
}
static void arrange(GuiRuntime *g,Ui *p,int visible,int enabled)
{
    int row=p->kind==UI_ROW,space=ui_max(0,row?p->w-p->nw:p->h-p->nh);
    int pos=p->pad,total=0;
    if (p->kind==UI_GRID) {
        expand_tracks(p->tracks,p->cols,p->w-p->nw);
        expand_tracks(p->tracks+p->cols,p->rows,p->h-p->nh);
    }
    for (Ui *c=p->child;c;c=c->sibling) {
        if (c->kind==UI_MENU || c->kind==UI_ITEM || c->kind==UI_STATUS) continue;
        int show=visible && c->visible,active=enabled && c->enabled && !c->busy;
        int w=c->mw,h=c->mh,x=p->pad,y=p->pad;
        if (c->kind==UI_PAGE) {
            show=show && p->selected==c->index;
            x=4; y=28; w=p->w-8; h=p->h-32;
        } else if (c->absolute) { x=c->left; y=c->top; }
        else if (p->kind==UI_GRID) {
            int *a=p->tracks,*b=p->tracks+p->cols;
            x+=sum_tracks(a,0,c->col,p->gap)+(c->col?p->gap:0);
            y+=sum_tracks(b,0,c->row,p->gap)+(c->row?p->gap:0);
            if (!c->width) w=sum_tracks(a,c->col,c->cs,p->gap);
            if (!c->height) h=sum_tracks(b,c->row,c->rs,p->gap);
        } else if (c->visible) {
            int extra=0;
            if (c->grow) {
                extra=((Word)space*(total+c->grow))/p->weight-((Word)space*total)/p->weight;
                total+=c->grow;
            }
            if (row) { x=pos; w+=extra; pos+=w+p->gap; if (!c->height) h=p->h-2*p->pad; }
            else { y=pos; h+=extra; pos+=h+p->gap; if (!c->width) w=p->w-2*p->pad; }
        }
        c->x=x; c->y=y; c->w=ui_max(1,w); c->h=ui_max(1,h);
        c->ax=p->ax+x; c->ay=p->ay+y;
        if (c->hwnd) {
            int l=ui_scale(g,c->ax),t=ui_scale(g,c->ay);
            int width=ui_scale(g,c->ax+c->w)-l,height=ui_scale(g,c->ay+c->h)-t;
            if (c->surface) plot_resize(g,c,width,height);
            USER(MoveWindow,int,Word,int,int,int,int,int)(c->hwnd,l,t,width,height+(c->kind==UI_DROPDOWN?180:0),1);
            USER(ShowWindow,int,Word,int)(c->hwnd,show?8:0);
            USER(EnableWindow,int,Word,int)(c->hwnd,active);
        }
        if (c->child) arrange(g,c,show,active);
    }
}
static void control_layout(GuiRuntime *g)
{
    if (!g->first || g->layout_busy || !g->width || !g->height) return;
    g->layout_busy=1;
    ui_dpi(g);
    Ui root={0};
    root.pad=g->pad; root.gap=g->gap; root.child=g->first;
    for (Ui *c=g->last;c;c=c->prev) measure(g,c);
    measure(g,&root);
    for (int pass=0;pass<2;pass++) {
        int view[]={g->width*96/g->dpi,g->height*96/g->dpi};
        if (g->status && g->status->visible) view[1]=ui_max(0,view[1]-24);
        int size[]={root.nw,root.nh};
        for (int i=0;i<2;i++) {
            int info[]={28,7,0,ui_max(size[i]-1,0),view[i],g->scroll[i],0};
            g->scroll[i]=USER(SetScrollInfo,int,Word,int,int*,int)(g->hwnd,i,info,1);
        }
        root.w=ui_max(view[0],root.nw); root.h=ui_max(view[1],root.nh);
    }
    root.ax=-g->scroll[0]; root.ay=-g->scroll[1];
    arrange(g,&root,1,1);
    if (g->status) {
        Word bar=g->status->hwnd;
        USER(ShowWindow,int,Word,int)(bar,g->status->visible?8:0);
        USER(MoveWindow,int,Word,int,int,int,int,int)(bar,0,g->height-ui_scale(g,24),g->width,ui_scale(g,24),1);
    }
    g->layout_busy=0;
}
static void layout_scroll(GuiRuntime *g,int axis,Word wp)
{
    int code=wp&65535;
    if (code<4) g->scroll[axis]+=(code%2?1:-1)*(code<2?16:128);
    else if (code==4 || code==5) {
        int info[]={28,16,0,0,0,0,0};
        USER(GetScrollInfo,int,Word,int,int*)(g->hwnd,axis,info);
        g->scroll[axis]=info[6];
    }
    control_layout(g);
}

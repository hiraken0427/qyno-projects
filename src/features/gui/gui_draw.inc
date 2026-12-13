/* Rendering never points into the QYNO heap. Only completed surfaces can be
 * painted by a nested message loop while another frame is under construction. */
#define GDI(name,ret,...) API(g->graphics.name,ret,__VA_ARGS__)

static int load_graphics(GuiRuntime *g)
{
    static const Wide name[] = {'g','d','i','3','2','.','d','l','l',0};
    if (g->graphics.FillRect) return 0;
    if (!g->gdi) g->gdi = load(g,name);
    if (!g->gdi) return failure(g,ERROR_RUNTIME_DLL_LOAD,"gdi32.dll");
#define RESOLVE(module,fn) if (!(g->graphics.fn = LOOKUP(module,fn))) \
    return failure(g,ERROR_RUNTIME_DLL_SYMBOL,#fn);
#define RESOLVE_GDI(fn) RESOLVE(g->gdi,fn)
    GUI_GDI_FUNCTIONS(RESOLVE_GDI)
    RESOLVE(g->user,InvalidateRect)
    RESOLVE(g->user,SystemParametersInfoW)
    RESOLVE(g->user,FillRect)
#undef RESOLVE_GDI
#undef RESOLVE
    return 0;
}

static int draw_error(GuiRuntime *g, const char *reason)
{
    g->drawing.invalid = 1;
    int code = failure(g,ERROR_WINDOW_OPERATION,NULL);
    append(g," - ");
    append(g,reason);
    return code;
}

static void release_surface(GuiRuntime *g, GuiSurface *s)
{
    if (s->original) GDI(SelectObject,Word,Word,Word)(s->dc,s->original);
    if (s->dc) GDI(DeleteDC,int,Word)(s->dc);
    if (s->bitmap) GDI(DeleteObject,int,Word)(s->bitmap);
    *s = (GuiSurface){0};
}

static void release_drawing(GuiRuntime *g)
{
    release_surface(g,&g->drawing.back);
    release_surface(g,&g->drawing.front);
    g->drawing = (GuiDrawing){0};
}

static int prepare_surface(GuiRuntime *g, GuiSurface *s, int width, int height)
{
    if (s->dc && s->width == width && s->height == height) return 1;
    release_surface(g,s);
    if ((Word)width * height > UINT32_MAX / 4) return 0;

    /* BITMAPINFOHEADER, top-down, 32 bits per pixel, BI_RGB. */
    Uint header[10] = {40,(Uint)width,(Uint)-height,1 | (32 << 16)};
    void *pixels = NULL;
    s->dc = GDI(CreateCompatibleDC,Word,Word)(0);
    if (!s->dc) return 0;
    s->bitmap = GDI(CreateDIBSection,Word,Word,Uint *,Uint,void **,Word,Uint)
        (s->dc,header,0,&pixels,0,0);
    if (s->bitmap) s->original = GDI(SelectObject,Word,Word,Word)(s->dc,s->bitmap);
    s->pixels = pixels;
    if (!s->original || !pixels) {
        release_surface(g,s);
        return 0;
    }
    s->width = width;
    s->height = height;
    return 1;
}

static Uint color_ref(Uint rgb)
{
    return ((rgb & 255) << 16) | (rgb & 0xff00) | (rgb >> 16);
}

static int solid(GuiRuntime *g, Word dc, Rect r, Uint color)
{
    if (r.left >= r.right || r.top >= r.bottom) return 1;
    Word brush = GDI(GetStockObject,Word,int)(18); /* DC_BRUSH */
    return brush && GDI(SetDCBrushColor,Uint,Word,Uint)(dc,color) != UINT32_MAX &&
           GDI(FillRect,int,Word,Rect *,Word)(dc,&r,brush);
}

static int paint_frame(GuiRuntime *g, Word dc)
{
    GuiSurface *s = &g->drawing.front;
    int w = (int)g->width, h = (int)g->height;
    GuiView v = g->view;
    if (v.mode != GUI_SCALE_dynamic) {
        int sw = (int)v.scaled_width, sh = (int)v.scaled_height;
        if (!sw || !sh) return 1;
        if (!solid(g,dc,(Rect){0,0,w,v.y},0) ||
            !solid(g,dc,(Rect){0,v.y+sh,w,h},0) ||
            !solid(g,dc,(Rect){0,v.y,v.x,v.y+sh},0) ||
            !solid(g,dc,(Rect){v.x+sw,v.y,w,v.y+sh},0)) return 0;
        return GDI(SetStretchBltMode,int,Word,int)(dc,3) && /* COLORONCOLOR */
               GDI(StretchBlt,int,Word,int,int,int,int,Word,int,int,int,int,Uint)
                   (dc,v.x,v.y,sw,sh,s->dc,0,0,s->width,s->height,0x00cc0020);
    }
    int x = w < s->width ? w : s->width;
    int y = h < s->height ? h : s->height;
    if (!x || !y) return 1;
    return solid(g,dc,(Rect){x,0,w,h},s->background) &&
           solid(g,dc,(Rect){0,y,x,h},s->background) &&
           GDI(BitBlt,int,Word,int,int,int,int,Word,int,int,Uint)
               (dc,0,0,x,y,s->dc,0,0,0x00cc0020); /* SRCCOPY */
}

static int begin_drawing(GuiRuntime *g, Word background)
{
    GuiDrawing *d = &g->drawing;
    if (d->active) return draw_error(g,"draw");
    if (background > 0xffffff) return draw_error(g,"0 <= background <= 0xFFFFFF");
    int error = load_graphics(g);
    if (error) return error;
    d->width = g->view.width;
    d->height = g->view.height;
    d->invalid = 0;
    if (d->width && d->height) {
        GuiSurface *s = &d->back;
        if (!prepare_surface(g,s,d->width,d->height)) return draw_error(g,"CreateDIBSection");
        s->background = color_ref(background);
        if (!solid(g,s->dc,(Rect){0,0,s->width,s->height},s->background))
            return draw_error(g,"FillRect");
    }
    d->active = 1;
    return 0;
}

static int present_drawing(GuiRuntime *g)
{
    GuiDrawing *d = &g->drawing;
    if (!d->active || d->invalid || !d->width || !d->height) return 0;
    if (!GDI(InvalidateRect,int,Word,void *,int)(g->hwnd,NULL,0))
        return draw_error(g,"InvalidateRect");
    GuiSurface previous = d->front;
    d->front = d->back;
    d->back = previous;
    int updated = USER(UpdateWindow,int,Word)(g->hwnd);
    /* Synchronous dispatch can destroy both surfaces before returning. */
    if (!g->hwnd) return draw_error(g,"UpdateWindow");
    if (!updated || d->paint_failed) {
        d->paint_failed = 0;
        d->back = d->front;
        d->front = previous;
        GDI(InvalidateRect,int,Word,void *,int)(g->hwnd,NULL,0);
        return draw_error(g,"UpdateWindow");
    }
    return 0;
}

/* Clip each edge separately. Clipping the bounding box of an outline would
 * introduce spurious edges along the window border. */
static int span(GuiRuntime *g, int64_t l, int64_t t, int64_t r, int64_t b, Uint color)
{
    GuiSurface *s = &g->drawing.back;
    if (r <= 0 || b <= 0 || l >= s->width || t >= s->height) return 1;
    Rect clip = {l < 0 ? 0 : l, t < 0 ? 0 : t,
                 r > s->width ? s->width : r, b > s->height ? s->height : b};
    return solid(g,s->dc,clip,color);
}

static int draw_rect(GuiRuntime *g, int x, int y, int w, int h, Uint color, int fill)
{
    int64_t r = (int64_t)x+w, b = (int64_t)y+h;
    if (fill || w <= 2 || h <= 2) return span(g,x,y,r,b,color);
    return span(g,x,y,r,(int64_t)y+1,color) && span(g,x,b-1,r,b,color) &&
           span(g,x,y,(int64_t)x+1,b,color) && span(g,r-1,y,r,b,color);
}

static int draw_path(GuiRuntime *g, int circle, int x, int y, int a, int b, Uint color, int option)
{
    GuiSurface *s = &g->drawing.back;
    Word dc = s->dc;
    int64_t l = x, t = y, r = a, bottom = b;
    if (circle) {
        l -= a; t -= a;
        r = (int64_t)x+a+1; bottom = (int64_t)y+a+1;
        if (r <= 0 || bottom <= 0 || l >= s->width || t >= s->height) return 1;
    } else if ((l < -option && r < -option) || (t < -option && bottom < -option) ||
               (l-option >= s->width && r-option >= s->width) ||
               (t-option >= s->height && bottom-option >= s->height)) return 1;
    if (l < INT32_MIN || t < INT32_MIN || r > INT32_MAX || bottom > INT32_MAX) return 0;
    Word pen = GDI(CreatePen,Word,int,int,Uint)(0,circle ? 1 : option,color);
    if (!pen) return 0;
    Word old = GDI(SelectObject,Word,Word,Word)(dc,pen);
    int ok = 0;
    if (old && circle) {
        Word brush = GDI(GetStockObject,Word,int)(option ? 18 : 5); /* DC_BRUSH / NULL_BRUSH */
        Word prior = brush ? GDI(SelectObject,Word,Word,Word)(dc,brush) : 0;
        if (prior) {
            ok = (!option || GDI(SetDCBrushColor,Uint,Word,Uint)(dc,color) != UINT32_MAX) &&
                 GDI(Ellipse,int,Word,int,int,int,int)(dc,l,t,r,bottom);
            GDI(SelectObject,Word,Word,Word)(dc,prior);
        }
    } else if (old) {
        ok = GDI(MoveToEx,int,Word,int,int,void *)(dc,x,y,NULL) &&
             GDI(LineTo,int,Word,int,int)(dc,a,b);
        /* LineTo excludes the final pixel of a cosmetic pen. */
        if (ok && option == 1 && (Uint)a < (Uint)s->width && (Uint)b < (Uint)s->height)
            ok = GDI(SetPixelV,int,Word,int,int,Uint)(dc,a,b,color);
    }
    if (old) GDI(SelectObject,Word,Word,Word)(dc,old);
    GDI(DeleteObject,int,Word)(pen);
    return ok;
}

static int draw_text(GuiRuntime *g, int x, int y, const Wide *p, Uint color, int size)
{
    GuiSurface *s = &g->drawing.back;
    if (!*p || x >= s->width || y >= s->height) return 1;
    Word dc = s->dc;
    struct { /* LOGFONTW */
        int height, width, escapement, orientation, weight;
        uint8_t italic, underline, strikeout, charset, precision, clip, quality, pitch;
        Wide face[32];
    } font;
    int metrics[16]; /* TEXTMETRICW starts with tmHeight */
    if (!GDI(SystemParametersInfoW,int,Uint,Uint,void *,Uint)(0x1f,sizeof(font),&font,0))
        return 0;
    font.height = -size;
    Word handle = GDI(CreateFontIndirectW,Word,void *)(&font);
    if (!handle) return 0;
    Word old = GDI(SelectObject,Word,Word,Word)(dc,handle);
    /* Some configurations have no automatic font linking. Ask the mapper
     * for Japanese coverage only if the UI face lacks the requested glyph. */
    if (old) {
        for (const Wide *q = p; *q; q++) {
            if (!((*q >= 0x3040 && *q <= 0x30ff) || (*q >= 0x3400 && *q <= 0x9fff))) continue;
            Wide glyph;
            if (GDI(GetGlyphIndicesW,Uint,Word,const Wide *,int,Wide *,Uint)(dc,q,1,&glyph,1) != 1 ||
                glyph != 0xffff) continue;
            font.charset = 128; /* SHIFTJIS_CHARSET */
            font.face[0] = 0;
            Word fallback = GDI(CreateFontIndirectW,Word,void *)(&font);
            if (fallback) {
                if (GDI(SelectObject,Word,Word,Word)(dc,fallback)) {
                    GDI(DeleteObject,int,Word)(handle);
                    handle = fallback;
                } else GDI(DeleteObject,int,Word)(fallback);
            }
            break;
        }
    }
    int ok = old && GDI(SetBkMode,int,Word,int)(dc,1) &&
             GDI(SetTextColor,Uint,Word,Uint)(dc,color) != UINT32_MAX &&
             GDI(GetTextMetricsW,int,Word,void *)(dc,metrics);
    int64_t top = y;
    while (ok && *p && top < s->height) {
        const Wide *start = p;
        while (*p && *p != '\n') p++;
        int n = (int)(p-start);
        if (*p && n && p[-1] == '\r') n--;
        if (n && top + metrics[0] > 0)
            ok = GDI(TextOutW,int,Word,int,int,const Wide *,int)(dc,x,top,start,n);
        top += metrics[0];
        if (*p) p++;
    }
    if (old) GDI(SelectObject,Word,Word,Word)(dc,old);
    GDI(DeleteObject,int,Word)(handle);
    return ok;
}

#include "gui_image.inc"

static int drawing_op(GuiRuntime *g, int op, const Word *a, int image_mask)
{
    GuiDrawing *d = &g->drawing;
    if (!g->hwnd) return draw_error(g,"draw");
    if (op == GUI_DRAW) return begin_drawing(g,a[0]);
    if (op == GUI_PRESENT) return present_drawing(g);
    if (!d->active) return draw_error(g,"draw");
    if (op == GUI_IMAGE) return draw_image(g,a,image_mask);
    int index = op == GUI_LINE || op == GUI_RECT ? 4 : 3;
    int option = (int)a[index+1];
    if (a[index] > 0xffffff) return draw_error(g,"0 <= color <= 0xFFFFFF");
    if (op == GUI_LINE && option <= 0) return draw_error(g,"thickness > 0");
    if (op == GUI_TEXT && option <= 0) return draw_error(g,"size > 0");
    if (op == GUI_RECT && ((int)a[2] < 0 || (int)a[3] < 0))
        return draw_error(g,"width >= 0, height >= 0");
    if (op == GUI_CIRCLE && (int)a[2] < 0) return draw_error(g,"radius >= 0");
    if (d->invalid || !d->width || !d->height) return 0;
    Uint color = color_ref(a[index]);
    if (op == GUI_RECT) {
        if (!a[2] || !a[3] || draw_rect(g,a[0],a[1],a[2],a[3],color,option)) return 0;
        return draw_error(g,"FillRect");
    }
    if (op == GUI_TEXT)
        return draw_text(g,a[0],a[1],(const Wide *)(uintptr_t)a[2],color,option) ? 0 : draw_error(g,"TextOutW");
    int circle = op == GUI_CIRCLE;
    if (circle && !a[2]) return 0;
    return draw_path(g,circle,a[0],a[1],a[2],circle ? 0 : a[3],color,option) ?
        0 : draw_error(g,circle ? "Ellipse" : "LineTo");
}
#undef GDI

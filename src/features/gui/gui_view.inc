/* Round once to the integer destination rectangle used by StretchBlt.
 * Reconstruct the same rectangle for queued events, even after a resize. */
static GuiView viewport(int mode, Word width, Word height, Word cw, Word ch)
{
    if (mode == GUI_SCALE_dynamic) { width = cw; height = ch; }
    GuiView v = {.width=width, .height=height, .mode=mode};
    if (!cw || !ch || !width || !height) return v;
    Word w = cw, h = ch;
    if (mode == GUI_SCALE_integer && cw >= width && ch >= height) {
        Word k = cw / width < ch / height ? cw / width : ch / height;
        w = width * k;
        h = height * k;
    } else if (mode == GUI_SCALE_fit || mode == GUI_SCALE_integer) {
        if (cw * height <= ch * width) h = cw * height / width;
        else w = ch * width / height;
        if (!w) w = 1;
        if (!h) h = 1;
    }
    v.x = (cw - w) / 2;
    v.y = (ch - h) / 2;
    v.scaled_width = w;
    v.scaled_height = h;
    return v;
}

static void resize_client(GuiRuntime *g, Uint width, Uint height)
{
    g->width = width;
    g->height = height;
    g->view = viewport(g->view.mode,g->view.width,g->view.height,width,height);
}

static int logical_coordinate(int64_t offset, int64_t logical, int64_t scaled)
{
    if (!scaled) return 0;
    int64_t n = offset * logical;
    int64_t result = n / scaled;
    if (n < 0 && n % scaled) result--; /* floor, including captured mouse drags */
    return result < INT32_MIN ? INT32_MIN : result > INT32_MAX ? INT32_MAX : (int)result;
}

static void update_mouse(GuiRuntime *g, const GuiEvent *e)
{
    GuiInput *in = &g->input;
    GuiView v = viewport(g->view.mode,e->width,e->height,e->client_width,e->client_height);
    int64_t x = (int64_t)in->raw_x - v.x, y = (int64_t)in->raw_y - v.y;
    in->mouse_x = logical_coordinate(x,v.width,v.scaled_width);
    in->mouse_y = logical_coordinate(y,v.height,v.scaled_height);
    in->mouse_inside = (Word)x < v.scaled_width && (Word)y < v.scaled_height;
}

/* SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_NOZORDER */
enum { FRAME_FLAGS = 0x234, STYLE_INDEX = -16 };

static int restore_window(GuiRuntime *g)
{
    /* Let SetWindowPlacement maximize after restoring the frame. Setting
     * WS_MAXIMIZE by hand skips the normal recalculation of maximized bounds. */
    Uint style = g->saved_style & ~0x01000000u;
    return USER(SetWindowLongW,Uint,Word,int,Uint)(g->hwnd,STYLE_INDEX,style) &&
           USER(SetWindowPlacement,int,Word,GuiPlacement *)(g->hwnd,&g->placement) &&
           USER(SetWindowPos,int,Word,Word,int,int,int,int,Uint)
               (g->hwnd,0,0,0,0,0,FRAME_FLAGS | 3);
}

static int set_fullscreen(GuiRuntime *g, int enabled)
{
    if (!g->hwnd) return failure(g,ERROR_WINDOW_OPERATION,0);
    if (g->fullscreen == (Word)enabled) return 0;
    if (!enabled) {
        if (!restore_window(g)) return failure(g,ERROR_WINDOW_OPERATION,"SetWindowPlacement");
        g->fullscreen = 0;
        return 0;
    }
    if (!LOOKUP(g->user,MonitorFromWindow) || !LOOKUP(g->user,GetMonitorInfoW) ||
        !LOOKUP(g->user,GetWindowPlacement) || !LOOKUP(g->user,SetWindowPlacement) ||
        !LOOKUP(g->user,GetWindowLongW) || !LOOKUP(g->user,SetWindowLongW) ||
        !LOOKUP(g->user,SetWindowPos))
        return failure(g,ERROR_RUNTIME_DLL_SYMBOL,"GetProcAddress");
    struct { Uint size; Rect monitor, work; Uint flags; } info = {.size=sizeof(info)};
    Word monitor = USER(MonitorFromWindow,Word,Word,Uint)(g->hwnd,2);
    if (!monitor || !USER(GetMonitorInfoW,int,Word,void *)(monitor,&info))
        return failure(g,ERROR_WINDOW_OPERATION,"GetMonitorInfoW");
    g->placement = (GuiPlacement){.size=sizeof(GuiPlacement)};
    if (!USER(GetWindowPlacement,int,Word,GuiPlacement *)(g->hwnd,&g->placement))
        return failure(g,ERROR_WINDOW_OPERATION,"GetWindowPlacement");
    g->saved_style = USER(GetWindowLongW,Uint,Word,int)(g->hwnd,STYLE_INDEX);
    if (!g->saved_style) return failure(g,ERROR_WINDOW_OPERATION,"GetWindowLongW");
    /* Keep the desktop resolution and z-order. Remove the overlapped frame
     * and maximize flag while covering the monitor containing this window. */
    Uint style = (g->saved_style & ~0x01cf0000u) | 0x80000000u;
    if (!USER(SetWindowLongW,Uint,Word,int,Uint)(g->hwnd,STYLE_INDEX,style))
        return failure(g,ERROR_WINDOW_OPERATION,"SetWindowLongW");
    Rect r = info.monitor;
    if (!USER(SetWindowPos,int,Word,Word,int,int,int,int,Uint)
            (g->hwnd,0,r.left,r.top,r.right-r.left,r.bottom-r.top,FRAME_FLAGS)) {
        int err = failure(g,ERROR_WINDOW_OPERATION,"SetWindowPos");
        restore_window(g);
        return err;
    }
    g->fullscreen = 1;
    return 0;
}

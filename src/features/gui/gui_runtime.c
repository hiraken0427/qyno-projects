/* Freestanding Win64 message pump. The outer bridge uses SysV; Windows APIs
 * and the subclass procedure use the Microsoft x64 calling convention. */
#include "qyc.h"
#include "gui_runtime.h"

typedef uint64_t Word;
typedef uint32_t Uint;
typedef uint16_t Wide;
#define WIN __attribute__((ms_abi))
#define API(address,ret,...) ((ret (WIN *)(__VA_ARGS__))(uintptr_t)(address))
#define LOOKUP(module,name) API(g->lookup,Word,Word,const char *)(module,#name)
#define USER(name,ret,...) API(LOOKUP(g->user,name),ret,__VA_ARGS__)

enum {
    WM_WAKE=0, WM_SIZE=5, WM_SETFOCUS=7, WM_KILLFOCUS=8, WM_PAINT=15, WM_CLOSE=16, WM_ERASEBKGND=20,
    WM_CANCELMODE=0x1f, WM_NCDESTROY=0x82,
    WM_KEYDOWN=0x100, WM_KEYUP, WM_CHAR, WM_SYSKEYDOWN=0x104, WM_SYSKEYUP,
    WM_MOUSEMOVE=0x200, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_RBUTTONDOWN=0x204, WM_RBUTTONUP,
    WM_MBUTTONDOWN=0x207, WM_MBUTTONUP, WM_MOUSEWHEEL=0x20a, WM_XBUTTONDOWN, WM_XBUTTONUP,
    WM_MOUSEHWHEEL=0x20e, WM_CAPTURECHANGED=0x215, WM_MOUSELEAVE=0x2a3
};
typedef struct { int left, top, right, bottom; } Rect;
typedef struct {
    Uint size, style;
    Word proc;
    int class_bytes, window_bytes;
    Word instance, icon, cursor, background;
    const Wide *menu, *name;
    Word small_icon;
} WindowClass;
typedef struct { Word window; Uint id, pad; Word wparam, lparam; Uint time; int x, y; Uint reserved; } Message;

static Word load(GuiRuntime *g, const Wide *name)
{
    return API(g->load,Word,const Wide *,Word,Uint)(name,0,0x800);
}

static void append(GuiRuntime *g, const char *s)
{
    while (*s && g->error_length < sizeof(g->message))
        g->message[g->error_length++] = *s++;
}

static int failure(GuiRuntime *g, int code, const char *api)
{
    Uint os = api ? API(g->last_error,Uint,void)() : 0;
    g->error_length = 0;
    if (api) {
        append(g," - "); append(g,api);
        if (os) {
            char digits[11];
            int pos = 10;
            digits[pos] = 0;
            do { digits[--pos] = '0' + os % 10; os /= 10; } while (os);
            append(g," (Win32 ");
            append(g,digits+pos);
            append(g,")");
        }
    }
    return code;
}

#include "gui_view.inc"
#include "gui_input.inc"
static int control_key(GuiRuntime *g,Message *m);
#include "gui_frame.inc"
#include "gui_draw.inc"

#include "gui_dialog.inc"

static void style_control(GuiRuntime *g,struct UiControl *c);
#include "gui_controls.inc"
#include "gui_shell.inc"
#include "gui_window.inc"

/* Never call into QYNO from a Windows callback. Modal dialogs and interactive
 * resizing may dispatch messages reentrantly while our outer pump is asleep. */
static Word WIN window_proc(Word hwnd, Uint msg, Word wp, Word lp, Word id, GuiRuntime *g)
{
    (void)id;
    GuiInput *in = &g->input;
    if (g->shell_restart && msg==g->shell_restart) g->notify_added=0;
    if (msg==0x1a || msg==0x31a) refresh_theme(g);
    if (g->dark && g->dark_brush && (msg==0x138 || msg==0x133 || msg==0x134)) {
        API(LOOKUP(g->gdi,SetTextColor),Uint,Word,Uint)(wp,USER(IsWindowEnabled,int,Word)(lp)?0xf0f0f0:0xaaaaaa);
        API(LOOKUP(g->gdi,SetBkColor),Uint,Word,Uint)(wp,0x202020);
        return g->dark_brush;
    }
    if (msg==WM_ERASEBKGND && g->dark && !g->drawing.front.dc && g->dark_brush) {
        Rect r;
        USER(GetClientRect,int,Word,Rect*)(hwnd,&r);
        USER(FillRect,int,Word,Rect*,Word)(wp,&r,g->dark_brush);
        return 1;
    }
    if (msg==2) { /* WM_DESTROY, before child handles are recycled */
        for (Ui *c=g->first;c;c=c->next)
            if (c->access && *c->access) accessible_name(g,c,NULL);
    }
    if (msg==0x4e && lp) {
        UiHeader *h=(UiHeader *)lp;
        Ui *c=control_find(g,0,h->hwnd);
        if (c && c->kind==UI_TABLE) table_notify(g,c,h);
        if (c && c->kind==UI_TABS && h->code==-551) {
            switch_page(g,c,SEND(c,0x130b,0,0),1);
            return 0;
        }
    }
    if (g->first && (msg==0x114 || msg==0x115) && !lp) {
        layout_scroll(g,msg==0x115,wp); return 0;
    }
    if (msg==0x2e0 && lp) {
        g->dpi=wp&65535;
        if (g->icon_source) exchange_icons(g,g->icon_source);
        refresh_theme(g);
        Rect *r=(Rect*)lp;
        if (!g->fullscreen) USER(MoveWindow,int,Word,int,int,int,int,int)(hwnd,r->left,r->top,r->right-r->left,r->bottom-r->top,1);
        control_layout(g);
        return 0;
    }
    if (msg==0x114 && lp) {
        Ui *c=control_find(g,0,lp);
        if (c && c->kind==UI_SLIDER) { slider_changed(g,c); return 0; }
    }
    if (msg==0x111 && control_command(g,wp,lp)) return 0;
    if (msg==0x233 && g->shell) { drop_files(g,wp); return 0; }
    if (msg == WM_CLOSE) {
        if (!in->confirming && !in->pending_close) {
            in->pending_close = 1;
            enqueue(g,GUI_EVENT_close_requested);
        }
        return 0;
    } else if (msg == WM_SIZE) {
        Rect r;
        if (API(g->rect,int,Word,Rect *)(hwnd,&r)) {
            int changed = g->width != (Uint)r.right || g->height != (Uint)r.bottom;
            resize_client(g,r.right,r.bottom);
            if (g->first) control_layout(g);
            if (changed && g->view.mode != GUI_SCALE_dynamic && g->drawing.front.dc)
                API(g->graphics.InvalidateRect,int,Word,Rect *,int)(hwnd,NULL,0);
            int paused = wp == 1 || !g->width || !g->height; /* SIZE_MINIMIZED */
            if (g->clock.fps && paused != g->clock.paused) {
                reset_frames(g);
                g->clock.paused = paused;
                changed = 1;
            }
            if (changed && !in->initializing) enqueue(g,GUI_EVENT_resized);
        }
    } else if (msg == WM_NCDESTROY) {
        release_appearance(g);
        g->hwnd = 0;
        wake_iterator(g);
        destroy_controls(g);
        release_event(g,&g->event);
        for (Uint i=0;i<in->count;i++) release_event(g,&in->queue[(in->head+i)%in->capacity]);
        g->accept_files=0;
        free_queue(g);
        release_drawing(g);
        *in = (GuiInput){0};
        g->clock = (GuiClock){0};
    } else if (msg == WM_ERASEBKGND && g->drawing.front.dc) {
        return 1; /* WM_ERASEBKGND: the complete frame covers the client. */
    } else if (msg == WM_PAINT) {
        Word paint[10];
        Word dc = API(g->begin,Word,Word,void *)(hwnd,paint);
        int ok = !g->drawing.front.dc || (dc && paint_frame(g,dc));
        API(g->end,int,Word,void *)(hwnd,paint);
        if (!ok) {
            g->drawing.paint_failed = 1;
            wake_iterator(g);
        }
        return 0;
    } else {
        input_message(g,msg,wp,lp);
        if (msg == WM_CHAR) return 0;
        if (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP) return 1;
        /* In particular, leave system keys (Alt+F4) to DefWindowProc. */
    }
    return API(g->def_subclass,Word,Word,Uint,Word,Word)(hwnd,msg,wp,lp);
}

static int open_window(GuiRuntime *g, const Wide *title, int width, int height, int fps)
{
    static const Wide name[] = {'Q','Y','N','O','.','W','i','n','d','o','w',0};
    static const Wide controls[] = {'c','o','m','c','t','l','3','2','.','d','l','l',0};
    static const Wide kernel[] = {'k','e','r','n','e','l','3','2','.','d','l','l',0};
    const Uint style = 0x02cf0000; /* WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN */
    Rect r = {0,0,width,height};
    if (g->hwnd) return failure(g,ERROR_WINDOW_ACTIVE,0);
    if (width <= 0 || height <= 0 || width > INT32_MAX-65536 || height > INT32_MAX-65536)
        return failure(g,ERROR_WINDOW_SIZE,0);
    if (g->open_scale >= GUI_SCALE_COUNT) return failure(g,ERROR_WINDOW_OPERATION,0);
    g->view = (GuiView){.mode=(int)g->open_scale,.width=width,.height=height};
    g->fullscreen = 0;
    if (!g->controls) g->controls = load(g,controls);
    if (!g->kernel) g->kernel = load(g,kernel);
    if (!g->controls || !g->kernel) return failure(g,ERROR_RUNTIME_DLL_LOAD,"LoadLibraryExW");
    int clock_error = setup_frames(g,fps);
    if (clock_error) return clock_error;
    if (!g->registered) {
        /* Resolve the required entry points before registering the class.
         * DPI-specific entry points are optional on older Windows versions. */
        if (!LOOKUP(g->user,LoadCursorW) || !LOOKUP(g->user,RegisterClassExW) ||
            !LOOKUP(g->user,AdjustWindowRectEx) || !LOOKUP(g->user,CreateWindowExW) ||
            !LOOKUP(g->user,DestroyWindow) || !LOOKUP(g->user,ShowWindow) ||
            !LOOKUP(g->user,UpdateWindow) || !LOOKUP(g->user,GetMessageW) ||
            !LOOKUP(g->user,TranslateMessage) || !LOOKUP(g->user,DispatchMessageW) ||
            !LOOKUP(g->user,GetFocus) || !LOOKUP(g->user,TrackMouseEvent) ||
            !LOOKUP(g->user,GetCapture) || !LOOKUP(g->user,SetCapture) ||
            !LOOKUP(g->user,ReleaseCapture) || !LOOKUP(g->user,ScreenToClient) ||
            !LOOKUP(g->user,SetWindowTextW))
            return failure(g,ERROR_RUNTIME_DLL_SYMBOL,"GetProcAddress");
        WindowClass c = {0};
        Word instance = LOOKUP(g->kernel,GetModuleHandleW);
        g->def_subclass = LOOKUP(g->controls,DefSubclassProc);
        g->post = LOOKUP(g->user,PostMessageW);
        g->rect = LOOKUP(g->user,GetClientRect);
        g->begin = LOOKUP(g->user,BeginPaint);
        g->end = LOOKUP(g->user,EndPaint);
        g->allocate_pages = LOOKUP(g->kernel,VirtualAlloc);
        g->release_pages = LOOKUP(g->kernel,VirtualFree);
        c.proc = LOOKUP(g->user,DefWindowProcW);
        if (!instance || !g->def_subclass || !g->post || !g->rect || !g->begin || !g->end ||
            !g->allocate_pages || !g->release_pages || !c.proc || !LOOKUP(g->controls,SetWindowSubclass))
            return failure(g,ERROR_RUNTIME_DLL_SYMBOL,"GetProcAddress");
        g->instance = API(instance,Word,Word)(0);
        c.size = sizeof(c);
        c.name = name;
        c.instance = g->instance;
        c.cursor = USER(LoadCursorW,Word,Word,Word)(0,32512);
        c.background = 6; /* COLOR_WINDOW + 1 */
        if (!USER(RegisterClassExW,uint16_t,WindowClass *)(&c))
            return failure(g,ERROR_WINDOW_CREATE,"RegisterClassExW");
        g->registered = 1;
    }
    Word adjust = LOOKUP(g->user,AdjustWindowRectExForDpi);
    Word dpi = LOOKUP(g->user,GetDpiForSystem);
    int ok = adjust && dpi ?
        API(adjust,int,Rect *,Uint,int,Uint,Uint)(&r,style,0,0,API(dpi,Uint,void)()) :
        USER(AdjustWindowRectEx,int,Rect *,Uint,int,Uint)(&r,style,0,0);
    if (!ok || (int64_t)r.right-r.left > INT32_MAX || (int64_t)r.bottom-r.top > INT32_MAX)
        return failure(g,ERROR_WINDOW_SIZE,"AdjustWindowRectEx");
    g->hwnd = USER(CreateWindowExW,Word,Uint,const Wide *,const Wide *,Uint,int,int,int,int,
                   Word,Word,Word,Word)(0,name,title,style,INT32_MIN,INT32_MIN,
                   r.right-r.left,r.bottom-r.top,0,0,g->instance,0);
    if (!g->hwnd) return failure(g,ERROR_WINDOW_CREATE,"CreateWindowExW");
    g->opacity=0x3ff0000000000000ULL;
    g->dpi=0; g->gap=8; g->pad=12; g->scroll[0]=g->scroll[1]=0;
    g->input = (GuiInput){.initializing = 1};
    if (!API(LOOKUP(g->controls,SetWindowSubclass),int,Word,Word,Word,GuiRuntime *)
            (g->hwnd,(Word)window_proc,1,g)) {
        int err = failure(g,ERROR_WINDOW_CREATE,"SetWindowSubclass");
        USER(DestroyWindow,int,Word)(g->hwnd);
        g->hwnd = 0;
        return err;
    }
    USER(ShowWindow,int,Word,int)(g->hwnd,5);
    refresh_theme(g);
    if (g->open_fullscreen) {
        int err = set_fullscreen(g,1);
        if (err) {
            USER(DestroyWindow,int,Word)(g->hwnd);
            return err;
        }
    }
    USER(UpdateWindow,int,Word)(g->hwnd);
    if (!API(g->rect,int,Word,Rect *)(g->hwnd,&r)) {
        int err = failure(g,ERROR_WINDOW_CREATE,"GetClientRect");
        USER(DestroyWindow,int,Word)(g->hwnd);
        return err;
    }
    resize_client(g,r.right,r.bottom);
    if (!g->width || !g->height) g->clock.paused = 1;
    g->input.initializing = 0;
    g->input.has_focus = g->input.focused = USER(GetFocus,Word,void)() == g->hwnd;
    g->input.opened_pending = 1;
    g->event = event_snapshot(g,GUI_EVENT_opened);
    return 0;
}

static int next_event(GuiRuntime *g, int cooperative)
{
    GuiInput *in = &g->input;
    GuiClock *clock = &g->clock;
    if (g->dispatching) return failure(g,ERROR_WINDOW_OPERATION,"event loop");
    g->dispatch_slot=0;
    g->started=1;
    release_event(g,&g->event);
    if (in->confirming && clock->fps) reset_frames(g);
    in->confirming = 0;
    while (g->hwnd) {
        if (g->drawing.paint_failed) {
            g->drawing.paint_failed = 0;
            return draw_error(g,"WM_PAINT");
        }
        if (in->failed) return failure(g,ERROR_WINDOW_OPERATION,0);
        if (in->opened_pending) {
            in->opened_pending = 0;
            return 0;
        }
        if (clock->fps && !clock->paused) {
            /* Always poll messages before a new frame, even when rendering
             * takes longer than the period. Never drain an unbounded batch. */
            if (!in->count && !clock->pending) {
                if (!poll_messages(g)) break;
                if (!g->hwnd || clock->paused || in->failed || g->drawing.paint_failed) continue;
            }
            Word now;
            if (!API(clock->counter,int,Word *)(&now))
                return failure(g,ERROR_WINDOW_OPERATION,"QueryPerformanceCounter");
            if (frame_ready(g,now)) return 0;
            if (!in->count) {
                Uint timeout = frame_wait(clock,now);
                if(cooperative && timeout>8)timeout=8;
                in->waiting = 1;
                Uint result = API(clock->wait,Uint,Uint,void *,Uint,Uint,Uint)
                    (0,NULL,timeout,0x04ff,4); /* QS_ALLINPUT, MWMO_INPUTAVAILABLE */
                in->waiting = 0;
                if (result == UINT32_MAX)
                    return failure(g,ERROR_WINDOW_OPERATION,"MsgWaitForMultipleObjectsEx");
                if(cooperative && result==258)return GUI_COOPERATIVE;
                continue;
            }
        }
        if (in->count) {
            if (clock->pending) clock->ahead--;
            deliver(g);
            return 0;
        }
        if(cooperative){
            if(!clock->peek)clock->peek=LOOKUP(g->user,PeekMessageW);
            if(!clock->wait)clock->wait=LOOKUP(g->user,MsgWaitForMultipleObjectsEx);
            if(!clock->peek || !clock->wait)return failure(g,ERROR_WINDOW_OPERATION,NULL);
            Uint result=API(clock->wait,Uint,Uint,void*,Uint,Uint,Uint)(0,NULL,8,0x04ff,4);
            if(result==UINT32_MAX)return failure(g,ERROR_WINDOW_OPERATION,"MsgWaitForMultipleObjectsEx");
            if(result==258)return GUI_COOPERATIVE;
            if(!poll_messages(g))break;
            continue;
        }
        Message m;
        in->waiting = 1;
        int result = USER(GetMessageW,int,Message *,Word,Uint,Uint)(&m,0,0,0);
        in->waiting = 0;
        if (result < 0) return failure(g,ERROR_WINDOW_OPERATION,"GetMessageW");
        if (!result) break;
        if (!m.window && m.id == WM_WAKE) continue;
        if (control_key(g,&m)) continue;
        USER(TranslateMessage,int,Message *)(&m);
        USER(DispatchMessageW,Word,Message *)(&m);
    }
    g->event.kind = UINT64_MAX;
    return 0;
}

static int dispatch_event(GuiRuntime *g)
{
    if (!g->event.handler || !g->handlers) return 0;
    Ui *c=control_find(g,g->event.source_id,0);
    if (!c || c->busy || !c->visible || !c->enabled) return 0;
    g->dispatch_slot=g->event.handler;
    return 1;
}

int qyno_gui(GuiRuntime *g, int op, const void *text, int width, int height, int fps)
{
    static const Wide user[] = {'u','s','e','r','3','2','.','d','l','l',0};
    int cooperative=op & GUI_COOPERATIVE;
    op &= ~GUI_COOPERATIVE;
    if (op == GUI_LOG) {
        const char *bytes = text;
        for (int i=0; i<width && g->log_length<sizeof(g->log); i++)
            g->log[g->log_length++] = bytes[i];
        return 0;
    }
    if (op == GUI_REPORT && !g->log_length) return 0;
    if (!g->user) g->user = load(g,user);
    if (!g->user) return failure(g,ERROR_RUNTIME_DLL_LOAD,"LoadLibraryExW");
    if (op==GUI_HANDLER_START || op==GUI_HANDLER_DONE) {
        for (Ui *c=g->first;c;c=c->next) {
            if (op==GUI_HANDLER_START && c->id==g->event.source_id) {
                c->busy=g->dispatch_slot; g->running++;
            } else if (op==GUI_HANDLER_DONE && c->busy==(width&0xffff)) {
                c->busy=0; g->running--;
                if (!(width&0x10000)) {
                    GuiEvent *e=enqueue(g,GUI_EVENT_handler_completed);
                    if (e) e->source_id=c->id;
                }
            } else continue;
            if (c->hwnd) USER(EnableWindow,int,Word,int)(c->hwnd,c->enabled && !c->busy);
            break;
        }
        return 0;
    }
    if (op==GUI_PLOT_TARGET) {
        Ui *c=control_find(g,width,0);
        if (!c || !c->surface || g->drawing.active) return ERROR_WINDOW_OPERATION;
        *(GuiRuntime **)text=c->surface;
        return 0;
    }
    if (op == GUI_RELEASE_RESULT) { free_strings(g,g->strings); g->strings=NULL; return 0; }
    if (op == GUI_REQUEST) return desktop_request(g,text);
    if (op == GUI_REPORT) {
        static const Wide caption[] = {'Q','Y','N','O',0};
        int n = API(g->decode,int,Uint,Uint,const void *,int,Wide *,int)
            (65001,0,g->log,(int)g->log_length,g->report,4096);
        g->report[n] = 0;
        Word box = LOOKUP(g->user,MessageBoxW);
        if (box && n) API(box,int,Word,Wide *,const Wide *,Uint)(0,g->report,caption,16);
    } else if (op == GUI_OPEN) {
        if (g->hwnd) return failure(g,ERROR_WINDOW_ACTIVE,0);
        Word set=LOOKUP(g->user,SetThreadDpiAwarenessContext);
        Word previous=set?API(set,Word,Word)(-4):0;
        if (set && !previous) previous=API(set,Word,Word)(-3);
        int err=open_window(g,text,width,height,fps);
        if (err && previous) API(set,Word,Word)(previous);
        else g->previous_dpi_context=previous;
        return err;
    }
    else if (op == GUI_SET_FULLSCREEN) return set_fullscreen(g,width);
    else if (op >= GUI_DRAW && op <= GUI_PRESENT) return drawing_op(g,op,text,width);
    else if (op == GUI_LOAD_IMAGE) return load_image(g,text,(Uint)width);
    else if (op == GUI_RELEASE_IMAGE) release_image(g,(GuiImage *)text);
    else if (op == GUI_RUN || op == GUI_FRAMES) {
        if (op == GUI_FRAMES && !g->clock.fps)
            return failure(g,ERROR_WINDOW_OPERATION,NULL);
        for (;;) {
            int error = next_event(g,cooperative);
            if (error || g->event.kind == UINT64_MAX) return error;
            if (dispatch_event(g)) return 0;
            if (g->event.kind == GUI_EVENT_close_requested) {
                g->event.kind = UINT64_MAX;
                return 0;
            }
            if (op == GUI_FRAMES && g->event.kind == GUI_EVENT_frame) return 0;
        }
    }
    else if (op == GUI_NEXT) {
        int err=next_event(g,cooperative);
        if (!err) dispatch_event(g);
        return err;
    }
    else if (op == GUI_TITLE) {
        if (!g->hwnd) return failure(g,ERROR_WINDOW_OPERATION,0);
        if (!USER(SetWindowTextW,int,Word,const Wide *)(g->hwnd,text))
            return failure(g,ERROR_WINDOW_OPERATION,"SetWindowTextW");
    } else if (op == GUI_CLOSE) {
        if (g->hwnd && !USER(DestroyWindow,int,Word)(g->hwnd))
            return failure(g,ERROR_WINDOW_OPERATION,"DestroyWindow");
        if (g->previous_dpi_context) {
            USER(SetThreadDpiAwarenessContext,Word,Word)(g->previous_dpi_context);
            g->previous_dpi_context=0;
        }
    }
    return 0;
}

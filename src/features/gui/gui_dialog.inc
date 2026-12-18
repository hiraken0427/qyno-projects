/* QYNO strings start with the byte count. Windows strings never borrow
 * managed memory across the modal message loop. */
static void *gui_alloc(GuiRuntime *g,Word bytes)
{
    return API(g->allocate_pages,void *,Word,Word,Uint,Uint)(0,bytes,0x3000,4);
}
static void gui_free(GuiRuntime *g,void *p)
{
    if (p) API(g->release_pages,int,void *,Word,Uint)(p,0,0x8000);
}
static Wide *gui_wide(GuiRuntime *g,Word value)
{
    const Word *s=(const Word *)value;
    if (!s || *s>INT32_MAX) return NULL;
    const char *bytes=(const char *)(s+1);
    for (Word i=0;i<*s;i++) if (!bytes[i]) return NULL;
    Wide *out=gui_alloc(g,2*(*s+1));
    if (out && *s && !API(g->decode,int,Uint,Uint,const char *,int,Wide *,int)
        (65001,8,bytes,*s,out,*s)) {
        gui_free(g,out);
        return NULL;
    }
    return out;
}
#define ARG(n,def) ((q->mask & (1ULL<<(n))) ? q->args[n] : (Word)(def))
#include "gui_file_dialog.inc"
#include "gui_transfer.inc"
static int window_request(GuiRuntime *g,const GuiRequest *q);
static int control_request(GuiRuntime *g,const GuiRequest *q);
static int desktop_request(GuiRuntime *g,const GuiRequest *q)
{
    g->result=0;
    if (!g->kernel) g->kernel=load(g,(const Wide *)L"kernel32.dll");
    if (!g->kernel) return failure(g,ERROR_RUNTIME_DLL_LOAD,"kernel32");
    if (!g->allocate_pages) g->allocate_pages=LOOKUP(g->kernel,VirtualAlloc);
    if (!g->release_pages) g->release_pages=LOOKUP(g->kernel,VirtualFree);
    if (!g->allocate_pages || !g->release_pages) return failure(g,ERROR_RUNTIME_DLL_SYMBOL,"VirtualAlloc");
    if (g->modal || g->drawing.active) return failure(g,ERROR_WINDOW_OPERATION,0);
    if (q->id>=UI_ICON || (q->id>=BI_GUI_SCREEN_WIDTH && q->id<=BI_GUI_NOTIFY))
        return window_request(g,q);
    if (q->id>UI_FIRST) return control_request(g,q);
    if (q->id==GUI_ACCEPT_FILES) { g->result=g->accept_files; return 0; }
    if (q->id==GUI_SET_FILES) {
        if (!g->shell) g->shell=load(g,W("shell32.dll"));
        if (!g->shell) return failure(g,ERROR_WINDOW_OPERATION,"shell32");
        g->accept_files=q->args[0];
        API(LOOKUP(g->shell,DragAcceptFiles),void,Word,int)(g->hwnd,g->accept_files);
        return 0;
    }
    if (q->id>=BI_GUI_CLIP_READ && q->id<=BI_GUI_CLIP_CLEAR) return clipboard(g,q);
    if (q->id>=BI_GUI_OPEN_FILE && q->id<=BI_GUI_SAVE_FILE) return file_dialog(g,q);
    Wide *body=gui_wide(g,q->args[0]), *title=gui_wide(g,ARG(1,0));
    Word fn=LOOKUP(g->user,MessageBoxW);
    int answer=0;
    if (body && (title || !(q->mask&2)) && fn) {
        Uint flags=q->id==BI_GUI_CONFIRM ? 0x24 | (ARG(2,0)?0:256) :
            q->id==BI_GUI_WARNING ? 48 : q->id==BI_GUI_ERROR ? 16 : 64;
        g->modal++;
        answer=API(fn,int,Word,Wide*,const Wide*,Uint)(g->hwnd,body,title?title:(const Wide *)L"QYNO",flags);
        g->modal--;
    }
    int valid=q->id==BI_GUI_CONFIRM ? answer==6 || answer==7 || answer==2 : answer==1;
    int result=valid?0:failure(g,ERROR_WINDOW_OPERATION,"MessageBoxW");
    gui_free(g,body);
    gui_free(g,title);
    g->result=answer==6;
    return result;
}

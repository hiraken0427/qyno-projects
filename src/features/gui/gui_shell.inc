/* NOTIFYICONDATAW (Win64). The shell borrows the icon during the call. */
typedef struct {
    Uint size;
    Word owner;
    Uint id, flags, callback;
    Word icon;
    Wide tip[128];
    Uint state, state_mask;
    Wide text[256];
    Uint timeout;
    Wide title[64];
    Uint info_flags, guid[4];
    Word balloon;
} ShellNotice;
typedef char check_notice_size[sizeof(ShellNotice)==976?1:-1];

static void remove_notice(GuiRuntime *g)
{
    if (g->notify_added) {
        ShellNotice n={.size=sizeof(n),.owner=g->hwnd,.id=1};
        API(LOOKUP(g->shell,Shell_NotifyIconW),int,Uint,ShellNotice*)(2,&n);
        g->notify_added=0;
    }
    if (g->notify_icon) USER(DestroyIcon,int,Word)(g->notify_icon);
    g->notify_icon=0;
}

static int post_notice(GuiRuntime *g,const GuiRequest *q)
{
    if (!g->shell) g->shell=load(g,W("shell32.dll"));
    Word fn=g->shell?LOOKUP(g->shell,Shell_NotifyIconW):0;
    ShellNotice n={.size=sizeof(n),.owner=g->hwnd,.id=1,.flags=2};
    Wide *text=gui_wide(g,q->args[0]), *title=gui_wide(g,ARG(1,0));
    const Wide *caption=title?title:W("QYNO");
    int ok=0;
    if (!fn || !text || !*text || (!title && (q->mask&2))) goto end;
    for (int i=0;text[i];i++) {
        if (i>=255) goto end;
        n.text[i]=text[i];
    }
    for (int i=0;caption[i];i++) {
        if (i>=63) goto end;
        n.title[i]=caption[i];
    }
    if (!g->shell_restart)
        g->shell_restart=USER(RegisterWindowMessageW,Uint,const Wide*)(W("TaskbarCreated"));
    Word image=g->icon_small?g->icon_small:USER(LoadIconW,Word,Word,Word)(0,32512);
    n.icon=USER(CopyIcon,Word,Word)(image);
    if (!n.icon) goto end;
    if (!g->notify_added) {
        if (!API(fn,int,Uint,ShellNotice*)(0,&n)) {
            USER(DestroyIcon,int,Word)(n.icon);
            goto end;
        }
        g->notify_added=1;
    }
    n.flags|=16;
    ok=API(fn,int,Uint,ShellNotice*)(1,&n);
    if (g->notify_icon) USER(DestroyIcon,int,Word)(g->notify_icon);
    g->notify_icon=n.icon;
    if (!ok) remove_notice(g);
end:
    gui_free(g,text);
    gui_free(g,title);
    return ok?0:failure(g,ERROR_WINDOW_OPERATION,"Shell_NotifyIconW");
}

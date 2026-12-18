static int clipboard(GuiRuntime *g,const GuiRequest *q)
{
    Word owner=g->hwnd,mem=0;
    int write=q->id==BI_GUI_CLIP_WRITE, read=q->id==BI_GUI_CLIP_READ;
    int error=12,opened=0;
    Wide *s=NULL;
    if (write) {
        s=gui_wide(g,q->args[0]);
        if (!s) return 17;
        Uint n=0;
        for (Wide *p=s;*p;p++) n+=1+(*p==10 && (p==s || p[-1]!=13));
        if (n>=16777216) { error=13; goto end; }
        mem=API(LOOKUP(g->kernel,GlobalAlloc),Word,Uint,Word)(2,2*(n+1));
        Wide *dest=mem?API(LOOKUP(g->kernel,GlobalLock),Wide*,Word)(mem):NULL;
        if (!dest) goto end;
        for (Wide *p=s;*p;p++) {
            if (*p==10 && (p==s || p[-1]!=13)) *dest++=13;
            *dest++=*p;
        }
        *dest=0;
        API(LOOKUP(g->kernel,GlobalUnlock),int,Word)(mem);
    }
    if (!owner && !read) {
        owner=USER(CreateWindowExW,Word,Uint,const Wide*,Word,Uint,int,int,int,int,Word,Word,Word,Word)
            (0,W("STATIC"),0,0,0,0,0,0,-3,0,0,0);
        if (!owner) goto end;
    }
    opened=USER(OpenClipboard,int,Word)(owner);
    if (!opened) { error=11; goto end; }
    if (read) {
        if (!USER(IsClipboardFormatAvailable,int,Uint)(13)) { error=0; goto end; }
        Word data=USER(GetClipboardData,Word,Uint)(13);
        if (!data) goto end;
        Word cap=API(LOOKUP(g->kernel,GlobalSize),Word,Word)(data)/2;
        if (cap>16777216) { error=13; goto end; }
        Wide *p=API(LOOKUP(g->kernel,GlobalLock),Wide*,Word)(data);
        if (!p) goto end;
        s=gui_alloc(g,2*(cap+1));
        Uint i=0,n=0;
        if (s) for (;i<cap && p[i];i++)
            if (p[i]!=13 || i+1==cap || p[i+1]!=10) s[n++]=p[i];
        API(LOOKUP(g->kernel,GlobalUnlock),int,Word)(data);
        if (!s) goto end;
        g->strings=gui_alloc(g,16);
        if (!g->strings) goto end;
        Word *value=i<cap?gui_utf8(g,s,n):NULL;
        if (!value) { gui_free(g,g->strings); g->strings=NULL; error=17; goto end; }
        g->strings[0]=1; g->strings[1]=g->result=(Word)value;
    } else {
        if (!USER(EmptyClipboard,int,void)()) goto end;
        if (write && !USER(SetClipboardData,Word,Uint,Word)(13,mem)) goto end;
        mem=0;
    }
    error=0;
end:
    g->clipboard_error=API(g->last_error,Uint,void)();
    if (opened) USER(CloseClipboard,int,void)();
    if (owner && owner!=g->hwnd) USER(DestroyWindow,int,Word)(owner);
    if (mem) API(LOOKUP(g->kernel,GlobalFree),Word,Word)(mem);
    gui_free(g,s);
    return error;
}

static void drop_files(GuiRuntime *g,Word handle)
{
    Word query=LOOKUP(g->shell,DragQueryFileW);
    Uint count=API(query,Uint,Word,Uint,Wide*,Uint)(handle,UINT32_MAX,NULL,0);
    Word *list=NULL;
    Uint bytes=0;
    if (!g->accept_files) goto end;
    if (!count || count>4096 || !(list=gui_alloc(g,(count+1)*8))) goto bad;
    *list=count;
    for (Uint i=0;i<count;i++) {
        Uint n=API(query,Uint,Word,Uint,Wide*,Uint)(handle,i,NULL,0);
        if (!n || n>32767) goto bad;
        Wide *s=gui_alloc(g,(n+1)*2);
        if (!s) goto bad;
        Word *str=API(query,Uint,Word,Uint,Wide*,Uint)(handle,i,s,n+1)==n?gui_utf8(g,s,n):NULL;
        gui_free(g,s);
        if (!str) goto bad;
        list[i+1]=(Word)str;
        bytes+=*str;
        if (bytes+g->queued_bytes>16777216) goto bad;
    }
    GuiEvent *e=enqueue(g,GUI_EVENT_files_dropped);
    if (!e) goto bad;
    int pt[2];
    e->paths=(Word)list;
    e->bytes=bytes;
    g->queued_bytes+=bytes;
    if (API(LOOKUP(g->shell,DragQueryPoint),int,Word,int*)(handle,pt)) {
        e->x=logical_coordinate(pt[0]-g->view.x,g->view.width,g->view.scaled_width);
        e->y=logical_coordinate(pt[1]-g->view.y,g->view.height,g->view.scaled_height);
    } else e->x=e->y=-1;
    goto end;
bad:
    free_strings(g,list);
    g->input.failed=1;
end:
    API(LOOKUP(g->shell,DragFinish),void,Word)(handle);
}

static void release_event(GuiRuntime *g,GuiEvent *e)
{
    gui_free(g,(void*)e->content); e->content=0;
    g->queued_bytes-=e->bytes; e->bytes=0;
    free_strings(g,(Word *)e->paths); e->paths=0;
}

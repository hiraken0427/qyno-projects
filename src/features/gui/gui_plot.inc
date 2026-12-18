/* Each PlotView owns a separate drawing context with its own front/back DIB.
 * Paint never calls back into a QYNO function. */
static Word WIN plot_proc(Word hwnd,Uint msg,Word wp,Word lp,Word id,GuiRuntime *s)
{
    (void)id;
    if (msg==WM_PAINT && s->drawing.front.dc) {
        Word ps[10];
        Word dc=API(s->begin,Word,Word,void*)(hwnd,ps);
        if (dc) paint_frame(s,dc);
        API(s->end,int,Word,void*)(hwnd,ps);
        return 0;
    }
    return API(s->def_subclass,Word,Word,Uint,Word,Word)(hwnd,msg,wp,lp);
}
static int plot_init(GuiRuntime *g,Ui *c)
{
    GuiRuntime *s=c->surface=gui_alloc(g,sizeof(*s));
    if (!s || load_graphics(g)) return 0;
    s->hwnd=c->hwnd;
    s->user=g->user; s->kernel=g->kernel; s->gdi=g->gdi; s->graphics=g->graphics;
    s->load=g->load; s->lookup=g->lookup; s->last_error=g->last_error; s->decode=g->decode;
    s->def_subclass=g->def_subclass; s->begin=g->begin; s->end=g->end;
    s->allocate_pages=g->allocate_pages; s->release_pages=g->release_pages;
    return API(LOOKUP(g->controls,SetWindowSubclass),int,Word,Word,Word,GuiRuntime*)
        (c->hwnd,(Word)plot_proc,3,s);
}
static void plot_resize(GuiRuntime *g,Ui *c,int width,int height)
{
    GuiRuntime *s=c->surface;
    if (width<1 || height<1 || (s->width==(Word)width && s->height==(Word)height)) return;
    resize_client(s,width,height);
    if (!g->started) return;
    for (Uint i=0;i<g->input.count;i++) {
        GuiEvent *e=&g->input.queue[(g->input.head+i)%g->input.capacity];
        if (e->kind==GUI_EVENT_plot_resized && e->source_id==c->id) return;
    }
    GuiEvent *e=enqueue(g,GUI_EVENT_plot_resized);
    if (e) e->source_id=c->id;
}

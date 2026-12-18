static int radio_set(GuiRuntime *g,Ui *c,int checked,int initial)
{
    if (c->kind==UI_RADIO && checked) {
        for (Ui *r=g->first;r;r=r->next) {
            if (r!=c && r->kind==UI_RADIO && r->parent==c->parent &&
                wide_equal(r->group,c->group) && r->checked) {
                if (initial) return 0;
                r->checked=0; SEND(r,0xf1,0,0);
            }
        }
    }
    c->checked=checked;
    SEND(c,0xf1,checked,0);
    return 1;
}
static void free_items(GuiRuntime *g,Wide **items,int count)
{
    if (items) for (int i=0;i<count;i++) gui_free(g,items[i]);
    gui_free(g,items);
}
static int select_index(GuiRuntime *g,Ui *c,int idx)
{
    if (idx < -1 || idx>=c->count) return 0;
    SEND(c,c->kind==UI_LIST?0x186:0x14e,idx,0);
    c->selected=idx;
    return 1;
}
static int fill_items(GuiRuntime *g,Ui *c,Wide **items,int count)
{
    SEND(c,c->kind==UI_LIST?0x184:0x14b,0,0);
    for (int i=0;i<count;i++)
        if ((int)SEND(c,c->kind==UI_LIST?0x180:0x143,0,items[i])<0) return 0;
    return 1;
}
static int set_items(GuiRuntime *g,Ui *c,Word *array)
{
    if (!array || array[0]>65535) return 0;
    int n=array[0];
    Word *values=(Word *)array[3],bytes=0;
    Wide **items=gui_alloc(g,(n+1)*8);
    if (!items) return 0;
    for (int i=0;i<n;i++) {
        bytes+=*(Word*)values[i];
        if (bytes>16777216 || !(items[i]=gui_wide(g,values[i]))) {
            free_items(g,items,n); return 0;
        }
    }
    c->mute++;
    int ok=fill_items(g,c,items,n);
    if (ok) {
        free_items(g,c->items,c->count);
        c->items=items; c->count=n; c->selected=-1;
    } else {
        free_items(g,items,n);
        fill_items(g,c,c->items,c->count);
        select_index(g,c,c->selected);
    }
    c->mute--;
    return ok;
}
#pragma GCC push_options
#pragma GCC target("sse2")
static double bar_value(Ui *c,int pos)
{
    return pos==c->ticks?c->max:c->min+c->step*pos;
}
static int bar_set(GuiRuntime *g,Ui *c,double value)
{
    if (!finite_real(value) || value<c->min || value>c->max) return 0;
    if (c->kind==UI_SLIDER) {
        int p=(int)((value-c->min)/c->step);
        if (p<c->ticks && value-bar_value(c,p)>=bar_value(c,p+1)-value) p++;
        c->value=bar_value(c,p);
        SEND(c,0x405,1,p);
    } else {
        c->value=value;
        SEND(c,0x402,(int)(value/c->max*10000),0);
    }
    return 1;
}
static int bar_init(GuiRuntime *g,Ui *c,const GuiRequest *q)
{
    c->max=real(ARG(1,bits(1.0)));
    if (!finite_real(c->max)) return 0;
    if (c->kind==UI_PROGRESS) {
        if (c->max<=0) return 0;
        SEND(c,0x406,0,10000);
        c->marquee=ARG(2,0);
        if (c->marquee) SEND(c,0x40a,1,60);
        return bar_set(g,c,real(ARG(0,0)));
    }
    c->min=real(q->args[0]);
    double range=c->max-c->min;
    c->step=real(ARG(3,bits(range/1000)));
    if (!finite_real(range) || range<=0 || !finite_real(c->step) || c->step<=0 ||
        c->min+c->step==c->min || c->max-c->step==c->max) return 0;
    double size=(q->mask&8)?range/c->step:1000;
    if (size>1000000) return 0;
    c->ticks=(int)size;
    if (!c->ticks || (size>c->ticks && c->min+c->step*c->ticks<c->max)) c->ticks++;
    SEND(c,0x408,1,c->ticks);
    return bar_set(g,c,real(ARG(2,bits(c->min))));
}
static void slider_changed(GuiRuntime *g,Ui *c)
{
    int pos=SEND(c,0x400,0,0);
    double value=bar_value(c,pos);
    if (value==c->value) return;
    c->value=value;
    GuiEvent *e=control_event(g,c,GUI_EVENT_changed);
    if (e) e->number=bits(value);
}
static int bar_request(GuiRuntime *g,Ui *c,const GuiRequest *q)
{
    if (q->id==UI_MARQUEE) {
        if (q->mask) {
            c->marquee=q->args[0];
            Word style=USER(GetWindowLongPtrW,Word,Word,int)(c->hwnd,-16);
            USER(SetWindowLongPtrW,Word,Word,int,Word)(c->hwnd,-16,(style&~8ULL)|(c->marquee?8:0));
            SEND(c,0x40a,c->marquee,60);
            if (!c->marquee) bar_set(g,c,c->value);
        }
        g->result=c->marquee;
    } else if (q->mask) return bar_set(g,c,real(q->args[0]))?0:UI_FAIL();
    else g->result=bits(q->id==UI_MIN?c->min:q->id==UI_MAX?c->max:q->id==UI_STEP?c->step:c->value);
    return 0;
}
#pragma GCC pop_options
static int selection_init(GuiRuntime *g,Ui *c,const GuiRequest *q)
{
    if (c->kind==UI_CHECKBOX) return radio_set(g,c,ARG(1,0),1);
    if (c->kind==UI_RADIO) {
        c->group=gui_wide(g,q->args[1]);
        return c->group && *c->group && radio_set(g,c,ARG(2,0),1);
    }
    if (c->kind==UI_LIST || c->kind==UI_DROPDOWN)
        return set_items(g,c,(Word*)q->args[0]) && select_index(g,c,ARG(1,-1));
    return bar_init(g,c,q);
}
static int selection_request(GuiRuntime *g,Ui *c,const GuiRequest *q)
{
    int set=q->mask!=0;
    if (q->id==UI_GROUP) return control_string(g,c->group);
    if (q->id==UI_CHECKED) {
        if (set) radio_set(g,c,q->args[0],0);
        g->result=c->checked;
    } else if (q->id==UI_SELECTED) {
        if (set && !select_index(g,c,q->args[0])) return UI_FAIL();
        g->result=(int64_t)c->selected;
    } else if (q->id==UI_SELECTED_TEXT) {
        if (c->selected>=0) return control_string(g,c->items[c->selected]);
    } else if (q->id==UI_ITEMS) {
        if (set) return set_items(g,c,(Word*)q->args[0])?0:UI_FAIL();
        Word *list=gui_alloc(g,(1+c->count)*8);
        if (!list) return UI_FAIL();
        *list=c->count;
        for (int i=0;i<c->count;i++) {
            list[i+1]=(Word)gui_utf8(g,c->items[i],wide_length(c->items[i]));
            if (!list[i+1]) { free_strings(g,list); return UI_FAIL(); }
        }
        g->strings=list; g->result=(Word)list;
    } else return bar_request(g,c,q);
    return 0;
}
static void selection_changed(GuiRuntime *g,Ui *c,int code)
{
    if ((c->kind==UI_CHECKBOX || c->kind==UI_RADIO) && !code) {
        if (c->kind==UI_RADIO && c->checked) return;
        radio_set(g,c,!c->checked,0);
        GuiEvent *e=control_event(g,c,GUI_EVENT_changed);
        if (e) e->checked=c->checked;
    }
    if ((c->kind==UI_LIST || c->kind==UI_DROPDOWN) && code==1) {
        int idx=SEND(c,c->kind==UI_LIST?0x188:0x147,0,0);
        if (idx==c->selected || idx<0 || idx>=c->count) return;
        c->selected=idx;
        GuiEvent *e=control_event(g,c,GUI_EVENT_changed);
        if (e) {
            Word *text=gui_utf8(g,c->items[idx],wide_length(c->items[idx]));
            if (!text || g->queued_bytes+*text>16777216) { gui_free(g,text); g->input.failed=1; return; }
            e->content=(Word)text; e->bytes=*text; g->queued_bytes+=*text;
            e->selected_index=idx;
        }
    }
}

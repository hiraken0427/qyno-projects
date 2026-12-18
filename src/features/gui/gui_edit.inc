/* Only these numeric helpers use SSE2. Slot values are IEEE-754 bits. */
#pragma GCC push_options
#pragma GCC target("sse2")
typedef union { double d; Word bits; } Real;
static double real(Word bits) { return ((Real){.bits=bits}).d; }
static Word bits(double d) { return ((Real){.d=d}).bits; }
static int finite_real(double d) { return __builtin_isfinite(d); }
static int numeric_init(GuiRuntime *g,Ui *c,const GuiRequest *q)
{
    if (!g->crt) g->crt=load(g,W("msvcrt.dll"));
    c->value=real(ARG(0,0));
    c->min=real(ARG(1,bits(-__DBL_MAX__))); c->max=real(ARG(2,bits(__DBL_MAX__)));
    c->step=real(ARG(3,bits(1.0))); c->decimals=ARG(4,-1);
    return g->crt && LOOKUP(g->crt,_snprintf) && LOOKUP(g->crt,strtod) &&
        finite_real(c->value) && finite_real(c->min) && finite_real(c->max) &&
        c->min<=c->value && c->value<=c->max && finite_real(c->step) && c->step>0 &&
        (!(q->mask&16) || (c->decimals>=0 && c->decimals<=15));
}
static int number_display(GuiRuntime *g,Ui *c,double value)
{
    if (!finite_real(value) || value<c->min || value>c->max) return 0;
    char s[384]; Wide text[384];
    Word fn=LOOKUP(g->crt,_snprintf);
    int n=API(fn,int,char*,Word,const char*,...)(s,sizeof(s),c->decimals<0?"%.*g":"%.*f",
        c->decimals<0?17:c->decimals,value);
    if (n<0 || n>=384) return 0;
    for (int i=0;i<=n;i++) text[i]=s[i];
    c->mute++;
    int ok=USER(SetWindowTextW,int,Word,Wide*)(c->hwnd,text);
    c->mute--;
    if (ok) { c->value=value; c->dirty=0; }
    return ok;
}
static int number_read(GuiRuntime *g,Ui *c,double *out)
{
    if (!c->dirty) { *out=c->value; return 1; }
    Wide w[512]; char s[512],*end;
    if (USER(GetWindowTextLengthW,int,Word)(c->hwnd)>=512) return 0;
    int n=USER(GetWindowTextW,int,Word,Wide*,int)(c->hwnd,w,512);
    for (int i=0;i<n;i++) {
        Wide x=w[i];
        if ((x<'0'||x>'9') && x!='+' && x!='-' && x!='.' && x!='e' && x!='E' && x!=' ' && x!=9) return 0;
        s[i]=x;
    }
    s[n]=0;
    double v=API(LOOKUP(g->crt,strtod),double,char*,char**)(s,&end);
    if (end==s) return 0;
    while (*end==' ' || *end==9) end++;
    *out=v;
    return !*end && finite_real(v) && v>=c->min && v<=c->max;
}
static int number_commit(GuiRuntime *g,Ui *c,int direction,int notify)
{
    double v,old=c->value;
    if (!number_read(g,c,&v)) return 0;
    if (direction) {
        v+=direction*c->step;
        if (v<c->min) v=c->min;
        if (v>c->max) v=c->max;
    }
    if (!number_display(g,c,v)) return 0;
    if (notify && old!=v) edit_event(g,c,GUI_EVENT_changed);
    return 1;
}
static int number_request(GuiRuntime *g,Ui *c,const GuiRequest *q)
{
    double v;
    if (q->id==UI_VALID) g->result=number_read(g,c,&v);
    else if (q->id==UI_COMMIT) g->result=number_commit(g,c,0,0);
    else if (q->mask) return number_display(g,c,real(q->args[0]))?0:UI_FAIL();
    else g->result=bits(c->value);
    return 0;
}
static int number_reset(GuiRuntime *g,Ui *c) { return number_display(g,c,c->value); }
static Word number_bits(Ui *c) { return bits(c->value); }
#pragma GCC pop_options

static int wide_equal(const Wide *a,const Wide *b)
{
    if (!a || !b) return a==b;
    while (*a && *a==*b) { a++; b++; }
    return *a==*b;
}
static void normalize_lines(Wide *s)
{
    Wide *p=s;
    while (*s) { if (*s==13 && s[1]==10) s++; *p++=*s++; }
    *p=0;
}
static void edit_event(GuiRuntime *g,Ui *c,int kind)
{
    GuiEvent *e=control_event(g,c,kind);
    if (!e) return;
    if (kind==GUI_EVENT_submitted) e->handler++;
    if (c->kind==UI_NUMBERBOX) e->number=number_bits(c);
    if (c->password) return;
    Wide *s=control_text(g,c);
    if (!s) { g->input.failed=1; return; }
    normalize_lines(s);
    Word *text=gui_utf8(g,s,wide_length(s));
    gui_free(g,s);
    if (!text || *text+g->queued_bytes>16777216) { gui_free(g,text); g->input.failed=1; return; }
    e->content=(Word)text; e->bytes=*text; g->queued_bytes+=*text;
}
static int edit_length(GuiRuntime *g,Wide *s,int limit)
{
    Word *str=gui_utf8(g,s,wide_length(s));
    if (!str) return 0;
    Word a,b,n;
    int ok=*str<=1048576 && (!limit || (grapheme_scan((void*)(str+1),*str,0,&a,&b,&n)==0 && n<=(Word)limit));
    for (Word i=0;i<*str;i++) ((volatile char *)(str+1))[i]=0;
    gui_free(g,str);
    return ok;
}
static void edit_changed(GuiRuntime *g,Ui *c)
{
    if (c->kind==UI_NUMBERBOX) { c->dirty=1; return; }
    Wide *text=control_text(g,c);
    if (!text) { g->input.failed=1; return; }
    if (wide_equal(c->previous,text)) { free_control_text(g,c,text); return; }
    if (!edit_length(g,text,c->limit)) {
        c->mute++;
        USER(SetWindowTextW,int,Word,Wide*)(c->hwnd,c->previous);
        SEND(c,0xb1,c->sel_start,c->sel_end);
        c->mute--;
        free_control_text(g,c,text); return;
    }
    free_control_text(g,c,c->previous); c->previous=text;
    edit_event(g,c,GUI_EVENT_changed);
}
static Word WIN edit_proc(Word hwnd,Uint msg,Word wp,Word lp,Word id,GuiRuntime *g)
{
    (void)id;
    Ui *c=control_find(g,0,hwnd);
    if (c && !c->mute) {
        if (msg==0x10d) c->ime=1;
        if (c->password && (msg==0x300 || msg==0x301)) return 0;
        if (msg==WM_CHAR || msg==0x302 || msg==WM_KEYDOWN) SEND(c,0xb0,&c->sel_start,&c->sel_end);
    }
    Word ret=API(g->def_subclass,Word,Word,Uint,Word,Word)(hwnd,msg,wp,lp);
    if (msg==0x10e && c) { c->ime=0; edit_changed(g,c); }
    return ret;
}
static int edit_key(GuiRuntime *g,Ui *c,Word key)
{
    if (c->ime) return 0;
    if (key==13 && (!c->multiline || USER(GetKeyState,short,int)(17)<0)) {
        if (c->kind!=UI_NUMBERBOX || number_commit(g,c,0,1)) edit_event(g,c,GUI_EVENT_submitted);
        return 1;
    }
    if (c->kind==UI_NUMBERBOX) {
        if (key==27) { number_reset(g,c); return 1; }
        if (!c->readonly && (key==38 || key==40)) { number_commit(g,c,key==38?1:-1,1); return 1; }
    }
    return 0;
}
static int edit_init(GuiRuntime *g,Ui *c,const GuiRequest *q)
{
    c->readonly=ARG(c->kind==UI_TEXTBOX?4:5,0);
    if (c->kind==UI_TEXTBOX) {
        c->limit=ARG(5,0);
        c->previous=control_text(g,c);
        if (c->limit<0 || !c->previous || !edit_length(g,c->previous,c->limit)) return 0;
        if (q->mask&2) {
            c->placeholder=gui_wide(g,q->args[1]);
            if (!c->placeholder) return 0;
            SEND(c,0x1501,1,c->placeholder);
        }
    } else if (!numeric_init(g,c,q) || !number_reset(g,c)) return 0;
    SEND(c,0xc5,1048576,0);
    SEND(c,0xcf,c->readonly,0);
    return API(LOOKUP(g->controls,SetWindowSubclass),int,Word,Word,Word,GuiRuntime*)
        (c->hwnd,(Word)edit_proc,2,g);
}

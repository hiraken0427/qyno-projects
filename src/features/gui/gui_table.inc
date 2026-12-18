/* One arena per snapshot. Rows point to byte-counted UTF-8 cells so the
 * ordering can be changed without copying either cells or user values. */
typedef struct UiTable {
    int rows,cols,key,descending;
    Uint *order,*inverse,*types;
    Word *header,*data,*display;
} Grid;

static int byte_compare(Word *a,Word *b)
{
    unsigned char *x=(void*)(a+1),*y=(void*)(b+1);
    Word n=*a<*b?*a:*b;
    for (Word i=0;i<n;i++) if (x[i]!=y[i]) return (int)x[i]-(int)y[i];
    return (*a>*b)-(*a<*b);
}
static Grid *table_snapshot(GuiRuntime *g,Word *model)
{
    Word *fields=model?(Word*)model[3]:NULL;
    Word *header=fields?(Word*)fields[0]:NULL,*rows=fields?(Word*)fields[1]:NULL;
    Word nc=header?*header:0,nr=rows?*rows:0;
    if (nc>1024 || nr>1000000 || nr*nc>5000000 || (nr && !nc)) return NULL;
    Word size=sizeof(Grid)+8*(2*(nr+1)+(nc+1)*(nr+1)+nr+nc);
    Grid *t=NULL;
    for (int pass=0;pass<2;pass++) {
        Word *ptr=NULL;
        if (pass) {
            t=gui_alloc(g,size);
            if (!t) return NULL;
            t->key=-1; t->rows=nr; t->cols=nc;
            t->order=(Uint*)(t+1); t->inverse=t->order+nr; t->types=t->inverse+nr;
            t->data=(Word*)(t->types+nc*2);
            t->display=t->data+nr+1;
            *t->display=*t->data=nr;
            ptr=t->display+nr+1;
        }
        for (Uint i=0;i<=nr;i++) {
            Word *src=i?(Word*)((Word*)rows[3])[i-1]:header;
            if ((src?*src:0)!=nc) return NULL;
            if (pass) {
                if (!i) t->header=ptr;
                else {
                    t->data[i]=t->display[i]=(Word)ptr;
                    t->inverse[i-1]=t->order[i-1]=i-1;
                }
            }
            Word *row=ptr;
            if (pass) { *row=nc; ptr+=1+nc; }
            for (Uint j=0;j<nc;j++) {
                Word *cell=(Word*)((Word*)src[3])[j];
                if (!cell || *cell>268435456) return NULL;
                Word len=1+(*cell+7)/8;
                if (!pass) {
                    size+=8*len;
                    if (size>268435456) return NULL;
                    for (Word k=0;k<*cell;k++) if (!((char*)(cell+1))[k]) return NULL;
                } else {
                    row[1+j]=(Word)ptr;
                    *ptr=*cell;
                    for (Word k=0;k<*cell;k++) ((char*)(ptr+1))[k]=((char*)(cell+1))[k];
                    ptr+=len;
                }
            }
        }
    }
    return t;
}
static Word *table_cell(Grid *t,int row,int col)
{
    Word *values=row<0?t->header:(Word*)t->data[row+1];
    return (Word*)values[col+1];
}
typedef struct {
    Uint mask; int item,sub;
    Uint state,state_mask;
    Wide *text;
    int length,image;
    Word param;
    Uint indent,group,cols;
    Word rest[4];
} UiListItem;

static int table_replace(GuiRuntime *g,Ui *c,Word *model)
{
    Grid *next=table_snapshot(g,model);
    if (!next) return UI_FAIL();
    Grid *old=c->table;
    c->mute++;
    SEND(c,11,0,0);
    int inserted=0;
    for (int i=0;i<next->cols;i++) {
        Word *name=table_cell(next,-1,i);
        Wide *text=gui_wide(g,(Word)name);
        struct { Uint mask,fmt,width,pad; Wide *text; int len,sub; } col={6,0,144,0,text,0,i};
        int ok=text && (int)SEND(c,0x1061,i,&col)>=0;
        gui_free(g,text);
        if (!ok) {
            while (inserted--) SEND(c,0x101c,0,0);
            gui_free(g,next);
            SEND(c,11,1,0); c->mute--; return UI_FAIL();
        }
        inserted++;
    }
    SEND(c,0x102f,0,0);
    if (old) for (int i=0;i<old->cols;i++) SEND(c,0x101c,next->cols,0);
    c->table=next; c->selected=-1;
    SEND(c,0x102f,next->rows,0);
    SEND(c,11,1,0);
    c->mute--;
    gui_free(g,old);
    for (Uint i=0;i<g->input.count;i++) {
        GuiEvent *e=&g->input.queue[(g->input.head+i)%g->input.capacity];
        if (e->source_id==c->id && e->kind==GUI_EVENT_changed) { e->handler=0; e->source_id=0; e->row=-1; }
    }
    return 0;
}
static int table_select(GuiRuntime *g,Ui *c,int row)
{
    Grid *t=c->table;
    if (row < -1 || row>=t->rows) return UI_FAIL();
    UiListItem item={.state_mask=3};
    c->mute++;
    SEND(c,0x102b,-1,&item);
    if (row>=0) {
        item.state=3;
        SEND(c,0x102b,t->inverse[row],&item);
        SEND(c,0x1013,t->inverse[row],0);
    }
    c->selected=row; c->mute--;
    return 0;
}

/* Compare decimal keys by sign, decimal exponent and significand.
 * Never narrow integer keys to double. */
typedef struct { int sign, exponent, n,missing; const char *digits; } GridKey;
static int grid_key(Word *cell,int type,GridKey *v)
{
    const char *s=(void*)(cell+1),*end=s+*cell;
    while (s<end && (unsigned)*s<=32) s++;
    while (end>s && (unsigned)end[-1]<=32) end--;
    if (s==end || (end-s==3 && (s[0]|32)=='n' && (s[1]|32)=='a' && (s[2]|32)=='n')) { v->missing=1; return 1; }
    if (type==TY_BOOL) {
        if (end-s==4 && (s[0]|32)=='t' && s[1]=='r' && s[2]=='u' && s[3]=='e') {v->sign=1;return 1;}
        return end-s==5 && (s[0]|32)=='f' && s[1]=='a' && s[2]=='l' && s[3]=='s' && s[4]=='e';
    }
    int integer=type!=TY_DOUBLE && type!=TY_QUAD;
    int neg=*s=='-', seen=0, point=0,dec=0;
    if (neg || *s=='+') s++;
    const char *start=s;
    while (s<end) {
        if (!integer && *s=='.' && !point) { point=1; s++; continue; }
        if (*s<'0' || *s>'9') break;
        if (!v->digits && *s!='0') { v->digits=s; v->sign=neg?-1:1; }
        if (v->digits) v->n++;
        if (point) dec++;
        s++; seen=1;
    }
    if (!seen) return 0;
    int exp=0;
    if (!integer && s<end && (*s=='e' || *s=='E')) {
        s++;
        int minus=s<end && *s=='-';
        if (s<end && (*s=='+' || *s=='-')) s++;
        if (s==end) return 0;
        for (;s<end;s++) {
            if (*s<'0'||*s>'9'||exp>1000000) return 0;
            exp=10*exp+*s-'0';
        }
        if (minus) exp=-exp;
    }
    if (s!=end || s==start) return 0;
    v->exponent=v->n-dec+exp;
    if (integer && v->digits) {
        const char *limit=type==TY_INT?"2147483647":type==TY_I64?"9223372036854775807":"170141183460469231731687303715884105727";
        int len=type==TY_INT?10:type==TY_I64?19:39;
        if (v->n!=len) return v->n<len;
        for (int i=0;i<len;i++) {
            int d=v->digits[i]-limit[i]-(neg && i==len-1);
            if (d) return d<0;
        }
    }
    return 1;
}
static int key_cmp(GridKey a,GridKey b)
{
    if (a.sign!=b.sign) return a.sign-b.sign;
    if (!a.sign || !a.digits) return 0;
    if (a.exponent!=b.exponent) return (a.exponent>b.exponent?1:-1)*a.sign;
    for (int i=0;i<a.n || i<b.n;i++) {
        if (i<a.n && *a.digits=='.') a.digits++;
        if (i<b.n && *b.digits=='.') b.digits++;
        int d=(i<a.n?*a.digits++:'0')-(i<b.n?*b.digits++:'0');
        if (d) return d*a.sign;
    }
    return 0;
}
static int table_sort(GuiRuntime *g,Ui *c,int col,int type,int desc)
{
    Grid *t=c->table;
    if (col>=t->cols || col< -1) return UI_FAIL();
    Uint n=t->rows;
    GridKey *keys=gui_alloc(g,(n+1)*(sizeof(GridKey)+8));
    if (!keys) return UI_FAIL();
    Uint *order=(Uint*)(keys+n),*tmp=order+n;
    for (Uint i=0;i<n;i++) {
        order[i]=i;
        if (col>=0 && type!=TY_STR && !grid_key(table_cell(t,i,col),type,keys+i)) {
            gui_free(g,keys); return failure(g,ERROR_WINDOW_OPERATION,"table.sort");
        }
    }
    for (Uint width=1;col>=0 && width<n;width*=2) {
        for (Uint lo=0;lo<n;lo+=2*width) {
            Uint mid=lo+width<n?lo+width:n,hi=lo+2*width<n?lo+2*width:n;
            Uint i=lo,j=mid;
            for (Uint k=lo;k<hi;k++) {
                int left=i<mid;
                if (left && j<hi) {
                    Uint a=order[i],b=order[j];
                    int d=type==TY_STR?byte_compare(table_cell(t,a,col),table_cell(t,b,col)):key_cmp(keys[a],keys[b]);
                    if (desc) d=-d;
                    if (keys[a].missing!=keys[b].missing) d=keys[a].missing-keys[b].missing;
                    left=d<=0;
                }
                tmp[k]=left?order[i++]:order[j++];
            }
        }
        Uint *swap=tmp; tmp=order; order=swap;
    }
    for (Uint i=0;i<n;i++) {
        t->inverse[order[i]]=i;
        t->order[i]=order[i]; t->display[i+1]=t->data[order[i]+1];
    }
    t->key=col; t->descending=desc;
    if (col>=0) t->types[col]=type;
    gui_free(g,keys);
    table_select(g,c,c->selected);
    USER(InvalidateRect,int,Word,Word,int)(c->hwnd,0,1);
    return 0;
}
static void table_notify(GuiRuntime *g,Ui *c,UiHeader *h)
{
    Grid *t=c->table;
    if (!t || c->mute) return;
    if (h->code==-177) {
        UiListItem *it=(UiListItem*)(h+1);
        if (!(it->mask&1) || !it->text || it->length<1 || it->item<0 || it->item>=t->rows ||
            it->sub<0 || it->sub>=t->cols) return;
        Word *s=table_cell(t,t->order[it->item],it->sub);
        int n=*s<(Word)it->length?(int)*s:it->length-1;
        const unsigned char *p=(void*)(s+1);
        while (n && n<(int)*s && (p[n]&192)==128) n--;
        int len=API(g->decode,int,Uint,Uint,const void*,int,Wide*,int)(65001,8,p,n,it->text,it->length-1);
        it->text[len]=0; return;
    }
    int *params=(int*)(h+1);
    int row=-1,col=-1,kind=0;
    if (h->code==-101) {
        int i=SEND(c,0x100c,-1,2);
        row=i<0 || i>=t->rows?-1:(int)t->order[i];
        if (c->selected==row) return;
        c->selected=row; kind=GUI_EVENT_changed;
    } else if (h->code==-3 || h->code==-114) {
        row=c->selected; if (row<0) return;
        col=h->code==-3?params[1]:-1; kind=GUI_EVENT_activated;
    } else if (h->code==-108 && c->sortable) {
        col=params[1];
        if (col<0 || col>=t->cols) return;
        if (table_sort(g,c,col,t->types[col]?t->types[col]:TY_STR,t->key==col && !t->descending)) { g->input.failed=1; return; }
        kind=GUI_EVENT_sorted;
    }
    if (kind) {
        GuiEvent *e=control_event(g,c,kind);
        if (e) {
            e->row=row; e->column=col;
            if (kind==GUI_EVENT_activated) e->handler++;
            if (kind==GUI_EVENT_sorted) e->handler=0;
        }
    }
}
static int table_request(GuiRuntime *g,Ui *c,const GuiRequest *q)
{
    Grid *t=c->table;
    switch (q->id) {
    case UI_CLEAR: return table_replace(g,c,NULL);
    case UI_DATA: case UI_DISPLAY_DATA:
        if (q->mask) return table_replace(g,c,(Word*)q->args[0]);
        g->result=(Word)t->header; g->rows_result=(Word)(q->id==UI_DATA?t->data:t->display); break;
    case UI_ROWS: g->result=t->rows; break;
    case UI_COLS: g->result=t->cols; break;
    case UI_ROW_SELECTION:
        if (q->mask) return table_select(g,c,q->args[0]);
        g->result=(int64_t)c->selected; break;
    case UI_SELECTED_ROW: if (c->selected>=0) g->result=t->data[c->selected+1]; break;
    case UI_RESET_SORT: return table_sort(g,c,-1,TY_STR,0);
    case UI_SORT: {
        int col=q->args[0];
        if (q->mask&8) {
            col=-1;
            for (int i=0;i<t->cols;i++) if (!byte_compare(table_cell(t,-1,i),(Word*)q->args[0])) {
                if (col>=0) return UI_FAIL();
                col=i;
            }
        }
        if (col<0) return UI_FAIL();
        return table_sort(g,c,col,ARG(1,TY_STR),ARG(2,0));
    }
    default: return UI_FAIL();
    }
    return 0;
}

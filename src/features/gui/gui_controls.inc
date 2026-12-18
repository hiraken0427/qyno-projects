/* A stable native record belongs to its HWND tree, never to a QYNO stack slot. */
typedef struct UiControl Ui;
struct UiControl {
    Ui *next,*prev,*parent,*child,*tail,*sibling;
    int gap,pad,grow,row,col,rs,cs,rows,cols,*tracks;
    int nw,nh,mw,mh,ax,ay,weight;
    unsigned char *cells;
    int index,hotkey,separator,busy;
    GuiRuntime *surface;
    struct UiTable *table;
    int sortable;
    Word menu;
    Wide *shortcut,*caption;
    Word hwnd,id,slot;
    int kind,depth,enabled,visible,mute;
    int x,y,w,h,left,top,width,height,absolute;
    int checked,selected,count,ticks,marquee;
    Wide *group,**items;
    Wide *access,*placeholder,*previous;
    int limit,readonly,multiline,password,dirty,decimals,ime,sel_start,sel_end;
    double value,min,max,step;
};
#define SEND(c,m,w,l) USER(SendMessageW,Word,Word,Uint,Word,Word)((c)->hwnd,m,(Word)(w),(Word)(l))
#define UI_FAIL() failure(g,ERROR_WINDOW_OPERATION,"control")
static Ui *control_find(GuiRuntime *g,Word id,Word hwnd)
{
    for (Ui *c=g->first;c;c=c->next)
        if (hwnd?c->hwnd==hwnd:c->id==id) return c;
    return NULL;
}
/* MSAA dynamic annotation. Native control names remain available when
 * the platform does not supply IAccPropServices. */
static void accessible_name(GuiRuntime *g,Ui *c,const Wide *text)
{
    static const GuiGuid cls={0xb5f8350b,0x0548,0x48b1,{0xa6,0xee,0x88,0xbd,0,0xb4,0xa5,0xe7}};
    static const GuiGuid iid={0x6e26e776,0x04f0,0x495d,{0x80,0xe4,0x33,0x30,0x35,0x2e,0x31,0x69}};
    static const GuiGuid name={0x608d3df8,0x8128,0x4aa7,{0xa4,0x28,0xf5,0x5e,0x49,0x26,0x72,0x91}};
    if (!c->hwnd) return;
    if (!g->ole) g->ole=load(g,W("ole32.dll"));
    if (!g->ole || API(LOOKUP(g->ole,CoInitializeEx),int,Word,Uint)(0,2)<0) return;
    WicObject *obj=NULL;
    if (API(LOOKUP(g->ole,CoCreateInstance),int,const GuiGuid*,Word,Uint,const GuiGuid*,WicObject**)
            (&cls,0,1,&iid,&obj)>=0 && obj) {
        /* GUID arguments are indirect on Win64. OBJID_CLIENT, CHILDID_SELF. */
        if (text && *text)
            API(obj->vtable[7],int,WicObject*,Word,Uint,Uint,const GuiGuid*,const Wide*)(obj,c->hwnd,-4,0,&name,text);
        else
            API(obj->vtable[9],int,WicObject*,Word,Uint,Uint,const GuiGuid*,int)(obj,c->hwnd,-4,0,&name,1);
        wic_release(obj);
    }
    API(LOOKUP(g->ole,CoUninitialize),void,void)();
}
static void free_control_text(GuiRuntime *g,Ui *c,Wide *s)
{
    if (c->password && s)
        for (volatile Wide *p=s;*p;p++) *p=0;
    gui_free(g,s);
}
static int control_string(GuiRuntime *g,const Wide *s)
{
    Word *value=gui_utf8(g,s,wide_length(s));
    if (!value) return UI_FAIL();
    g->strings=gui_alloc(g,16);
    if (!g->strings) { gui_free(g,value); return UI_FAIL(); }
    *g->strings=1; g->strings[1]=g->result=(Word)value;
    return 0;
}
static Wide *control_text(GuiRuntime *g,Ui *c)
{
    int n=USER(GetWindowTextLengthW,int,Word)(c->hwnd);
    if (n<0 || n>16777216) return NULL;
    Wide *text=gui_alloc(g,2*(n+1));
    if (text && n) USER(GetWindowTextW,int,Word,Wide*,int)(c->hwnd,text,n+1);
    return text;
}
#include "gui_plot.inc"
#include "gui_layout.inc"
static GuiEvent *control_event(GuiRuntime *g,Ui *c,int kind)
{
    if (c->busy || c->mute || !g->started || !c->enabled || !c->visible) return NULL;
    GuiEvent *e=enqueue(g,kind);
    if (e) {
        e->source_id=c->id;
        e->handler=c->slot;
    }
    return e;
}
static void edit_event(GuiRuntime *g,Ui *c,int kind);
#include "../text/grapheme_runtime.c"
#include "gui_edit.inc"
#include "gui_select.inc"
#include "gui_menu.inc"
#include "gui_table.inc"
static int control_command(GuiRuntime *g,Word wp,Word lp)
{
    if (!lp) {
        for (Ui *a=g->first;a;a=a->next) if (a->kind==UI_ITEM && 32000+a->id%30000==(wp&65535)) {
            menu_activate(g,a); return 1;
        }
        return 0;
    }
    Ui *c=control_find(g,0,lp);
    if (!c || c->mute) return 0;
    if (c->kind==UI_TEXTBOX || c->kind==UI_NUMBERBOX) {
        if ((wp>>16)==0x300 && !c->ime) edit_changed(g,c);
        if ((wp>>16)==0x200 && c->kind==UI_NUMBERBOX) number_commit(g,c,0,1);
    }
    selection_changed(g,c,wp>>16);
    if (c->kind==UI_BUTTON && !(wp>>16)) control_event(g,c,GUI_EVENT_clicked);
    return 1;
}
static int control_key(GuiRuntime *g,Message *m)
{
    if (!g->first || (m->id!=WM_KEYDOWN && m->id!=WM_SYSKEYDOWN)) return 0;
    Ui *c=control_find(g,0,m->window);
    if ((!c || !c->ime) && menu_key(g,c,m->wparam)) return 1;
    if (c && (c->kind==UI_TEXTBOX || c->kind==UI_NUMBERBOX)) {
        if (c->ime) return 0;
        if (edit_key(g,c,m->wparam)) return 1;
    }
    if (m->wparam==9) {
        int back=USER(GetKeyState,short,int)(16)<0;
        Word next=USER(GetNextDlgTabItem,Word,Word,Word,int)(g->hwnd,c?c->hwnd:0,back);
        if (next) USER(SetFocus,Word,Word)(next);
        return 1;
    }
    if (c && c->kind==UI_BUTTON && m->wparam==13) {
        if (!(m->lparam&(1u<<30))) SEND(c,0xf5,0,0);
        return 1;
    }
    return 0;
}
static void control_free(GuiRuntime *g,Ui *c)
{
    if (c->surface) { release_drawing(c->surface); gui_free(g,c->surface); }
    gui_free(g,c->table);
    gui_free(g,c->caption); gui_free(g,c->shortcut);
    gui_free(g,c->cells); gui_free(g,c->tracks);
    free_items(g,c->items,c->count); gui_free(g,c->group);
    free_control_text(g,c,c->previous); gui_free(g,c->placeholder);
    gui_free(g,c->access);
    gui_free(g,c);
}
static void destroy_controls(GuiRuntime *g)
{
    g->menu=0; g->status=NULL;
    g->running=0;
    g->started=g->control_count=g->handlers=0;
    while (g->last) {
        Ui *c=g->last;
        g->last=c->prev;
        control_free(g,c);
    }
    g->first=g->root_last=NULL;
}
static int control_new(GuiRuntime *g,const GuiRequest *q,Ui *parent)
{
    if (g->started || !g->hwnd || g->next_id>=INT32_MAX ||
        g->control_count>=4096 || (parent && parent->depth>=32)) return UI_FAIL();
    Ui *c=gui_alloc(g,sizeof(Ui));
    if (!c) return UI_FAIL();
    c->id=++g->next_id;
    c->kind=q->id;
    c->parent=parent;
    c->depth=parent?parent->depth+1:1;
    c->absolute=(q->mask>>12)&1;
    c->left=ARG(12,0); c->top=ARG(13,0);
    c->width=ARG(14,0); c->height=ARG(15,0);
    c->enabled=ARG(16,1); c->visible=ARG(17,1);
    int panel=q->id>=UI_ROW && q->id<=UI_GRID;
    Wide *text=panel || q->id==UI_TABLE || (q->id>=UI_DROPDOWN && q->id<=UI_PROGRESS) || q->id==UI_NUMBERBOX || !(q->mask&1) ? gui_alloc(g,2) : gui_wide(g,q->args[0]);
    c->access=gui_wide(g,ARG(18,0));
    if (!control_place(g,c,q) || (q->mask&(1<<18) && !c->access) || !text ||
        c->left<0 || c->top<0 || (int)ARG(14,1)<=0 || (int)ARG(15,1)<=0 ||
        c->width>1000000 || c->height>1000000 || c->left>1000000 || c->top>1000000) goto bad;
    if (q->id==UI_MENU || q->id==UI_ITEM || q->id==UI_PAGE) {
        if (q->id==UI_PAGE ? !insert_tab(g,c,text,1) : !menu_create(g,c,q,text)) goto bad;
        c->caption=text; text=NULL;
        goto attach;
    }
    if (q->id==UI_STATUS && g->status) goto bad;
    if (panel) goto attach;
    Uint style=0x40000000 | (c->visible?0x10000000:0) | (c->enabled?0:0x08000000);
    const Wide *cls=W("STATIC");
    if (q->id==UI_BUTTON) { cls=W("BUTTON"); style|=0x10000; }
    else if (q->id==UI_TABLE) {
        Uint icc[]={8,1};
        API(LOOKUP(g->controls,InitCommonControlsEx),int,Uint*)(icc);
        cls=W("SysListView32"); style|=0x81000d|0x1000;
        c->sortable=ARG(1,1);
    }
    else if (q->id==UI_TABS || q->id==UI_STATUS) {
        Uint icc[]={8,12};
        API(LOOKUP(g->controls,InitCommonControlsEx),int,Uint*)(icc);
        cls=q->id==UI_TABS?W("SysTabControl32"):W("msctls_statusbar32");
        style|=q->id==UI_TABS?0x4010000:0;
        c->selected=-1;
    }
    else if (q->id==UI_CHECKBOX || q->id==UI_RADIO) {
        cls=W("BUTTON"); style|=0x10000 | (q->id==UI_RADIO?4:2);
    } else if (q->id==UI_LIST) {
        cls=W("LISTBOX"); style|=0xa10101;
        if (!c->height) c->height=144;
    } else if (q->id==UI_DROPDOWN) {
        cls=W("COMBOBOX"); style|=0x210003;
    } else if (q->id==UI_SLIDER || q->id==UI_PROGRESS) {
        Uint icc[]={8,4};
        API(LOOKUP(g->controls,InitCommonControlsEx),int,Uint*)(icc);
        cls=q->id==UI_SLIDER?W("msctls_trackbar32"):W("msctls_progress32");
        style|=q->id==UI_SLIDER?0x10010:(ARG(2,0)?8:0);
        if (!c->height) c->height=q->id==UI_SLIDER?36:20;
    }
    else if (q->id==UI_TEXTBOX || q->id==UI_NUMBERBOX) {
        cls=W("EDIT");
        c->multiline=q->id==UI_TEXTBOX && ARG(2,0);
        c->password=q->id==UI_TEXTBOX && ARG(3,0);
        if (c->multiline && c->password) goto bad;
        if (c->multiline && !c->height) c->height=96;
        style|=0x810000 | (c->multiline?0x201044:0x80) | (c->password?32:0);
    }
    else style|=0x80;
    c->hwnd=USER(CreateWindowExW,Word,Uint,const Wide*,const Wide*,Uint,int,int,int,int,Word,Word,Word,Word)
        (0,cls,text,style,0,0,1,1,g->hwnd,1+(c->id%30000),g->instance,0);
    if (!c->hwnd) goto bad;
    if (q->id==UI_PLOT && !plot_init(g,c)) goto bad;
    if (q->id==UI_TABLE) {
        SEND(c,0x2005,1,0);
        SEND(c,0x1036,0,0x10021);
        if (table_replace(g,c,(Word*)ARG(0,0))) goto bad;
    }
    if (q->id==UI_STATUS) g->status=c;
    if ((q->id==UI_TEXTBOX || q->id==UI_NUMBERBOX) && !edit_init(g,c,q)) goto bad;
    if (q->id>=UI_CHECKBOX && q->id<=UI_PROGRESS && !selection_init(g,c,q)) goto bad;
    if (!g->gdi) g->gdi=load(g,W("gdi32.dll"));
    if (c->access && *c->access) accessible_name(g,c,c->access);
    style_control(g,c);
    if (q->id==UI_TABS) USER(SetWindowPos,int,Word,Word,int,int,int,int,Uint)(c->hwnd,1,0,0,0,0,0x13);
attach:
    if (parent) {
        if (parent->tail) parent->tail->sibling=c;
        else parent->child=c;
        parent->tail=c;
        if (parent->cells && !c->absolute)
            for (int i=0;i<c->rs;i++) for (int j=0;j<c->cs;j++)
                parent->cells[(c->row+i)*parent->cols+c->col+j]=1;
    } else {
        if (g->root_last) g->root_last->sibling=c;
        g->root_last=c;
    }
    c->slot=1+2*g->control_count++;
    if (!g->first) g->first=c;
    else g->last->next=c;
    c->prev=g->last; g->last=c;
    free_control_text(g,c,text);
    control_layout(g);
    g->result=c->id;
    return 0;
bad:
    if (c->hwnd) USER(DestroyWindow,int,Word)(c->hwnd);
    free_control_text(g,c,text);
    control_free(g,c);
    return UI_FAIL();
}
static int control_request(GuiRuntime *g,const GuiRequest *q)
{
    Ui *c=q->owner?control_find(g,q->owner,0):NULL;
    if (q->id==UI_DPI || q->id==UI_UI_SCALE) {
        g->result=q->id==UI_DPI?(Word)ui_dpi(g):scale_bits(ui_dpi(g));
        return 0;
    }
    if (q->owner && !c) return UI_FAIL();
    if (q->id==UI_PADDING || q->id==UI_GAP) {
        int *ptr=q->id==UI_GAP?(c?&c->gap:&g->gap):(c?&c->pad:&g->pad);
        if (q->mask) {
            if (q->args[0]>65535) return UI_FAIL();
            *ptr=q->args[0]; control_layout(g);
        }
        g->result=*ptr; return 0;
    }
    if (q->id==UI_TABLE || q->id==UI_PLOT) return control_new(g,q,c);
    if (q->id==UI_MENU || q->id==UI_ITEM || q->id==UI_STATUS || q->id==UI_TABS || q->id==UI_PAGE)
        return control_new(g,q,c);
    if (q->id>=UI_ROW && q->id<=UI_GRID) return control_new(g,q,c);
    if ((q->id>=UI_CHECKBOX && q->id<=UI_PROGRESS) || q->id==UI_LABEL || q->id==UI_BUTTON || q->id==UI_TEXTBOX || q->id==UI_NUMBERBOX) return control_new(g,q,c);
    if (!c) return UI_FAIL();
    if (q->id==UI_PIXEL_WIDTH || q->id==UI_PIXEL_HEIGHT) {
        g->result=q->id==UI_PIXEL_WIDTH?c->surface->width:c->surface->height; return 0;
    }
    if (q->id==UI_CLEAR_GRAPH) {
        release_drawing(c->surface);
        USER(InvalidateRect,int,Word,Word,int)(c->hwnd,0,1);
        return 0;
    }
    if (q->id>=UI_DATA && q->id<=UI_CLEAR) return table_request(g,c,q);
    if (q->id==UI_SEPARATOR) { if (g->started) return UI_FAIL(); c->separator=1; return 0; }
    if (q->id==UI_TAB_INDEX) { g->result=c->index; return 0; }
    if (q->id==UI_TAB_COUNT) { g->result=c->count; return 0; }
    if (q->id==UI_TAB_SELECT) {
        if (q->mask && !switch_page(g,c,q->args[0],0)) return UI_FAIL();
        g->result=(int64_t)c->selected; return 0;
    }
    if (q->id==UI_SHORTCUT) return control_string(g,c->shortcut?c->shortcut:W(""));
    if (c->caption && q->id==UI_TEXT) {
        if (!q->mask) return control_string(g,c->caption);
        Wide *s=gui_wide(g,q->args[0]);
        if (!s || !(c->kind==UI_PAGE?insert_tab(g,c,s,0):menu_update(g,c,s,0))) {
            free_control_text(g,c,s); return UI_FAIL();
        }
        gui_free(g,c->caption); c->caption=s;
        return 0;
    }
    if ((c->kind==UI_MENU || c->kind==UI_ITEM) && (q->id==UI_ENABLED || q->id==UI_CHECKED)) {
        int *v=q->id==UI_ENABLED?&c->enabled:&c->checked;
        if (q->mask) { int old=*v; *v=q->args[0]; if (!menu_update(g,c,c->caption,0)) { *v=old; return UI_FAIL(); } }
        g->result=*v; return 0;
    }
    if ((q->id>=UI_CHECKED && q->id<=UI_MARQUEE) || (q->id==UI_VALUE && c->kind!=UI_NUMBERBOX)) return selection_request(g,c,q);
    int set=q->mask!=0, v=ARG(0,0);
    switch (q->id) {
    case UI_SELECT: case UI_CHANGE: case UI_CLICK: g->result=c->slot; break;
    case UI_ACTIVATE: case UI_SUBMIT: g->result=c->slot+1; break;
    case UI_SELECT_ALL: SEND(c,0xb1,0,-1); break;
    case UI_READ_ONLY:
        if (set) { SEND(c,0xcf,v,0); c->readonly=v; }
        g->result=c->readonly; break;
    case UI_PLACEHOLDER:
        if (!set) return control_string(g,c->placeholder?c->placeholder:W(""));
        { Wide *s=gui_wide(g,q->args[0]);
          if (!s) return UI_FAIL();
          SEND(c,0x1501,1,s); gui_free(g,c->placeholder); c->placeholder=s; }
        break;
    case UI_MAX_LENGTH:
        if (set) {
            if (v<0 || !edit_length(g,c->previous,v)) return UI_FAIL();
            c->limit=v;
        }
        g->result=c->limit; break;
    case UI_VALID: case UI_VALUE: case UI_COMMIT: return number_request(g,c,q);
    case UI_BUSY: g->result=c->busy!=0; break;
    case UI_CANCEL: g->result=c->busy; break;
    case UI_ID: g->result=c->id; break;
    case UI_ENABLED:
        if (set) { c->enabled=v; control_layout(g); }
        g->result=c->enabled; break;
    case UI_VISIBLE:
        if (set) { c->visible=v; control_layout(g); }
        g->result=c->visible; break;
    case UI_FOCUS:
        if (!c->hwnd || !c->enabled || !c->visible || c->kind==UI_LABEL) return 0;
        USER(SetFocus,Word,Word)(c->hwnd);
        g->result=USER(GetFocus,Word,void)()==c->hwnd; break;
    case UI_FOCUSED: g->result=USER(GetFocus,Word,void)()==c->hwnd; break;
    case UI_X: g->result=c->x; break;
    case UI_Y: g->result=c->y; break;
    case UI_WIDTH: g->result=c->w; break;
    case UI_HEIGHT: g->result=c->h; break;
    case UI_ACCESS: case UI_TEXT: {
        if (set) {
            Wide *s=gui_wide(g,q->args[0]);
            if (!s) return UI_FAIL();
            if (q->id==UI_ACCESS) { accessible_name(g,c,s); gui_free(g,c->access); c->access=s; return 0; }
            if (c->kind==UI_TEXTBOX && !edit_length(g,s,c->limit)) { free_control_text(g,c,s); return UI_FAIL(); }
            c->mute++;
            int ok=USER(SetWindowTextW,int,Word,Wide*)(c->hwnd,s);
            if (ok && c->kind==UI_NUMBERBOX) c->dirty=1;
            if (ok && c->kind==UI_TEXTBOX) { free_control_text(g,c,c->previous); c->previous=s; s=NULL; }
            c->mute--;
            free_control_text(g,c,s);
            if (ok) control_layout(g);
            return ok?0:UI_FAIL();
        }
        if (q->id==UI_ACCESS) {
            if (c->access && *c->access) return control_string(g,c->access);
            if (c->password || !c->hwnd) return control_string(g,W(""));
        }
        Wide *s=control_text(g,c);
        if (s && c->kind==UI_TEXTBOX) normalize_lines(s);
        int result=s?control_string(g,s):UI_FAIL();
        free_control_text(g,c,s);
        return result;
    }
    default: return UI_FAIL();
    }
    return 0;
}

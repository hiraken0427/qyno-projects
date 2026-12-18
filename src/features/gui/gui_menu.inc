typedef struct { Word hwnd,id; int code; } UiHeader;
typedef struct {
    Uint mask,state,state_mask;
    Wide *text;
    int size,image;
    Word param;
} UiTab;
static int insert_tab(GuiRuntime *g,Ui *c,Wide *title,int create)
{
    UiTab tab={.mask=1,.text=title};
    Ui *parent=c->parent;
    if (create) c->index=parent->count;
    int ok=SEND(parent,create?0x133e:0x133d,c->index,&tab);
    if (create?ok<0:!ok) return 0;
    if (create) { parent->count++; if (!c->index) parent->selected=0; }
    return 1;
}
static int switch_page(GuiRuntime *g,Ui *tabs,int index,int notify)
{
    if (index<0 || index>=tabs->count) return 0;
    if (index==tabs->selected) return 1;
    tabs->selected=index;
    SEND(tabs,0x130c,index,0);
    control_layout(g);
    if (notify) {
        GuiEvent *e=control_event(g,tabs,GUI_EVENT_changed);
        if (e) e->selected_index=index;
    }
    return 1;
}
static int hotkey(const Wide *s)
{
    int flags=0;
    while (*s) {
        char key[8]={0}; int n=0;
        while (*s && *s!='+') {
            if (*s>127 || n==7) return -1;
            key[n++]=*s>='a' && *s<='z'?*s-32:*s; s++;
        }
        if (!*s) {
            if (n==1 && flags && ((*key>='A' && *key<='Z') || (*key>='0' && *key<='9'))) {
                if (flags==256 && (*key=='C'||*key=='V'||*key=='X'||*key=='A'||*key=='Y'||*key=='Z')) return -1;
                return flags|*key;
            }
            if (key[0]!='F' || n<2 || n>3 || key[1]<'1' || key[1]>'9') return -1;
            int f=key[1]-48;
            if (n==3) f=f*10+key[2]-48;
            return f>12 || (f==4 && flags==512)?-1:flags|(111+f);
        }
        s++;
        int bit=key[0]=='C'&&key[1]=='T'&&key[2]=='R'&&key[3]=='L'&&n==4?256:
            key[0]=='A'&&key[1]=='L'&&key[2]=='T'&&n==3?512:
            key[0]=='S'&&key[1]=='H'&&key[2]=='I'&&key[3]=='F'&&key[4]=='T'&&n==5?1024:0;
        if (!bit || (flags&bit)) return -1;
        flags|=bit;
    }
    return flags?-1:0;
}
static int menu_update(GuiRuntime *g,Ui *c,Wide *text,int create)
{
    Ui *p=c->parent;
    Word owner=p?p->menu:g->menu;
    Uint flags=(c->menu?16:0)|(c->enabled?0:3)|(c->checked?8:0);
    Word id=c->menu?c->menu:32000+c->id%30000;
    Wide *label=gui_alloc(g,4*(wide_length(text)+(c->shortcut?wide_length(c->shortcut):0)+2));
    if (!label) return 0;
    Wide *dest=label;
    for (Wide *s=text;*s;s++) { *dest++=*s; if (*s=='&') *dest++='&'; }
    if (c->hotkey) { *dest++=9; for (Wide *s=c->shortcut;*s;s++) *dest++=*s; }
    if (create && p && p->separator && p->child) USER(AppendMenuW,int,Word,Uint,Word,Word)(owner,0x800,0,0);
    if (p) p->separator=0;
    if (create) c->index=USER(GetMenuItemCount,int,Word)(owner);
    int ok=create?USER(AppendMenuW,int,Word,Uint,Word,Wide*)(owner,flags,id,label):
        USER(ModifyMenuW,int,Word,Uint,Uint,Word,Wide*)(owner,c->index,flags|0x400,id,label);
    gui_free(g,label);
    if (ok) USER(DrawMenuBar,int,Word)(g->hwnd);
    return ok;
}
static int menu_create(GuiRuntime *g,Ui *c,const GuiRequest *q,Wide *text)
{
    if (!g->menu) {
        Word bar=USER(CreateMenu,Word,void)();
        if (!bar || !USER(SetMenu,int,Word,Word)(g->hwnd,bar)) {
            if (bar) USER(DestroyMenu,int,Word)(bar);
            return 0;
        }
        g->menu=bar;
    }
    if (c->kind==UI_MENU) {
        if (c->depth>4 || !(c->menu=USER(CreatePopupMenu,Word,void)())) return 0;
    } else {
        c->enabled=ARG(2,1); c->checked=ARG(3,0);
        if (q->mask&2) {
            c->shortcut=gui_wide(g,q->args[1]);
            if (!c->shortcut || (c->hotkey=hotkey(c->shortcut))<0) return 0;
            for (Ui *a=g->first;a && c->hotkey;a=a->next) if (a->hotkey==c->hotkey) return 0;
        }
    }
    if (menu_update(g,c,text,1)) return 1;
    if (c->menu) USER(DestroyMenu,int,Word)(c->menu);
    return 0;
}
static void menu_activate(GuiRuntime *g,Ui *c)
{
    for (Ui *p=c;p;p=p->parent) if (!p->enabled) return;
    control_event(g,c,GUI_EVENT_command);
}
static int menu_key(GuiRuntime *g,Ui *focus,int key)
{
    int mods=(USER(GetKeyState,short,int)(17)<0?256:0) |
        (USER(GetKeyState,short,int)(18)<0?512:0) | (USER(GetKeyState,short,int)(16)<0?1024:0);
    if (key==9 && (mods&256)) {
        for (Ui *c=focus;c;c=c->parent)
            if (c->kind==UI_TABS && c->count)
                return switch_page(g,c,(c->selected+(mods&1024?c->count-1:1))%c->count,1);
    }
    for (Ui *c=g->first;c;c=c->next) if (c->hotkey && c->hotkey==(mods|key)) {
        menu_activate(g,c); return 1;
    }
    return 0;
}

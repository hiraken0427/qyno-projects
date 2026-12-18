/* Resolve members before the ordinary model, array and value shortcuts. */
enum UiMode { GET, RW, CALL, NEW, HANDLER };
static int ui_receiver(Type ty,const char *group)
{
    if (!strcmp(group,"Container")) return ty==TY_WINDOW || ty==TY_UI_Panel || ty==TY_UI_Page;
    if (!strcmp(group,"Layout")) return ty==TY_WINDOW || ty==TY_UI_Panel;
    if (!strcmp(group,"MenuRoot")) return ty==TY_WINDOW || ty==TY_UI_Menu;
    if (!strcmp(group,"Window")) return ty==TY_WINDOW;
    if (!is_widget(ty)) return 0;
    if (!strcmp(group,"Control")) return 1;
    if (!strcmp(group,"Handler")) return ui_receiver(ty,"Change") || ui_receiver(ty,"Click") || ty==TY_UI_TableView;
    if (!strcmp(group,"Click")) return ty==TY_UI_Button || ty==TY_UI_MenuItem;
    if (!strcmp(group,"Choice")) return ty==TY_UI_Dropdown || ty==TY_UI_List;
    if (!strcmp(group,"Toggle")) return ty==TY_UI_MenuItem || ty==TY_UI_Radio || ty==TY_UI_CheckBox;
    if (!strcmp(group,"Bar")) return ty==TY_UI_Progress || ty==TY_UI_Slider;
    if (!strcmp(group,"Change")) return ty==TY_UI_Tabs || (ty>=TY_UI_TextBox && ty<=TY_UI_Slider);
    if (!strcmp(group,"Edit")) return ty==TY_UI_TextBox || ty==TY_UI_NumberBox;
    if (!strcmp(group,"Numeric")) return ty==TY_UI_NumberBox || ty==TY_UI_Progress || ty==TY_UI_Slider;
    if (!strcmp(group,"Text")) return ty==TY_UI_Menu || ty==TY_UI_MenuItem || ty==TY_UI_Page || ty==TY_UI_StatusBar || ty==TY_UI_TextBox || ty==TY_UI_NumberBox || ty==TY_UI_CheckBox || ty==TY_UI_Radio || ty==TY_UI_Label || ty==TY_UI_Button;
    return !strcmp(type_name(ty)+4,group);
}

/* Negative values have already been rejected for layout arguments.
 * Return -1 for dynamic expressions, checked by control_place at creation. */
static int ui_known(Node *n,int slot,int fallback)
{
    int i=0;
    for (Node *a=n->lhs;a;a=a->next,i++)
        if (n->gui_slots[i]==slot) return is_const_expr(a)?(int)eval_const(a).i:-1;
    return fallback;
}
static int outside_grid(int pos,int span,int count)
{
    if (count<=0) return 0;
    return pos>=count || span>count || (pos>=0 && span>0 && pos>count-span);
}

static int ui_member(Node *node, Node *store)
{
    Node *recv=node->lhs;
    if (!recv || recv->kind!=ND_VAR || !recv->var) return 0;
    Var *v=recv->var;
    if (!is_widget(v->ty) && v->ty!=TY_WINDOW) return 0;
    if (v->is_capture || recv->explicit_value) error_tok(recv->tok,Q38("OWNER","Cannot capture a control","部品を取り込めません"));
    int op=0,mode=0;
    Type ty=TY_NONE;
    const char *args="";
#define THEME_TYPE standard_type(cur_ast,"gui","Theme")
#define TABLE_TYPE standard_type(cur_ast,"io","Table")
#define MAYBE_ROW checked_option_type(node->tok,array_type(TY_STR))
#define STRINGS array_type(TY_STR)
#define MAYBE_TEXT checked_option_type(node->tok,TY_STR)
#define G(id,group,member,result,access,spec) \
    if (!strcmp(node->name,#member) && ui_receiver(v->ty,#group)) { \
        op=UI_##id; mode=access; ty=result; args=spec; }
#include "gui_members.def"
#undef G
    if (!op) {
        if (is_widget(v->ty)) error_tok(node->tok,Q38("PROPERTY","Unknown control member: %s","部品に %s はありません"),node->name);
        return 0;
    }
    if ((op==UI_MENU || op==UI_ITEM || op==UI_PAGE || op==UI_SEPARATOR || op==UI_STATUS)
        && v->ui_root && v->ui_root->ui_started)
        error_tok(node->tok,Q38("PHASE","Create controls before the event loop","イベントループの前に部品を作成してください"));
    if (op==UI_ICON || (op==UI_THEME && store)) {
        if (!store || store->val!=UPDATE_SET || node->kind==ND_MODEL_METHOD || node->inside_canvas)
            error_tok(node->tok,Q38("PROPERTY","Assign a window property","ウィンドウのプロパティに代入してください"));
        Node *a=store->rhs;
        if (op==UI_THEME) {
            check_expected(a,ty);
            if (a->ty!=ty) error_tok(a->tok,Q38("PROPERTY","Expected gui.Theme","gui.Theme が必要です"));
        } else if (a->kind==ND_NONE) a=NULL;
        else {
            if (a->kind!=ND_VAR || !a->var || a->var->ty!=TY_IMAGE || a->explicit_value || a->var->is_capture)
                error_tok(a->tok,Q38("PROPERTY","Expected a local image or none","画像かnoneが必要です"));
            a->ty=TY_IMAGE;
        }
        node->kind=ND_GUI; node->ty=TY_VOID; node->val=op; node->var=v;
        node->lhs=a; node->rhs=NULL; node->nargs=a!=NULL; node->gui_slots[0]=0;
        store->kind=ND_EXPR_STMT; store->rhs=NULL;
        return 1;
    }
    if (op==UI_SHOW_GRAPH || op==UI_LINE_GRAPH) {
        if (store || node->kind!=ND_MODEL_METHOD || node->inside_canvas || !node->nargs ||
            node->nargs>(op==UI_SHOW_GRAPH?1:2)) plot_bad(node);
        node->kind=ND_GUI; node->ty=TY_VOID; node->val=op; node->gui_owner=v;
        node->lhs=node->rhs; node->rhs=NULL;
        reject_named_arguments(node->lhs);
        if (op==UI_SHOW_GRAPH) {
            Node *a=node->lhs;
            if (cur_func->is_async || a->kind!=ND_VAR || !a->var || a->var->ty!=TY_FIGURE) plot_bad(node);
            node->var=a->var; node->lhs=NULL; node->nargs=0;
        } else {
            int i=0;
            for (Node *a=node->lhs;a;a=a->next) {
                check_expected(a,array_type(TY_DOUBLE));
                if (a->ty!=array_type(TY_DOUBLE)) plot_bad(a);
                node->plot_slots[i]=i; i++;
            }
        }
        cur_ast->plot_used=1;
        return 1;
    }
    if (mode==HANDLER) {
        if (!store || store->val!=UPDATE_SET || store->rhs->kind==ND_CALL)
            error_tok(node->tok,Q38("HANDLER","Assign a handler without calling it","関数を呼び出さずに登録してください"));
        Function sig={0};
        sig.ret=TY_VOID; sig.tok=node->tok;
        Node *rhs=store->rhs;
        if (rhs->kind==ND_VAR && !rhs->var) resolve_module_name(rhs);
        if (rhs->kind==ND_FUNCTION_REF) sig.is_async=rhs->func->is_async;
        if (rhs->kind==ND_VAR && rhs->var && type_is_function(rhs->var->ty))
            sig.is_async=function_signature(rhs->var->ty)->is_async;
        if (sig.is_async && (!cur_func->is_async || !cur_func->is_entry))
            error_tok(rhs->tok,Q38("ASYNC","Register async handlers in async main","非同期ハンドラーはasync mainで登録してください"));
        if (node->inside_canvas) error_tok(node->tok,QMSG_1072);
        Type expected=function_type(&sig);
        Node *arg=store->rhs;
        check_expected(arg,expected);
        if (arg->ty!=expected) error_tok(arg->tok,Q38("HANDLER","Expected a function with no arguments","引数のないvoid関数が必要です"));
        node->kind=ND_GUI; node->ty=TY_VOID; node->val=op; node->var=v;
        node->lhs=arg; node->rhs=NULL; node->nargs=1;
        store->kind=ND_EXPR_STMT; store->rhs=NULL;
        return 1;
    }
    if ((v->ty==TY_UI_Menu || v->ty==TY_UI_MenuItem) && op>=UI_VISIBLE && op<=UI_HEIGHT)
        error_tok(node->tok,Q38("PROPERTY","Not a layout control","メニューには使用できません"));
    int call=node->kind==ND_MODEL_METHOD;
    if (call!=(mode==CALL || mode==NEW) || (store && (mode!=RW || store->val!=UPDATE_SET)))
        error_tok(node->tok,Q38("PROPERTY","Invalid use of %s","%s の使い方が正しくありません"),node->name);
    node->var=v;
    node->lhs=store?store->rhs:node->rhs;
    node->rhs=NULL;
    node->ty=store?TY_VOID:ty;
    node->val=op;
    if (store) {
        args=op==UI_DATA?"Tdata":ty==STRINGS?"Aitems":ty==TY_STR?"Stext":ty==TY_BOOL?"Benabled":ty==TY_DOUBLE?"Dvalue":"Ivalue";
        store->kind=ND_EXPR_STMT;
        store->rhs=NULL;
    }
    char spec[512];
    if (mode==NEW) {
        if (v->ui_root && v->ui_root->ui_started)
            error_tok(node->tok,Q38("PHASE","Create controls before the event loop","イベントループの前に部品を作成してください"));
        snprintf(spec,sizeof(spec),"%s |ix iy iwidth iheight benabled bvisible saccessible_name igrow irow icol irow_span icol_span%s",args,ty==TY_UI_Panel?" ipadding igap":"");
        args=spec;
    }
    desktop_args(node,args);
    if (mode==NEW) {
        unsigned mask=0; int i=0;
        for (Node *a=node->lhs;a;a=a->next,i++) {
            int slot=node->gui_slots[i];
            mask|=1u<<slot;
            if ((slot>=12 && slot<=15) || (slot>=19 && slot<=25) || (op==UI_GRID && slot<=1)) {
                if (!is_const_expr(a)) continue;
                long long x=eval_const(a).i;
                int positive=slot==14 || slot==15 || slot==22 || slot==23 || slot<2;
                if (x<positive || (slot==19 && x>1000))
                    error_tok(a->tok,Q38("LAYOUT","Invalid layout dimension","配置の寸法が不正です"));
            }
        }
        int grow=ui_known(node,19,0);
        int fixed=v->ui_kind==UI_ROW?14:15;
        if (op==UI_GRID && (long long)ui_known(node,0,0)*ui_known(node,1,0)>4096)
            error_tok(node->tok,Q38("LAYOUT","A grid supports up to 4096 cells","グリッドの上限は4096セルです"));
        if ((grow>0 && ((mask&(1<<fixed)) || v->ui_kind==UI_GRID)) ||
            (v->ui_kind!=UI_GRID && (mask&0xf00000)) ||
            outside_grid(ui_known(node,20,-1),ui_known(node,22,1),v->ui_rows) ||
            outside_grid(ui_known(node,21,-1),ui_known(node,23,1),v->ui_cols))
            error_tok(node->tok,Q38("LAYOUT","Invalid cell or grow setting","セルの範囲とgrowを確認してください"));
        if (!!(mask&(1<<20))!=!!(mask&(1<<21)) || ((mask&0xc00000) && !(mask&(1<<20))) ||
            ((mask&(1<<12)) && (mask&0xf80000)))
            error_tok(node->tok,Q38("LAYOUT","Invalid cell or absolute position","セルと絶対位置の指定を確認してください"));
    }
    if (op==UI_OPACITY && store && is_const_expr(node->lhs)) {
        double alpha=eval_const(node->lhs).d;
        if (!(alpha>=0 && alpha<=1))
            error_tok(node->tok,Q38("ARG","Opacity must be between 0 and 1","透明度は0から1の間で指定してください"));
    }
    if (op==UI_SORT) {
        int i=0;
        for (Node *a=node->lhs;a;a=a->next,i++) if (node->gui_slots[i]==1) {
            int k=a->val;
            if (a->kind!=ND_NUM || (k!=TY_INT && k!=TY_I64 && k!=TY_I128 && k!=TY_STR && k!=TY_BOOL && k!=TY_DOUBLE && k!=TY_QUAD))
                error_tok(a->tok,Q38("ARG","Invalid sort type","並べ替えの型が不正です"));
        }
    }
    if (op==UI_TEXTBOX) {
        unsigned flags=0; int i=0;
        for (Node *arg=node->lhs;arg;arg=arg->next,i++) if (node->gui_slots[i]==2 || node->gui_slots[i]==3)
            if (is_const_expr(arg) && eval_const(arg).i) flags|=1<<node->gui_slots[i];
        if (flags==12) error_tok(node->tok,Q38("ARG","A password must use one line","パスワードは1行で入力してください"));
    }
    return 1;
}

static void desktop_args(Node *node,const char *spec)
{
    if (node->inside_canvas) error_tok(node->tok,Q38("PHASE","Finish drawing before using the desktop API","描画を終了してからGUIを操作してください"));
    const char *names[32];
    int common=32,lengths[32],count=0,named=0,i=0;
    unsigned required=0,used=0;
    while (*spec) {
        if (*spec=='|') { common=count; spec++; continue; }
        if (*spec==' ') { spec++; continue; }
        if (count==32) fatal(QMSG_0635);
        if (*spec>='A' && *spec<='Z') required |= 1u<<count;
        names[count]=spec++;
        lengths[count++]=strcspn(spec," ");
        spec+=lengths[count-1];
    }
    for (Node **p=&node->lhs; *p; p=&(*p)->next,i++) {
        Node *arg=*p, *tail=arg->next;
        Token *key=arg->arg_name;
        int slot=i;
        if (key) {
            named=1;
            for (slot=0;slot<count;slot++)
                if (same_name(key->loc,key->len,names[slot]+1,lengths[slot])) break;
            if (slot==count) error_tok(key,QMSG_0934,key->len,key->loc);
            if (used&(1u<<slot)) error_tok(key,QMSG_0935,key->len,key->loc);
        } else if (named) error_tok(arg->tok,QMSG_0509);
        if (slot>=count) error_tok(arg->tok,Q38("ARG","Too many arguments","引数が多すぎます"));
        if (slot>=common && !key) error_tok(arg->tok,QMSG_0509);
        node->gui_slots[i]=slot>=common?slot-common+12:slot;
        used |= 1u<<slot;
        arg->next=NULL;
        char kind=names[slot][0] | 32;
        if (kind=='a') check_expected(arg,array_type(TY_STR));
        else check_expr(arg);
        if (kind=='t') {
            if (arg->ty!=standard_type(cur_ast,"io","Table")) error_tok(arg->tok,Q38("ARG","Expected io.Table","io.Table が必要です"));
        } else if (kind=='k') {
            if (type_is_integer(arg->ty)) *p=coerce(arg,TY_INT,arg->tok,"int");
            else if (!type_is_text(arg->ty)) error_tok(arg->tok,Q38("ARG","Expected column name or index","列名か列番号が必要です"));
        } else if (kind=='a') {
            if (arg->ty!=array_type(TY_STR)) error_tok(arg->tok,Q38("ARG","Expected str[]","str[] が必要です"));
        } else if (kind=='d') *p=coerce(arg,TY_DOUBLE,arg->tok,"double");
        else if (kind=='i' && type_is_integer(arg->ty)) {
            *p=coerce(arg,TY_INT,arg->tok,"int");
        } else if (kind=='i') error_tok(arg->tok,Q38("ARG","Integer required","整数が必要です"));
        else if (kind=='s' ? !type_is_text(arg->ty) : arg->ty!=TY_BOOL)
            error_tok(arg->tok,Q38("ARG","Expected %s for %.*s","%s が必要です（%.*s）"),kind=='s'?"str":"bool",lengths[slot],names[slot]+1);
        (*p)->next=tail;
    }
    if (required&~used) error_tok(node->tok,Q38("ARG","Missing required argument","必須の引数がありません"));
    if (common<32 && (((used>>common)&3)==1 || ((used>>common)&3)==2))
        error_tok(node->tok,Q38("ARG","Specify both x and y","xとyを両方指定してください"));
    node->kind=ND_GUI;
    node->nargs=i;
}

static void check_desktop(Node *node)
{
    if (checking_target!=TARGET_WINDOWS) error_tok(node->tok,QMSG_1058);
    if (!cur_func || (cur_func->is_async && !cur_func->is_entry)) error_tok(node->tok,QMSG_1062);
    cur_func->gui_effect=cur_ast->gui_used=1;
    switch (node->val) {
#define DESKTOP(id,ns,name,result,spec) case BI_GUI_##id: node->ty=result; desktop_args(node,spec); break;
#include "gui_functions.def"
#undef DESKTOP
    }
}

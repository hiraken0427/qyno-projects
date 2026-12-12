/* The only owner is the lexical binding. Never expose it as an expression. */
static void check_gui_title(Node *arg)
{
    if (arg->kind == ND_FORMAT) {
        check_print_parts(arg->lhs);
        arg->ty = TY_STR;
    } else {
        check_expr(arg);
        if (!type_is_text(arg->ty)) error_tok(arg->tok, QMSG_1064);
    }
}

static void check_gui(Node *node)
{
    Node *call = node->lhs;
    if (checking_target != TARGET_WINDOWS) error_tok(node->tok, QMSG_1058);
    if (!cur_func || cur_func->is_async) error_tok(node->tok, QMSG_1062);
    cur_func->gui_effect = cur_ast->gui_used = 1;
    node->ty = TY_VOID;
    if (node->val == GUI_NEXT) {
        node->var->ty = standard_type(cur_ast, "gui", "Event");
        node->ty = TY_BOOL;
        return;
    }
    if (node->val == GUI_CLOSE) return;
    if (call->kind != ND_CALL || call->var) error_tok(node->tok, QMSG_1059);
    resolve_module_name(call);
    if (call->kind != ND_BUILTIN || call->val != BI_GUI_OPEN ||
        call->nargs < 1 || call->nargs > 3) error_tok(node->tok, QMSG_1059);
    bind_builtin_options(call, BI_GUI_OPEN);
    check_gui_title(call->lhs);
    Node **next = &call->lhs->next;
    for (int i = 0; i < 2; i++) {
        if (!*next) *next = builtin_option_default(call, builtin_options(BI_GUI_OPEN), i);
        Node *size = *next, *tail = size->next;
        check_expr(size);
        if (!type_is_integer(size->ty)) error_tok(size->tok, QMSG_1065);
        size->next = NULL;
        *next = coerce(size, TY_INT, size->tok, QMSG_1065);
        (*next)->next = tail;
        next = &(*next)->next;
    }
    restore_builtin_option_order(call);
    node->reversed_options = call->reversed_options;
    node->lhs = call->lhs;
}

static int check_window_member(Node *node)
{
    Node *owner = node->lhs;
    if (!owner || owner->kind != ND_VAR || !owner->var || owner->var->ty != TY_WINDOW) return 0;
    if (node->kind == ND_FIELD) {
        if (!strcmp(node->name, "handle")) node->val = GUI_HANDLE;
        else if (!strcmp(node->name, "width")) node->val = GUI_WIDTH;
        else if (!strcmp(node->name, "height")) node->val = GUI_HEIGHT;
        else if (!strcmp(node->name, "focused")) node->val = GUI_FOCUSED;
        else error_tok(node->tok, QMSG_1066);
        node->ty = node->val == GUI_HANDLE ? TY_HWND : node->val == GUI_FOCUSED ? TY_BOOL : TY_INT;
    } else if (!strcmp(node->name, "is_key_down") || !strcmp(node->name, "is_mouse_down")) {
        int key = !strcmp(node->name, "is_key_down");
        const char *type = key ? "Key" : "MouseButton";
        Type expected = standard_type(cur_ast, "gui", type);
        if (node->nargs != 1) error_tok(node->tok, QMSG_1070, node->name, type);
        reject_named_arguments(node->rhs);
        check_expected(node->rhs, expected);
        if (node->rhs->ty != expected) error_tok(node->rhs->tok, QMSG_1070, node->name, type);
        node->val = key ? GUI_IS_KEY_DOWN : GUI_IS_MOUSE_DOWN;
        node->ty = TY_BOOL;
    } else {
        if (strcmp(node->name, "set_title") || node->nargs != 1) error_tok(node->tok, QMSG_1066);
        reject_named_arguments(node->rhs);
        check_gui_title(node->rhs);
        node->val = GUI_TITLE;
        node->ty = TY_VOID;
    }
    node->kind = ND_GUI;
    node->lhs = node->rhs;
    node->rhs = NULL;
    node->var = owner->var;
    return 1;
}

/* Propagate window ownership through synchronous calls before checking tasks. */
static Token *calls_gui(Node *n)
{
    for (; n; n = n->next) {
        if (n->kind == ND_GUI || (n->func && n->func->gui_effect)) return n->tok;
        if (n->kind == ND_MODEL_NEW && type_model(n->ty)->default_builder &&
            type_model(n->ty)->default_builder->gui_effect) return n->tok;
        Node *children[] = {n->lhs,n->rhs,n->cond,n->then,n->els,n->init,n->step,n->end};
        for (unsigned i = 0; i < sizeof(children)/sizeof(*children); i++) {
            Token *site = calls_gui(children[i]);
            if (site) return site;
        }
        for (InputField *field = n->fields; field; field = field->next) {
            Token *site = calls_gui(field->var);
            if (site) return site;
        }
    }
    return NULL;
}

static void check_gui_calls(Ast *ast)
{
    int changed;
    if (!ast->gui_used) return;
    do {
        changed = 0;
        for (Function *f = ast->funcs; f; f = f->next) {
            if (f->is_template || f->gui_effect) continue;
            Token *site = calls_gui(f->body);
            if (!site) continue;
            if (f->is_async) error_tok(site, QMSG_1062);
            f->gui_effect = changed = 1;
        }
    } while (changed);
}

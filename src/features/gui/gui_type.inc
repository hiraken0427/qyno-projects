/* The only owner is the lexical binding. Never expose it as an expression. */
static void check_gui_text(Node *arg, const char *method)
{
    if (arg->kind == ND_FORMAT) {
        check_print_parts(arg->lhs);
        arg->ty = TY_STR;
    } else {
        check_expr(arg);
        if (!type_is_text(arg->ty)) {
            if (method) error_tok(arg->tok, QMSG_1076, 3, method, "str / char");
            error_tok(arg->tok, QMSG_1064);
        }
    }
}

/* Reuse the standard optional-argument binder. Restore source order after
 * checking the declared slots so expressions with side effects run once. */
static void check_draw_call(Node *node, Node *method, int op)
{
    static const BuiltinOptionSpec draw = {0, {{"background", TY_INT, 0xffffff, NULL}}};
    static const BuiltinOptionSpec line = {4, {
        {"color", TY_INT, 0, NULL}, {"thickness", TY_INT, 1, NULL}
    }};
    static const BuiltinOptionSpec rect = {4, {
        {"color", TY_INT, 0, NULL}, {"fill", TY_BOOL, 0, NULL}
    }};
    static const BuiltinOptionSpec circle = {3, {
        {"color", TY_INT, 0, NULL}, {"fill", TY_BOOL, 0, NULL}
    }};
    static const BuiltinOptionSpec text = {3, {
        {"color", TY_INT, 0, NULL}, {"size", TY_INT, 16, NULL}
    }};
    static const BuiltinOptionSpec image = {3, {
        {"width", TY_INT, 0, NULL}, {"height", TY_INT, 0, NULL}
    }};
    if (op == GUI_IMAGE && method->nargs != 3 && method->nargs != 5)
        error_tok(method->tok, QMSG_1082);
    const BuiltinOptionSpec *spec = op == GUI_IMAGE ? &image : op == GUI_DRAW ? &draw : op == GUI_LINE ? &line :
        op == GUI_RECT ? &rect : op == GUI_CIRCLE ? &circle : &text;
    int count = spec->required + (op == GUI_DRAW ? 1 : 2);
    if (method->nargs < spec->required || method->nargs > count)
        error_tok(method->tok, QMSG_1075, method->name);
    if (op == GUI_IMAGE && method->nargs == 3) count = 3;
    node->kind = ND_GUI;
    node->val = op;
    node->ty = TY_VOID;
    node->lhs = method->rhs;
    node->rhs = NULL;
    node->nargs = method->nargs;
    bind_option_spec(node, spec);
    Node **slot = &node->lhs;
    for (int i=0; i<count; i++) {
        int option = i - spec->required;
        if (!*slot) *slot = builtin_option_default(node, spec, option);
        Node *arg = *slot, *tail = arg->next;
        arg->next = NULL;
        if (op == GUI_IMAGE && i == 2) {
            if (arg->kind != ND_VAR || !arg->var || arg->var->ty != TY_IMAGE || arg->explicit_value)
                error_tok(arg->tok, QMSG_1082);
            arg->ty = TY_IMAGE;
        } else if (op == GUI_TEXT && i == 2) {
            check_gui_text(arg, method->name);
        } else {
            check_expr(arg);
            if (option >= 0 && spec->options[option].default_type == TY_BOOL) {
                if (arg->ty != TY_BOOL) error_tok(arg->tok, QMSG_1076, i+1, method->name, "bool");
            } else {
                if (!type_is_integer(arg->ty)) error_tok(arg->tok, QMSG_1076, i+1, method->name, "int");
                *slot = coerce(arg, TY_INT, arg->tok, method->name);
            }
        }
        (*slot)->next = tail;
        slot = &(*slot)->next;
    }
    node->nargs = count;
    restore_builtin_option_order(node);
}

static void check_gui(Node *node)
{
    Node *call = node->lhs;
    if (checking_target != TARGET_WINDOWS) error_tok(node->tok, QMSG_1058);
    if (!cur_func || cur_func->is_async) error_tok(node->tok, QMSG_1062);
    cur_func->gui_effect = cur_ast->gui_used = 1;
    node->ty = TY_VOID;
    if (node->val == GUI_RELEASE_IMAGE) return;
    if (node->val == GUI_LOAD_IMAGE) {
        if (call->nargs != 1 || call->rhs->arg_name) error_tok(call->tok, QMSG_1079);
        node->lhs = call->rhs;
        if (node->lhs->kind == ND_FORMAT) {
            check_print_parts(node->lhs->lhs);
            node->lhs->ty = TY_STR;
        } else {
            check_expr(node->lhs);
            if (!type_is_text(node->lhs->ty)) error_tok(node->lhs->tok, QMSG_1079);
        }
        return;
    }
    if (node->val == GUI_NEXT || node->val == GUI_FRAMES) {
        node->var->ty = standard_type(cur_ast, "gui", "Event");
        node->ty = TY_BOOL;
        return;
    }
    if (node->val == GUI_DRAW) {
        check_draw_call(node, call, GUI_DRAW);
        return;
    }
    if (node->val == GUI_CLOSE || node->val == GUI_DISCARD || node->val == GUI_PRESENT) return;
    if (call->kind != ND_CALL || call->var) error_tok(node->tok, QMSG_1059);
    resolve_module_name(call);
    if (call->kind != ND_BUILTIN || call->val != BI_GUI_OPEN ||
        call->nargs < 1 || call->nargs > 4) error_tok(node->tok, QMSG_1059);
    if (call->lhs->arg_name) error_tok(call->lhs->arg_name, QMSG_0936);
    check_gui_text(call->lhs, NULL);

    /* Keep arguments in lexical order, even for fps=..., height=..., width=...
     * Only the final register assignment depends on the option order. */
    const BuiltinOptionSpec *spec = builtin_options(BI_GUI_OPEN);
    Node **next = &call->lhs->next;
    int used = 0, named = 0, count = 0;
    while (*next) {
        Node *arg = *next, *tail = arg->next;
        Token *name = arg->arg_name;
        int slot = count;
        if (name) {
            named = 1;
            for (slot = 0; slot < 3; slot++) {
                const char *key = spec->options[slot].name;
                if (same_name(name->loc, name->len, key, (int)strlen(key))) break;
            }
            if (slot == 3) error_tok(name, QMSG_0934, name->len, name->loc);
            if (used & (1 << slot)) error_tok(name, QMSG_0935, name->len, name->loc);
        } else if (named) error_tok(arg->tok, QMSG_0509);
        used |= 1 << slot;
        node->gui_slots[count++] = slot;
        arg->next = NULL;
        check_expr(arg);
        const char *message = slot == 2 ? QMSG_1077 : QMSG_1065;
        if (!type_is_integer(arg->ty)) error_tok(arg->tok, message);
        *next = coerce(arg, TY_INT, arg->tok, message);
        (*next)->next = tail;
        next = &(*next)->next;
    }
    for (int slot = 0; slot < 3; slot++) {
        if (used & (1 << slot)) continue;
        node->gui_slots[count++] = slot;
        *next = builtin_option_default(call, spec, slot);
        next = &(*next)->next;
    }
    node->lhs = call->lhs;
}

static int check_window_member(Node *node)
{
    Node *owner = node->lhs;
    if (!owner || owner->kind != ND_VAR || !owner->var) return 0;
    if (owner->var->ty == TY_IMAGE) {
        if (node->kind != ND_FIELD || (strcmp(node->name,"width") && strcmp(node->name,"height")))
            error_tok(node->tok, QMSG_1078);
        node->kind = ND_GUI;
        node->val = !strcmp(node->name,"width") ? GUI_IMAGE_WIDTH : GUI_IMAGE_HEIGHT;
        node->ty = TY_INT;
        node->var = owner->var;
        node->lhs = NULL;
        return 1;
    }
    if (owner->var->ty == TY_CANVAS) {
        node->var = owner->var;
        if (node->kind == ND_FIELD) {
            if (!strcmp(node->name, "width")) node->val = GUI_CANVAS_WIDTH;
            else if (!strcmp(node->name, "height")) node->val = GUI_CANVAS_HEIGHT;
            else error_tok(node->tok, QMSG_1074);
            node->kind = ND_GUI;
            node->ty = TY_INT;
            node->lhs = NULL;
        } else {
            int op = !strcmp(node->name, "line") ? GUI_LINE :
                     !strcmp(node->name, "rect") ? GUI_RECT :
                     !strcmp(node->name, "circle") ? GUI_CIRCLE :
                     !strcmp(node->name, "text") ? GUI_TEXT :
                     !strcmp(node->name, "image") ? GUI_IMAGE : -1;
            if (op < 0) error_tok(node->tok, QMSG_1074);
            check_draw_call(node, node, op);
        }
        return 1;
    }
    if (owner->var->ty != TY_WINDOW) return 0;
    if (!strcmp(node->name, "load_image")) error_tok(node->tok, QMSG_1079);
    if (!strcmp(node->name, "frames")) error_tok(node->tok, QMSG_1080);
    if (!strcmp(node->name, "draw")) error_tok(node->tok, QMSG_1073);
    if (node->kind == ND_FIELD) {
        if (!strcmp(node->name, "handle")) node->val = GUI_HANDLE;
        else if (!strcmp(node->name, "width")) node->val = GUI_WIDTH;
        else if (!strcmp(node->name, "height")) node->val = GUI_HEIGHT;
        else if (!strcmp(node->name, "focused")) node->val = GUI_FOCUSED;
        else if (!strcmp(node->name, "fps")) node->val = GUI_FPS;
        else error_tok(node->tok, QMSG_1066);
        node->ty = node->val == GUI_HANDLE ? TY_HWND : node->val == GUI_FOCUSED ? TY_BOOL : TY_INT;
    } else if (!strcmp(node->name, "run")) {
        if (node->nargs) error_tok(node->tok, QMSG_1075, "run");
        node->val = GUI_RUN;
        node->ty = TY_VOID;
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
        check_gui_text(node->rhs, NULL);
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

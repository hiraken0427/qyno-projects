/* Only the source entry module contributes executable entry candidates. A
 * model main keeps its ordinary receiver and method semantics. */
static void select_entry(Ast *ast)
{
    Function *fn, *main_fn = NULL;
    Var *arg;
    int count;
    for (fn = ast->funcs; fn; fn = fn->next) {
        if (fn->is_internal || fn->contract || fn->tok->source->module != ast->entry ||
            !same_name(fn->name, fn->name_len, "main", 4)) continue;
        if (main_fn) error_tok(fn->tok, QMSG_0918);
        main_fn = fn;
    }
    if (!main_fn) {
        if (ast->check_only) return;
        fatal(QMSG_0291);
    }
    if (main_fn->is_private) error_tok(main_fn->tok, QMSG_0293);
    arg = main_fn->model ? main_fn->params->next : main_fn->params;
    count = main_fn->param_count - (main_fn->model != NULL);
    if (main_fn->infer_return || main_fn->ret != TY_INT || main_fn->is_generic ||
        (count != 0 && (count != 1 || arg->is_ref || arg->is_readonly ||
        arg->ty != array_type(TY_STR) || !arg->dims || arg->dims->bound || arg->default_arg)))
        error_tok(main_fn->tok, QMSG_0292);
    main_fn->is_entry = 1;
    ast->entry_function = main_fn;
}

/* Lower startup into an ordinary local declaration and method call. This keeps
 * construction, GC roots, errors and explicit-close analysis on existing paths.
 * Neither the adapter nor its receiver has a user-visible source name. */
static void prepare_model_entry(Ast *ast)
{
    Function *method = ast->entry_function, *entry, **end;
    Var *object, *arg;
    char *name;
    Node *decl, *ret, *call, *self;
    if (!method || !method->model) return;
    entry = calloc(1, sizeof(*entry));
    object = calloc(1, sizeof(*object));
    if (!entry || !object) fatal(QMSG_0437);
    entry->name_len = (int)strlen(method->model->name) + 1 + method->name_len;
    name = calloc((size_t)entry->name_len + 1, 1);
    if (!name) fatal(QMSG_0437);
    snprintf(name, (size_t)entry->name_len + 1, "%s.%.*s", method->model->name, method->name_len, method->name);
    entry->name = name;
    entry->tok = method->tok; entry->ret = TY_INT; entry->is_private = 1;
    object->name = ""; object->ty = method->model->ty; object->tok = method->tok;
    object->offset = 8; object->is_used = 1;
    entry->locals = object; entry->stack_size = 16;
    decl = init_node(ND_DECL, TY_NONE, method->tok); decl->var = object;
    ret = init_node(ND_RETURN, TY_NONE, method->tok); decl->next = ret;
    call = init_node(ND_CALL, TY_NONE, method->tok); call->func = method;
    call->nargs = method->param_count; ret->lhs = call;
    self = init_node(ND_REFARG, TY_ADDR, method->tok); self->lhs = init_var(object);
    call->lhs = self;
    if (method->params->next) {
        arg = calloc(1, sizeof(*arg));
        if (!arg) fatal(QMSG_0437);
        *arg = *method->params->next; arg->next = arg->vnext = NULL;
        arg->offset = -16; entry->params = arg; entry->param_count = 1;
        self->next = init_var(arg);
    }
    entry->body = decl;
    end = &ast->funcs; while (*end) end = &(*end)->next;
    *end = entry; ast->entry_function = entry;
}

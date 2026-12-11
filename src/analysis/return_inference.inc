/* Check a body once. Return expressions retain their original concrete types
 * until every return has contributed; only then insert conversions and copies. */
static Type common_return_type(Type a, Type b, Token *site)
{
    if (a == TY_NONE || a == b) return b;
    if (a == TY_VOID || b == TY_VOID)
        error_tok(site, QMSG_0524);
    if ((type_is_complex(a) || type_is_complex(b)) && is_number(a) && is_number(b)) return complex_common(a, b);
    if (is_numeric(a) && is_numeric(b)) {
        if(type_is_real(a)||type_is_real(b))return real_common(a,b);
        { Type common = integer_common(a, b); if (common != TY_NONE) return common; }
    }
    if (type_is_text(a) && type_is_text(b)) return TY_STR;
    error_tok(site, QMSG_0637,
        type_name(a), type_name(b));
    return TY_NONE;
}

static void infer_returns(Node *list, Type *result)
{
    Node *n;
    for (n = list; n; n = n->next) {
        if (n->kind == ND_RETURN)
            *result = common_return_type(*result, n->lhs ? n->lhs->ty : TY_VOID, n->tok);
        else if(n->kind==ND_TRY){Node *arm;infer_returns(n->then,result);for(arm=n->els;arm;arm=arm->next)infer_returns(arm->then,result);}
        else if (n->kind == ND_IF) {
            infer_returns(n->then, result); infer_returns(n->els, result);
        } else if (n->kind == ND_GROUP || n->kind == ND_FOR || n->kind == ND_FOREACH || n->kind == ND_WHILE) infer_returns(n->then, result);
    }
}

static void convert_inferred_returns(Node *list, Function *fn)
{
    Node *n;
    for (n = list; n; n = n->next) {
        if (n->kind == ND_RETURN && n->lhs) {
            n->lhs = coerce(n->lhs, fn->ret, n->lhs->tok, QMSG_0636);
            if (type_is_array(fn->ret)) n->lhs = copy_array(n->lhs, fn->return_dims, 0);
            if (type_is_model(fn->ret)) n->lhs = copy_model(n->lhs);
        } else if(n->kind==ND_TRY){Node *arm;convert_inferred_returns(n->then,fn);for(arm=n->els;arm;arm=arm->next)convert_inferred_returns(arm->then,fn);
        } else if (n->kind == ND_IF) {
            convert_inferred_returns(n->then, fn); convert_inferred_returns(n->els, fn);
        } else if (n->kind == ND_GROUP || n->kind == ND_FOR || n->kind == ND_FOREACH || n->kind == ND_WHILE) convert_inferred_returns(n->then, fn);
    }
}

static void ensure_function(Function *fn, Token *site)
{
    Function *saved_func;
    Node *saved_interface;
    int saved_allow,saved_group;
    Var *p;
    DiagnosticCall context;
    if (fn->check_state == 2 || fn->is_internal) return;
    if (fn->generic_origin) diagnostic_enter_call(&context, fn, site);
    check_export_function(fn);
    if (fn->check_state == 1)
        error_tok(site, QMSG_0780,
            fn->name_len, fn->name);
    if (++function_check_depth > MAX_FUNCTION_DEPTH)
        error_tok(site, QMSG_0639, MAX_FUNCTION_DEPTH);
    saved_func = cur_func; saved_allow = allow_void;saved_group=checking_explicit_group;checking_explicit_group=0;
    saved_interface = allowed_interface_use;
    cur_func = fn; allow_void = 0; allowed_interface_use = NULL; fn->check_state = 1;
    check_dims(fn->return_dims);
    for (p = fn->params; p; p = p->next) check_dims(p->dims);
    check_stmts(fn->body);
    if (fn->infer_return) {
        Type result = TY_NONE;
        ArrayDim **end = &fn->return_dims;
        int rank;
        infer_returns(fn->body, &result);
        fn->ret = result == TY_NONE ? TY_VOID : result;
        for (rank = array_rank(fn->ret); rank; rank--) {
            ArrayDim *dim = calloc(1, sizeof(*dim));
            if (!dim) fatal(QMSG_0644);
            dim->limit = -1; dim->checked = 1; dim->tok = fn->tok;
            *end = dim; end = &dim->next;
        }
        convert_inferred_returns(fn->body, fn);
    }
    if (fn->ret != TY_VOID && !fn->is_entry && (fn->model || !same_name(fn->name, fn->name_len, "main", 4)) && !stmts_return(fn->body))
        error_tok(fn->tok, QMSG_0778,
            fn->name_len, fn->name);
    fn->check_state = 2;
    check_export_function(fn);
    if (fn->generic_origin) diagnostic_leave_call(&context);
    cur_func = saved_func; allow_void = saved_allow;checking_explicit_group=saved_group; allowed_interface_use = saved_interface; function_check_depth--;
}

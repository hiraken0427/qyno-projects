static void check_table_builtin(Node *node)
{
    Builtin builtin = (Builtin)node->val;
    const BuiltinOptionSpec *options = builtin_options(builtin);
    int input = builtin_returns_fresh_table(node);
    int path = builtin == BI_CSV_READ || builtin == BI_TSV_READ ||
               builtin == BI_CSV_WRITE || builtin == BI_TSV_WRITE;
    Type table = standard_type(cur_ast, "io", "Table");
    Node **tail = &node->lhs, **slot;
    int max = options->required + 2, index = 0;
    if (node->nargs < options->required || node->nargs > max)
        error_tok(node->tok, QMSG_0841, builtin_name(builtin), options->required, max);
    for (; *tail; tail = &(*tail)->next)
        if ((*tail)->kind == ND_REFARG) error_tok((*tail)->tok, QMSG_0842);
    for (; node->nargs < max; node->nargs++) {
        *tail = builtin_option_default(node, options, node->nargs - options->required);
        tail = &(*tail)->next;
    }

    for (slot = &node->lhs; *slot; slot = &(*slot)->next, index++) {
        Node *arg = *slot, *next = arg->next;
        if (path && index == 0) {
            check_expr(arg);
            if (!type_is_text(arg->ty)) error_tok(arg->tok, QMSG_0843, builtin_name(builtin));
            file_bulk_const_text(arg, 1, 0);
        } else if (input && index == 2) {
            check_expected(arg, TY_I64);
            if (!type_is_integer(arg->ty)) error_tok(arg->tok, QMSG_0829);
            arg = coerce(arg, TY_I64, arg->tok, QMSG_0830);
            if (is_const_expr(arg) && (eval_const(arg).i < 0 || eval_const(arg).i > INT64_MAX - 32))
                error_tok(arg->tok, QMSG_0792);
        } else if (index == max - 1 || (input && index == 1)) {
            check_expr(arg);
            if (arg->ty != TY_BOOL) error_tok(arg->tok, QMSG_0945);
        } else if (input || index == max - 2) {
            check_expected(arg, TY_STR);
            arg = coerce(arg, TY_STR, arg->tok, QMSG_0946);
            if (!input && is_const_expr(arg)) {
                Value value = eval_const(arg);
                if (!((value.len == 1 && value.s[0] == '\n') ||
                      (value.len == 2 && value.s[0] == '\r' && value.s[1] == '\n')))
                    error_tok(arg->tok, QMSG_0955);
            }
        } else {
            check_expected(arg, table);
            arg = coerce(arg, table, arg->tok, QMSG_0947);
        }
        *slot = arg;
        arg->next = next;
    }
    if (!input) {
        Node **value = path ? &node->lhs->next : &node->lhs;
        Node *newline = (*value)->next;
        /* Later arguments may change the original through a ref. */
        if (!is_const_expr(newline) || !is_const_expr(newline->next)) {
            *value = copy_model(*value);
            (*value)->next = newline;
        }
    }
    node->ty = input ? table : path ? TY_I64 : TY_STR;
}

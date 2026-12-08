static void check_table_builtin(Node *node)
{
    Builtin builtin = (Builtin)node->val;
    const BuiltinOptionSpec *options = builtin_options(builtin);
    int input = builtin == BI_CSV_READ || builtin == BI_CSV_PARSE ||
                builtin == BI_TSV_READ || builtin == BI_TSV_PARSE;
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

static Node *table_metadata(Node *call, long long number, const char *text)
{
    Node *arg = calloc(1, sizeof(*arg));
    if (!arg) fatal(QMSG_0437);
    arg->tok = call->tok;
    if (text) {
        arg->kind = ND_STRLIT;
        arg->ty = TY_STR;
        arg->str = (char *)text;
        arg->str_len = (int)strlen(text);
    } else {
        arg->kind = ND_NUM;
        arg->ty = TY_I64;
        arg->val = number;
    }
    return arg;
}

static void check_table_group_by(Node *node)
{
    Node *table = node->lhs, *key = node->rhs;
    if (!key || key->next || key->arg_name) error_tok(node->tok, QMSG_0986);
    if (key->kind == ND_REFARG) error_tok(key->tok, QMSG_0842);
    check_expr(key);
    int selector = TABLE_NAME;
    if (!type_is_text(key->ty)) {
        if (!type_is_integer(key->ty)) error_tok(key->tok, QMSG_0964);
        if (type_is_boxed(key->ty)) selector = TABLE_WIDE_INDEX;
        else {
            selector = TABLE_INDEX;
            key = coerce(key, integer_unsigned(key->ty) ? TY_U64 : TY_I64, key->tok, QMSG_0964);
        }
    }
    if (key->kind != ND_VAR && !is_const_expr(key)) table = copy_model(table);
    table->next = key;
    key->next = table_metadata(node, selector, NULL);
    node->kind = ND_BUILTIN;
    node->val = BI_TABLE_GROUP_BY;
    node->lhs = table;
    node->rhs = NULL;
    node->nargs = 3;
    node->ty = array_type(standard_type(cur_ast, "io", "TableGroup"));
}

static int check_table_method(Node *node)
{
    int group_by = strcmp(node->name, "group_by") == 0;
    int select = strcmp(node->name, "select") == 0;
    if ((!group_by && !select && strcmp(node->name, "column") != 0) ||
        node->lhs->ty != standard_type(cur_ast, "io", "Table")) return 0;
    if (select) {
        Node *columns = node->rhs, *table = node->lhs;
        if (!columns || columns->next || columns->arg_name || columns->kind == ND_REFARG)
            error_tok(node->tok, QMSG_0991);
        if (columns->kind == ND_ARRAY_LITERAL && !columns->lhs) check_expected(columns, array_type(TY_STR));
        else check_expr(columns);
        if (!type_is_array(columns->ty) || array_rank(columns->ty) != 1)
            error_tok(columns->tok, QMSG_0991);
        Type element = array_element(columns->ty);
        if (!type_is_integer(element) && !type_is_text(element)) error_tok(columns->tok, QMSG_0991);
        int selector = type_is_text(element) ? TABLE_NAME : type_is_boxed(element) ? TABLE_WIDE_INDEX : TABLE_INDEX;
        if (columns->kind != ND_VAR && !is_const_expr(columns)) table = copy_model(table);
        table->next = columns;
        columns->next = table_metadata(node, selector, NULL);
        node->kind = ND_BUILTIN;
        node->val = BI_TABLE_SELECT;
        node->lhs = table;
        node->rhs = NULL;
        node->nargs = 3;
        node->ty = table->ty;
        return 1;
    }
    if (group_by) {
        check_table_group_by(node);
        return 1;
    }
    Type output = TY_STR;
    Node *table = node->lhs, *key = node->rhs, *arg, *missing = NULL, *target = NULL;
    if (!key || key->arg_name || node->nargs > 3) error_tok(node->tok, QMSG_0962);
    if (key->kind == ND_REFARG) error_tok(key->tok, QMSG_0842);
    for (arg = key->next; arg; arg = arg->next) {
        Token *name = arg->arg_name;
        Node **option;
        if (!name) error_tok(arg->tok, QMSG_0962);
        if (same_name(name->loc, name->len, "type", 4)) option = &target;
        else if (same_name(name->loc, name->len, "missing", 7)) option = &missing;
        else error_tok(name, QMSG_0934, name->len, name->loc);
        if (*option) error_tok(name, QMSG_0935, name->len, name->loc);
        *option = arg;
    }
    if (target) {
        if (target->kind != ND_NUM) error_tok(target->tok, QMSG_0961);
        output = (Type)target->val;
        if (!type_is_text(output) && output != TY_BOOL && !is_numeric(output))
            error_tok(target->tok, QMSG_0961);
    }
    if (!missing) missing = table_metadata(node, 0, "error");
    key->next = missing->next = NULL;
    check_expr(key);
    int named = type_is_text(key->ty);
    if (!named) {
        if (!type_is_integer(key->ty)) error_tok(key->tok, QMSG_0964);
        key = coerce(key, TY_I64, key->tok, QMSG_0964);
    }
    check_expected(missing, TY_STR);
    missing = coerce(missing, TY_STR, missing->tok, QMSG_0965);
    if (is_const_expr(missing)) {
        Value value = eval_const(missing);
        if (!((value.len == 4 && memcmp(value.s, "skip", 4) == 0) ||
              (value.len == 5 && memcmp(value.s, "error", 5) == 0)))
            error_tok(missing->tok, QMSG_0965);
    }
    if ((key->kind != ND_VAR && !is_const_expr(key)) ||
        (missing->kind != ND_VAR && !is_const_expr(missing))) table = copy_model(table);

    table->next = key;
    key->next = missing;
    int tag = output == TY_STR ? TABLE_STR :
              output == TY_CHAR ? TABLE_CHAR :
              output == TY_BOOL ? TABLE_BOOL : wide_tag(output);
    long long metadata[] = {named ? TABLE_NAME : TABLE_INDEX, output, tag};
    Node **tail = &missing->next;
    for (int i = 0; i < 3; i++) {
        *tail = table_metadata(node, metadata[i], NULL);
        tail = &(*tail)->next;
    }
    *tail = table_metadata(node, 0, type_name(output));
    node->kind = ND_BUILTIN;
    node->val = BI_TABLE_COLUMN;
    node->lhs = table;
    node->rhs = NULL;
    node->nargs = 7;
    node->ty = array_type(output);
    return 1;
}

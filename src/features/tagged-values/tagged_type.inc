static void check_option_value_type(Token *site, Type value)
{
    const Model *path[MAX_PLACE_DEPTH];
    if (value == TY_NONE || array_base(value) == TY_VOID || !map_value_type(value, path, 0))
        error_tok(site, QMSG_1028, type_name(value));
}

static Type checked_option_type(Token *site, Type value)
{
    check_option_value_type(site, value);
    Type ty = option_type(site, value);
    Model *option = type_model(ty);
    if (!option->default_builder) {
        /* Inferred specializations can first appear while checking bodies. */
        prepare_model_builder(cur_ast, option);
        finish_model_builder(option);
    }
    return ty;
}

static void check_result_types(Model *result)
{
    const Model *path[MAX_PLACE_DEPTH];
    Type value = result->tagged_value, error = result->result_error;
    if (value != TY_VOID && (array_base(value) == TY_VOID || !map_value_type(value, path, 0)))
        error_tok(result->tok, QMSG_1032, type_name(value));
    if (array_base(error) == TY_VOID || !map_value_type(error, path, 0))
        error_tok(result->tok, QMSG_1032, type_name(error));
}

static void construct_tagged_value(Node *node, Type ty, Node *value, int present)
{
    ModelField *field = type_model(ty)->fields;
    if (type_is_array(value->ty)) value = copy_array(value, NULL, 0);
    if (type_is_model(value->ty)) value = copy_model(value);

    Node *tag = init_node(ND_FIELD, TY_NONE, node->tok);
    tag->field = field;
    tag->lhs = init_node(ND_BOOL, TY_BOOL, node->tok);
    tag->lhs->val = present;
    Node *payload = init_node(ND_FIELD, TY_NONE, node->tok);
    payload->field = present ? field->next : field->next->next;
    payload->lhs = value;
    tag->next = payload;
    node->kind = ND_MODEL_INIT;
    node->ty = ty;
    node->lhs = tag;
    node->nargs = 2;
}

static void check_option_some(Node *node)
{
    Node *value = node->lhs;
    reject_named_arguments(value);
    check_value_transfer(value);
    construct_tagged_value(node, checked_option_type(node->tok, value->ty), value, 1);
}

static void check_result_constructor(Node *node, Type expected)
{
    Builtin builtin = (Builtin)node->val;
    if (node->nargs != 1) error_tok(node->tok, QMSG_0056, "lib", builtin_name(builtin), 1);
    Node *arg = node->lhs;
    reject_named_arguments(arg);
    if (arg->kind == ND_REFARG) error_tok(arg->tok, QMSG_0283);
    int present = builtin == BI_LIB_OK;
    const char *what = present ? QMSG_1037 : QMSG_1038;
    Type payload = present ? tagged_value_type(expected) : result_error_type(expected);
    int saved = allow_void;
    allow_void = payload == TY_VOID;
    check_expected(arg, payload);
    allow_void = saved;
    check_value_transfer(arg);
    construct_tagged_value(node, expected, coerce(arg, payload, arg->tok, what), present);
}

static const char *tagged_access_message(const Node *node)
{
    if (node->val == TAGGED_ERROR) return QMSG_1036;
    return result_error_type(node->lhs->ty) ? QMSG_1035 : QMSG_1029;
}

static void check_tagged_field(Node *node)
{
    Type receiver = node->lhs->ty;
    Type error = result_error_type(receiver);
    if (!strcmp(node->name, error ? "ok" : "has_value")) {
        node->val = TAGGED_STATUS;
        node->ty = TY_BOOL;
    } else if (!strcmp(node->name, "value")) {
        node->val = TAGGED_VALUE;
        node->ty = tagged_value_type(receiver);
    } else if (error && !strcmp(node->name, "error")) {
        node->val = TAGGED_ERROR;
        node->ty = error;
    } else error_tok(node->tok, QMSG_0445, type_name(receiver), node->name);
    node->kind = ND_TAGGED_ACCESS;
}

static void check_tagged_method(Node *node)
{
    if (strcmp(node->name, "value_or"))
        error_tok(node->tok, QMSG_0446, type_name(node->lhs->ty), node->tok->len, node->tok->loc);
    if (node->nargs != 1)
        error_tok(node->tok, QMSG_0036, node->name, node->nargs);
    reject_named_arguments(node->rhs);
    if (node->rhs->kind == ND_REFARG) error_tok(node->rhs->tok, QMSG_0283);
    node->ty = tagged_value_type(node->lhs->ty);
    int saved = allow_void;
    allow_void = node->ty == TY_VOID;
    check_expected(node->rhs, node->ty);
    allow_void = saved;
    check_value_transfer(node->rhs);
    node->rhs = coerce(node->rhs, node->ty, node->tok,
                       result_error_type(node->lhs->ty) ? QMSG_1037 : QMSG_1030);
    node->val = TAGGED_VALUE_OR;
    node->kind = ND_TAGGED_ACCESS;
}

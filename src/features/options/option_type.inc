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

static void check_option_some(Node *node)
{
    Node *value = node->lhs;
    reject_named_arguments(value);
    check_value_transfer(value);
    Type ty = checked_option_type(node->tok, value->ty);
    ModelField *field = type_model(ty)->fields;
    if (type_is_array(value->ty)) value = copy_array(value, NULL, 0);
    if (type_is_model(value->ty)) value = copy_model(value);

    Node *tag = init_node(ND_FIELD, TY_NONE, node->tok);
    tag->field = field;
    tag->lhs = init_node(ND_BOOL, TY_BOOL, node->tok);
    tag->lhs->val = 1;
    Node *payload = init_node(ND_FIELD, TY_NONE, node->tok);
    payload->field = field->next;
    payload->lhs = value;
    tag->next = payload;
    node->kind = ND_MODEL_INIT;
    node->ty = ty;
    node->lhs = tag;
    node->nargs = 2;
}

static void check_option_method(Node *node)
{
    if (strcmp(node->name, "value_or"))
        error_tok(node->tok, QMSG_0446, type_name(node->lhs->ty), node->tok->len, node->tok->loc);
    if (node->nargs != 1)
        error_tok(node->tok, QMSG_0036, node->name, node->nargs);
    reject_named_arguments(node->rhs);
    if (node->rhs->kind == ND_REFARG) error_tok(node->rhs->tok, QMSG_0283);
    node->ty = option_value_type(node->lhs->ty);
    check_expected(node->rhs, node->ty);
    check_value_transfer(node->rhs);
    node->rhs = coerce(node->rhs, node->ty, node->tok, QMSG_1030);
    node->val = OPTION_VALUE_OR;
    node->kind = ND_OPTION_ACCESS;
}

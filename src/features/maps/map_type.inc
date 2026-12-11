/* lib.Map specializations are nominal values with hidden runtime storage. */
static int map_value_type(Type ty, const Model **path, int depth)
{
    ty = array_base(ty);
    if (ty == TY_FILE || ty == TY_ADDR || ty == TY_GROUP || type_is_task(ty) || type_is_interface(ty))
        return 0;
    if (!type_is_model(ty)) return 1;
    Model *model = type_model(ty);
    for (int i = 0; i < depth; i++) if (path[i] == model) return 1;
    if (depth == MAX_PLACE_DEPTH) return 0;
    path[depth++] = model;
    if (model->map_key) return map_value_type(model->map_value, path, depth);
    for (ModelField *field = model->fields; field; field = field->next)
        if (!map_value_type(field->ty, path, depth)) return 0;
    return 1;
}

static void check_map_type(Model *model)
{
    const Model *path[MAX_PLACE_DEPTH];
    Type key = model->map_key, value = model->map_value;
    if (!type_is_integer(key) && !type_is_text(key) && key != TY_BOOL && !type_is_enum(key))
        error_tok(model->tok, QMSG_1011, type_name(key));
    if (!map_value_type(value, path, 0))
        error_tok(model->tok, QMSG_1012, type_name(value));
    model->state = 2;
}

static int contains_map_value(Type ty, int depth)
{
    ty = array_base(ty);
    if (type_is_map(ty)) return 1;
    if (!type_is_model(ty) || error_common_model(ty) || depth == MAX_PLACE_DEPTH) return 0;
    for (ModelField *field = type_model(ty)->fields; field; field = field->next)
        if (contains_map_value(field->ty, depth + 1)) return 1;
    return 0;
}

static Node *check_map_argument(Node *arg, Type ty, const char *description)
{
    check_expected(arg, ty);
    check_value_transfer(arg);
    return coerce(arg, ty, arg->tok, description);
}

static void check_map_method(Node *node)
{
    Model *map = type_model(node->lhs->ty);
    int operation, count;
    if (!strcmp(node->name, "get")) { operation = MAP_GET; count = 2; }
    else if (!strcmp(node->name, "contains")) { operation = MAP_CONTAINS; count = 1; }
    else if (!strcmp(node->name, "remove")) { operation = MAP_DELETE; count = 1; }
    else if (!strcmp(node->name, "keys")) { operation = MAP_KEY_ARRAY; count = 0; }
    else error_tok(node->tok, QMSG_0022, type_name(map->ty), node->name);

    if (node->nargs != count) error_tok(node->tok, QMSG_1013, node->name, count);
    reject_named_arguments(node->rhs);
    if (operation == MAP_DELETE) check_place(node->lhs);
    if (count) {
        Node *key = node->rhs;
        node->cond = key->next;
        key->next = NULL;
        if (key->kind == ND_REFARG) error_tok(key->tok, QMSG_0283);
        node->rhs = check_map_argument(key, map->map_key, QMSG_1018);
    }
    if (node->cond) {
        if (node->cond->kind == ND_REFARG) error_tok(node->cond->tok, QMSG_0283);
        node->cond = check_map_argument(node->cond, map->map_value, QMSG_1019);
    }
    node->kind = ND_MAP_OP;
    node->val = operation;
    node->ty = operation == MAP_GET ? map->map_value :
               operation == MAP_KEY_ARRAY ? array_type(map->map_key) : TY_BOOL;
}

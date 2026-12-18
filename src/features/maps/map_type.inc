#include "map_runtime.h"
/* Map and Set specializations are nominal values with hidden runtime storage. */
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

static void check_hash_collection_type(Model *model)
{
    const Model *path[MAX_PLACE_DEPTH];
    Type key = model->map_key, value = model->map_value;
    if (!type_is_integer(key) && !type_is_text(key) && key != TY_BOOL && !type_is_enum(key))
        error_tok(model->tok, value == TY_NONE ? QMSG_1021 : QMSG_1011, type_name(key));
    if (value != TY_NONE && !map_value_type(value, path, 0))
        error_tok(model->tok, QMSG_1012, type_name(value));
    model->state = 2;
}

/* The caller has already checked both operands. */
static int check_set_operation(Node *node)
{
    Type lhs = node->lhs->ty, rhs = node->rhs->ty;
    if (!type_is_set(lhs) && !type_is_set(rhs)) return 0;
    const char *method = node->kind == ND_OR ? "union" : node->kind == ND_AND ? "intersection" :
                         node->kind == ND_SUB ? "difference" : "symmetric_difference";
    error_tok(node->tok,Q37("SET","Use a.%s(b) for sets","集合には a.%s(b) を使用してください"),method);
    return 1;
}

static int contains_hash_collection(Type ty, int depth)
{
    ty = array_base(ty);
    if (type_is_hash_collection(ty)) return 1;
    if (!type_is_model(ty) || error_common_model(ty) || depth == MAX_PLACE_DEPTH) return 0;
    for (ModelField *field = type_model(ty)->fields; field; field = field->next)
        if (contains_hash_collection(field->ty, depth + 1)) return 1;
    return 0;
}

static Node *check_map_argument(Node *arg, Type ty, const char *description)
{
    check_expected(arg, ty);
    check_value_transfer(arg);
    return coerce(arg, ty, arg->tok, description);
}

static void check_hash_collection_method(Node *node)
{
    Model *map = type_model(node->lhs->ty);
    int set = map->map_value == TY_NONE;
    int operation;
    if (set) {
        static const struct { const char *name; int operation; } methods[] = {
            {"union", MAP_SET_UNION}, {"intersection", MAP_SET_INTERSECTION},
            {"difference", MAP_SET_DIFFERENCE}, {"symmetric_difference", MAP_SET_XOR}
        };
        for (size_t i=0; i<sizeof(methods)/sizeof(*methods); i++) {
            if (strcmp(node->name,methods[i].name)) continue;
            if (node->nargs!=1) error_tok(node->tok,QMSG_1023,node->name,1);
            reject_named_arguments(node->rhs);
            if (node->rhs->kind==ND_REFARG) error_tok(node->rhs->tok,QMSG_0283);
            check_expected(node->rhs,node->lhs->ty);
            if (node->rhs->ty!=node->lhs->ty)
                error_tok(node->tok,QMSG_1025,type_name(node->lhs->ty),type_name(node->rhs->ty));
            node->kind=ND_SET_OP;
            node->ty=node->lhs->ty;
            node->val=methods[i].operation;
            return;
        }
    }
    if (!set && !strcmp(node->name, "get")) operation = node->nargs == 1 ? MAP_GET_OPTION : MAP_GET;
    else if (!strcmp(node->name, "contains")) operation = MAP_CONTAINS;
    else if (!strcmp(node->name, "remove")) operation = MAP_DELETE;
    else if (set && !strcmp(node->name, "append")) operation = MAP_APPEND;
    else if (!strcmp(node->name, set ? "values" : "keys")) operation = MAP_KEY_ARRAY;
    else error_tok(node->tok, QMSG_0022, type_name(map->ty), node->name);

    int count = operation == MAP_GET ? 2 : operation == MAP_KEY_ARRAY ? 0 : 1;
    if (node->nargs != count)
        error_tok(node->tok, set ? QMSG_1023 : QMSG_1013, node->name, count);
    reject_named_arguments(node->rhs);
    if (operation == MAP_DELETE || operation == MAP_APPEND) check_place(node->lhs);
    if (count) {
        Node *key = node->rhs;
        node->cond = key->next;
        key->next = NULL;
        if (key->kind == ND_REFARG) error_tok(key->tok, QMSG_0283);
        node->rhs = check_map_argument(key, map->map_key, set ? QMSG_1024 : QMSG_1018);
    }
    if (node->cond) {
        if (node->cond->kind == ND_REFARG) error_tok(node->cond->tok, QMSG_0283);
        node->cond = check_map_argument(node->cond, map->map_value, QMSG_1019);
    }
    node->kind = ND_MAP_OP;
    node->val = operation;
    node->ty = operation == MAP_GET_OPTION ? checked_option_type(node->tok, map->map_value) :
               operation == MAP_GET ? map->map_value :
               operation == MAP_KEY_ARRAY ? array_type(map->map_key) : TY_BOOL;
}

#include "map_runtime.h"

static int map_key_kind(Type key)
{
    return type_is_text(key) ? MAP_TEXT_KEY : type_is_wide(key) ? MAP_WIDE_KEY : MAP_SCALAR_KEY;
}

/* RAX is the Map or Set model object. Its private slot owns the table state. */
static void gen_map_slot(void)
{
    x64_load(RAX, RAX, 24);
}

static void gen_map_length(void)
{
    int empty = rt_label("map.length.done");
    gen_map_slot();
    x64_load(RAX, RAX, 0);
    x64_test(RAX, RAX);
    x64_jcc(CC_Z, empty);
    x64_load(RAX, RAX, (int)offsetof(MapData, length));
    x64_bind(empty);
}

/* RAX: state, RDI: key, RSI: value, key-array shape or right-hand Set state.
 * On return RAX is the resulting state, RDI the presence flag, RSI the result. */
static void gen_map_call_raw(int operation, Type key, int snapshot)
{
    x64_mov_imm(RDX, operation);
    x64_mov_imm(R8, map_key_kind(key));
    x64_mov_imm(R9, snapshot);
    x64_call(map_call_label);
}

static void gen_map_call(int operation, Type key, int snapshot)
{
    gen_map_call_raw(operation, key, snapshot);
    gen_pending_check();
}

static void gen_map_runtime(void)
{
    int frame = ((int)sizeof(MapRequest) + 15) & ~15;
    int request = -frame;
    int done = rt_label("map.request.done"), fail = rt_label("map.request.failed");
#define MAP_FIELD(field) (request + (int)offsetof(MapRequest, field))
    gen_wide_request_runtime(map_engine_label, W_MAP);
    rt_enter(map_call_label, frame / 8);
    x64_store(RBP, MAP_FIELD(state), RAX);
    x64_store_imm(RBP, MAP_FIELD(output), 0);
    x64_store(RBP, MAP_FIELD(key), RDI);
    x64_store(RBP, MAP_FIELD(value), RSI);
    x64_store(RBP, MAP_FIELD(operation), RDX);
    x64_store(RBP, MAP_FIELD(key_kind), R8);
    x64_store(RBP, MAP_FIELD(snapshot), R9);
    x64_lea(RDI, RBP, request);
    x64_call(map_engine_label);
    x64_load(RAX, RBP, MAP_FIELD(failed));
    x64_test(RAX, RAX);
    x64_jcc(CC_NZ, fail);
    x64_load(RDI, RBP, MAP_FIELD(bytes));
    x64_test(RDI, RDI);
    x64_jcc(CC_Z, done);
    x64_call(alloc_label);
    x64_store(RBP, MAP_FIELD(output), RAX);
    x64_lea(RDI, RBP, request);
    x64_call(map_engine_label);
    x64_bind(done);
    x64_load(RAX, RBP, MAP_FIELD(state));
    x64_load(RDI, RBP, MAP_FIELD(found));
    x64_load(RSI, RBP, MAP_FIELD(result));
    rt_leave();
    x64_bind(fail);
    collection_runtime_fail(QMSG_1015);
#undef MAP_FIELD
}

static void gen_map_copy_runtime(Model *model)
{
    rt_enter(model->copy_label, 2);
    gen_map_slot();
    x64_load(RAX, RAX, 0);
    x64_xor(RDI, RDI);
    x64_xor(RSI, RSI);
    x64_mov_imm(RDX, MAP_CLONE);
    x64_xor(R8, R8);
    x64_xor(R9, R9);
    x64_call(map_call_label);
    io_rt_check();
    rt_save(1, RAX);
    gen_model_allocate(model);
    x64_load(RDX, RAX, 24);
    rt_load(RCX, 1);
    x64_store(RDX, 0, RCX);
    rt_leave();

    rt_enter(model->equal_label, 0);
    if (type_is_set(model->ty)) {
        gen_map_slot();
        x64_load(RAX, RAX, 0);
        x64_load(RSI, RDI, 24);
        x64_load(RSI, RSI, 0);
        x64_xor(RDI, RDI);
        gen_map_call_raw(MAP_SET_EQUAL, model->map_key, 0);
        x64_mov(RAX, RSI);
    } else x64_xor(RAX, RAX);
    rt_leave();

    rt_enter(model->print_label, 2);
    rt_save(1, RAX);
    gen_write_const(model->map_value == TY_NONE ? "Set(length=" : "Map(length=");
    rt_load(RAX, 1);
    gen_map_length();
    x64_call(print_int_label);
    gen_write_const(")");
    rt_leave();
}

static void gen_set_operation(Node *node)
{
    Model *model = type_model(node->ty);
    int operation;
    switch ((NodeKind)node->val) {
    case ND_OR: operation = MAP_SET_UNION; break;
    case ND_AND: operation = MAP_SET_INTERSECTION; break;
    case ND_SUB: operation = MAP_SET_DIFFERENCE; break;
    default: operation = MAP_SET_XOR; break;
    }

    /* Keep the left operand as it was before the right expression runs. */
    gen_expr(node->lhs);
    gen_map_slot();
    x64_load(RAX, RAX, 0);
    if (node->lhs->kind != ND_SET_OP) {
        x64_xor(RDI, RDI);
        x64_xor(RSI, RSI);
        collection_context(node->tok);
        gen_map_call(MAP_CLONE, model->map_key, 0);
    }
    push();
    gen_expr(node->rhs);
    gen_map_slot();
    x64_load(RSI, RAX, 0);
    pop(RAX);
    x64_xor(RDI, RDI);
    collection_context(node->tok);
    gen_map_call(operation, model->map_key, 0);

    push();
    gen_model_allocate(model);
    pop(RDX);
    x64_load(RCX, RAX, 24);
    x64_store(RCX, 0, RDX);
}

static void gen_map_value_copy(Type value, Token *site)
{
    if (type_is_model(value)) {
        collection_context(site);
        x64_call(type_model(value)->copy_label);
        gen_copy_check(value);
    } else if (type_is_array(value)) {
        collection_context(site);
        collection_shape(value, NULL, RDI);
        x64_xor(RSI, RSI);
        x64_call(array_runtime_label(value, AR_COPY));
        gen_copy_check(value);
    }
}

static void gen_map_require_key(Token *site)
{
    int found = rt_label("map.key.found");
    x64_test(RDI, RDI);
    x64_jcc(CC_NZ, found);
    gen_runtime_raise(site, QMSG_1014, ERROR_RUNTIME_KEY_NOT_FOUND, EX_SOFTWARE);
    x64_bind(found);
}

static void gen_map_lookup(Token *site, Type key, int required)
{
    x64_xor(RSI, RSI);
    collection_context(site);
    gen_map_call(MAP_LOOKUP, key, 0);
    if (required) gen_map_require_key(site);
}

/* A transaction owns a snapshot only when it records the receiver's slot.
 * This lets ordinary updates use the hash table in place. */
static int map_snapshots(Var *root)
{
    for (IoScope *scope = io_scope; scope; scope = scope->outer)
        if (transaction_records(scope, root)) return 1;
    return 0;
}

static void gen_map_key_update(Node *node, Type key, int operation)
{
    PlacePlan plan = place_capture(node->lhs);
    int saved = plan.count + 1;
    int snapshot = map_snapshots(plan.root);
    collection_context(node->tok);
    place_read(&plan);
    gen_expr(node->rhs);
    place_save(&plan, saved, RAX);
    collection_context(node->tok);
    place_read(&plan);
    gen_map_slot();
    if (snapshot) gen_transaction_record(plan.root, RAX, 1);
    push();
    x64_load(RAX, RAX, 0);
    place_load(&plan, RDI, saved);
    x64_xor(RSI, RSI);
    gen_map_call(operation, key, snapshot);
    pop(RDX);
    x64_store(RDX, 0, RAX);
    x64_mov(RAX, RDI);
    if (operation == MAP_INSERT) x64_xor_imm(RAX, 1);
    place_release(&plan);
}

static void gen_map_operation(Node *node)
{
    Model *map = type_model(node->lhs->ty);
    if (node->val == MAP_DELETE || node->val == MAP_APPEND) {
        gen_map_key_update(node, map->map_key, node->val == MAP_APPEND ? MAP_INSERT : MAP_REMOVE);
        return;
    }
    gen_expr(node->lhs);
    if (node->val == MAP_KEY_ARRAY) {
        gen_map_slot();
        x64_load(RAX, RAX, 0);
        x64_xor(RDI, RDI);
        collection_shape(node->ty, NULL, RSI);
        collection_context(node->tok);
        gen_map_call(MAP_KEYS, map->map_key, 0);
        x64_mov(RAX, RSI);
        return;
    }
    push();
    gen_expr(node->rhs);
    push();
    if (node->cond) gen_expr(node->cond);
    else x64_xor(RAX, RAX);
    push();  /* get evaluates its fallback argument even when the key exists */
    x64_load(RAX, RSP, 16);
    gen_map_slot();
    x64_load(RAX, RAX, 0);
    x64_load(RDI, RSP, 8);
    gen_map_lookup(node->tok, map->map_key, node->val == MAP_INDEX);
    if (node->val == MAP_CONTAINS) x64_mov(RAX, RDI);
    else {
        x64_mov(RAX, RSI);
        if (node->val == MAP_GET) {
            int found = rt_label("map.get.found");
            x64_test(RDI, RDI);
            x64_jcc(CC_NZ, found);
            x64_load(RAX, RSP, 0);
            x64_bind(found);
        }
        gen_map_value_copy(map->map_value, node->tok);
    }
    x64_add_imm(RSP, 24);
    depth -= 3;
}

static void gen_map_store(Node *node)
{
    Node *access = node->lhs;
    Model *map = type_model(access->lhs->ty);
    PlacePlan plan = place_capture(access->lhs);
    int key = plan.count + 1, value = plan.count + 2, old = plan.count + 3;
    int snapshot = map_snapshots(plan.root);
    collection_context(node->tok);
    place_read(&plan);
    gen_expr(access->rhs);
    place_save(&plan, key, RAX);
    if (node->val == UPDATE_SET) gen_expr(node->rhs);
    else {
        collection_context(node->tok);
        place_read(&plan);
        gen_map_slot();
        x64_load(RAX, RAX, 0);
        place_load(&plan, RDI, key);
        gen_map_lookup(access->tok, map->map_key, 1);
        place_save(&plan, old, RSI);
        node->init->val = plan.base - old * 8;
        gen_expr(node->cond);
    }
    gen_map_value_copy(map->map_value, node->tok);
    place_save(&plan, value, RAX);
    collection_context(node->tok);
    place_read(&plan);
    gen_map_slot();
    if (snapshot) gen_transaction_record(plan.root, RAX, 1);
    push();
    x64_load(RAX, RAX, 0);
    place_load(&plan, RDI, key);
    place_load(&plan, RSI, value);
    gen_map_call(node->val == UPDATE_SET ? MAP_PUT : MAP_REPLACE, map->map_key, snapshot);
    if (node->val != UPDATE_SET) gen_map_require_key(access->tok);
    pop(RDX);
    x64_store(RDX, 0, RAX);
    place_release(&plan);
}

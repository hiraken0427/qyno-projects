static void gen_aggregate_copy(Type value, Token *site)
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

/* Map lookup returns a presence flag in RDI and the payload in RSI. */
static void gen_option_lookup_result(Model *option, Token *site)
{
    int empty = rt_label("option.lookup.empty");
    int done = rt_label("option.lookup.done");
    x64_test(RDI, RDI);
    x64_jcc(CC_Z, empty);
    x64_mov(RAX, RSI);
    gen_aggregate_copy(option->option_value, site);
    push();
    gen_model_allocate(option);
    pop(RDX);
    x64_load(RCX, RAX, 24);
    x64_store_imm(RCX, 0, 1);
    x64_store(RCX, 8, RDX);
    x64_jmp(done);
    x64_bind(empty);
    gen_model_allocate(option);
    x64_bind(done);
}

static void gen_option_access(Node *node)
{
    gen_expr(node->lhs);
    if (node->val == OPTION_HAS_VALUE) {
        x64_load(RAX, RAX, 24);
        x64_load(RAX, RAX, 0);
        return;
    }

    if (node->rhs) {
        /* Preserve the receiver and evaluate the fallback as a normal argument. */
        push();
        gen_expr(node->rhs);
        pop(RDX);
        x64_load(RDX, RDX, 24);
    } else {
        x64_load(RDX, RAX, 24);
    }
    int present = rt_label("option.access.present");
    int copy = rt_label("option.access.copy");
    x64_load(RCX, RDX, 0);
    x64_test(RCX, RCX);
    x64_jcc(CC_NZ, present);
    if (node->rhs) x64_jmp(copy);
    else gen_runtime_raise(node->tok, QMSG_1029, ERROR_RUNTIME_EMPTY_OPTION, EX_SOFTWARE);
    x64_bind(present);
    x64_load(RAX, RDX, 8);
    x64_bind(copy);
    gen_aggregate_copy(node->ty, node->tok);
}

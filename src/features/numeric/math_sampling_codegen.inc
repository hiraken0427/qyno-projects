/* Reuse the call ABI so ref owners and receiver temporaries are protected
 * across argument evaluation. RQ remains available to random_entropy. */
#define SAMPLE(field) (-1024 + (int)offsetof(MathRequest, field))
static void gen_sampling(Node *node)
{
    Function fn = {0};
    Node call = *node, self = {0};
    fn.label = rt_label("random.sample");
    call.func = &fn;
    if (node->rhs) {
        self = *node->rhs;
        self.next = call.lhs;
        call.lhs = &self;
        call.nargs++;
    }
    gen_call(&call);
    gen_pending_check();
    int done = rt_label("sample.done"), run = rt_label("sample.run"), ready = rt_label("sample.ready"),
        success = rt_label("sample.success");
    x64_jmp(done);
    rt_enter(fn.label, 128);
    for (int j = 0; j < (int)sizeof(MathRequest); j += 8)
        x64_store_imm(RBP, -1024 + j, 0);
    x64_store_imm(RBP, SAMPLE(op),
                  node->val == BI_RANDOM_SHUFFLE  ? NM_SHUFFLE
                  : node->val == BI_RANDOM_CHOICE ? NM_CHOICE
                                                  : NM_NORMAL);
    x64_store_imm(RBP, SAMPLE(to), W_DOUBLE);
    if (type_is_array(node->ty)) {
        collection_shape(node->ty, NULL, RDI);
        x64_store(RBP, SAMPLE(shape), RDI);
    }
    int k = 0;
    for (Node *p = node->lhs; p; p = p->next, k++) {
        int j = node->numeric_slots[k];
        x64_load(RAX, RBP, 16 + (node->nargs - 1 - k) * 8);
        x64_store(RBP, SAMPLE(arg[j]), RAX);
        x64_store_imm(RBP, SAMPLE(tag[j]), 1);
    }
    if (node->rhs) {
        x64_load(RAX, RBP, 16 + 8 * node->nargs);
        x64_load(RAX, RAX, 0);
        x64_load(RAX, RAX, 24);
        x64_store_imm(RBP, SAMPLE(flags), 3);
    } else {
        x64_lea(RAX, R14, RANDOM_STATE);
        x64_load(RCX, R14, RANDOM_INITIALIZED);
        x64_test(RCX, RCX);
        x64_jcc(CC_Z, ready);
        x64_store_imm(RBP, SAMPLE(flags), 3);
    }
    x64_bind(ready);
    x64_store(RBP, SAMPLE(arg[5]), RAX);
    x64_lea_label(RAX, numeric_alloc);
    x64_store(RBP, SAMPLE(allocate), RAX);
    x64_bind(run);
    for (int j = 0; j < 4; j++)
        x64_store(RBP, SAMPLE(saved[j]), heap_regs[j]);
    x64_lea(RDI, RBP, -1024);
    x64_call(numeric_label);
    for (int j = 0; j < 2; j++)
        x64_load(heap_regs[j], RBP, SAMPLE(saved[j]));
    x64_load(R8, RBP, SAMPLE(status));
    x64_test(R8, R8);
    x64_jcc(CC_Z, success);
    const int codes[] = {ERROR_MATH_DOMAIN, ERROR_RUNTIME_NON_FINITE_VALUE,
                         ERROR_RUNTIME_EMPTY_COLLECTION, ERROR_RUNTIME_ARITHMETIC_OVERFLOW};
    const int status[] = {NM_DOMAIN, NM_FINITE, NM_EMPTY, NM_OVERFLOW};
    const char *msg[] = {QMSG_1106, QMSG_1111, QMSG_0975, QMSG_1109};
    for (int j = 0; j < 4; j++) {
        int next = rt_label("sample.next");
        rt_cmp(R8, status[j]);
        x64_jcc(CC_NZ, next);
        x64_lea_data(RAX, prog_add_str(prog, msg[j], strlen(msg[j])));
        x64_mov_imm(RDI, codes[j]);
        x64_mov_imm(RSI, EX_SOFTWARE);
        x64_call(runtime_raise_label);
        rt_leave();
        x64_bind(next);
    }
    x64_bind(success);
    if (!node->rhs) {
        int skip = rt_label("sample.skip"), mark = rt_label("sample.mark");
        x64_load(RAX, RBP, SAMPLE(flags));
        x64_test(RAX, RAX);
        x64_jcc(CC_Z, skip);
        rt_cmp(RAX, 1);
        x64_jcc(CC_NZ, mark);
        random_entropy();
        x64_load(RAX, RBP, RQOFF(seed_value));
        x64_store(RBP, SAMPLE(arg[4]), RAX);
        x64_store_imm(RBP, SAMPLE(flags), 2);
        x64_jmp(run);
        x64_bind(mark);
        x64_store_imm(R14, RANDOM_INITIALIZED, 1);
        x64_bind(skip);
    }
    x64_load(RAX, RBP, SAMPLE(result));
    rt_leave();
    x64_bind(done);
}
#undef SAMPLE

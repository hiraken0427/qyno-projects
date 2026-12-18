/* Reserve the request after evaluating the arguments so exceptions and GC
 * see ordinary expression slots throughout evaluation. */
static int numeric_label, numeric_alloc;
#define MATH_SLOT(field) ((int)offsetof(MathRequest, field))
static int numeric_tag(Type ty)
{
    ty = array_base(ty);
    return type_is_complex(ty) ? complex_tag(ty) : ty == TY_BOOL ? 1 : wide_tag(ty);
}
/* Switch from the SysV kernel's saved registers to the caller's GC state. */
static const Reg heap_regs[] = {R12, R13, R14, R15};
static void gen_math_allocator(void)
{
    numeric_alloc = rt_label("numeric.alloc");
    rt_enter(numeric_alloc, 6);
    rt_save(5, RDI);
    for (int i = 0; i < 4; i++) {
        rt_save(i + 1, heap_regs[i]);
        x64_load(heap_regs[i], RDI, MATH_SLOT(saved[i]));
    }
    x64_mov(RDI, RSI);
    x64_call(alloc_label);
    rt_load(RDI, 5);
    for (int i = 0; i < 4; i++) {
        x64_store(RDI, MATH_SLOT(saved[i]), heap_regs[i]);
        rt_load(heap_regs[i], i + 1);
    }
    rt_leave();
}
static void gen_numeric(Node *node)
{
    int frame = (sizeof(MathRequest) + 15) & ~15;
    for (Node *p = node->lhs; p; p = p->next) {
        gen_expr(p);
        push();
    }
    x64_sub_imm(RSP, frame);
    depth += frame / 8;
    for (int i = 0; i < frame; i += 8)
        x64_store_imm(RSP, i, 0);
    int k = 0;
    for (Node *p = node->lhs; p; p = p->next, k++) {
        int j = node->numeric_slots[k];
        x64_load(RAX, RSP, frame + (node->nargs - 1 - k) * 8);
        x64_store(RSP, MATH_SLOT(arg[j]), RAX);
        x64_store_imm(RSP, MATH_SLOT(tag[j]), numeric_tag(p->ty));
        x64_store_imm(RSP, MATH_SLOT(rank[j]), array_rank(p->ty));
    }
    x64_store_imm(RSP, MATH_SLOT(op),
                  node->numeric_operation ? node->numeric_operation : node->val - BI_MATH_SIGN);
    x64_store_imm(RSP, MATH_SLOT(to), numeric_tag(node->ty));
    x64_store_imm(RSP, MATH_SLOT(flags), node->numeric_flags);
    if (type_is_array(node->ty)) {
        collection_shape(node->ty, NULL, RDI);
        x64_store(RSP, MATH_SLOT(shape), RDI);
        x64_store_imm(RSP, MATH_SLOT(out_rank), array_rank(node->ty));
    }
    x64_lea_label(RAX, numeric_alloc);
    x64_store(RSP, MATH_SLOT(allocate), RAX);
    for (int i = 0; i < 4; i++)
        x64_store(RSP, MATH_SLOT(saved[i]), heap_regs[i]);
    x64_mov(RDI, RSP);
    x64_call(numeric_label);
    for (int i = 0; i < 2; i++)
        x64_load(heap_regs[i], RSP, MATH_SLOT(saved[i]));
    x64_load(R8, RSP, MATH_SLOT(status));
    x64_load(RAX, RSP, MATH_SLOT(result));
    if (type_is_complex(node->ty) || (type_is_wide(node->ty) && node->ty != TY_HALF)) {
        x64_mov_imm(RDI, node->ty == TY_C256 ? 32 : 16);
        x64_call(alloc_label);
        x64_load(RCX, RSP, MATH_SLOT(result));
        x64_store(RAX, 0, RCX);
        x64_load(RCX, RSP, MATH_SLOT(result) + 8);
        x64_store(RAX, 8, RCX);
        if (node->ty == TY_C256) {
            x64_load(RCX, RSP, MATH_SLOT(imaginary)); x64_store(RAX, 16, RCX);
            x64_load(RCX, RSP, MATH_SLOT(imaginary)+8); x64_store(RAX, 24, RCX);
        }
    }
    x64_load(R8, RSP, MATH_SLOT(status));
    x64_load(R9, RSP, MATH_SLOT(detail));
    x64_add_imm(RSP, frame + 8 * k);
    depth -= frame / 8 + k;
    int done = new_label("math.ok");
    x64_test(R8, R8);
    x64_jcc(CC_Z, done);
    const int codes[] = {0,
                         ERROR_MATH_DOMAIN,
                         ERROR_RUNTIME_DIVISION_BY_ZERO,
                         ERROR_RUNTIME_NON_FINITE_VALUE,
                         ERROR_RUNTIME_ARITHMETIC_OVERFLOW,
                         ERROR_SHAPE_MISMATCH,
                         ERROR_RUNTIME_EMPTY_COLLECTION,
                         ERROR_SINGULAR_MATRIX,
                         ERROR_RANK_DEFICIENT};
    const char *messages[] = {NULL,      QMSG_1106, QMSG_1110, QMSG_1111, QMSG_1109,
                              QMSG_1112, QMSG_0975, QMSG_1115, QMSG_1116};
    for (int j = 1; j <= NM_RANK; j++) {
        int next = new_label("math.next");
        rt_cmp(R8, j);
        x64_jcc(CC_NZ, next);
        if (runtime_error_can_propagate()) {
            int plain = new_label("math.plain");
            x64_lea_data(RAX, prog_add_str(prog, messages[j], strlen(messages[j])));
            x64_test(R9, R9);
            x64_jcc(CC_Z, plain);
            x64_mov(RDI, R9);
            x64_call(concat_label);
            x64_bind(plain);
            push();
            gen_os_context(node->tok, NULL, NULL);
            pop(RAX);
            x64_mov_imm(RDI, codes[j]);
            x64_mov_imm(RSI, EX_SOFTWARE);
            x64_call(runtime_raise_label);
            gen_pending_check();
        } else
            gen_runtime_raise(node->tok, messages[j], codes[j], EX_SOFTWARE);
        x64_bind(next);
    }
    x64_bind(done);
}
#undef MATH_SLOT

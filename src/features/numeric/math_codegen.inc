/* Reserve the request after evaluating the arguments so exceptions and GC
 * see ordinary expression slots throughout evaluation. */
static int numeric_label;
#define MATH_SLOT(field) ((int)offsetof(MathRequest, field))
static int numeric_tag(Type ty)
{
    return ty == TY_C64 ? NM_C64 : ty == TY_C128 ? NM_C128 : ty == TY_BOOL ? 1 : wide_tag(ty);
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
    }
    x64_store_imm(RSP, MATH_SLOT(op),
                  node->numeric_operation ? node->numeric_operation : node->val - BI_MATH_SIGN);
    x64_store_imm(RSP, MATH_SLOT(to), numeric_tag(node->ty));
    x64_mov(RDI, RSP);
    x64_call(numeric_label);
    x64_load(R8, RSP, MATH_SLOT(status));
    x64_load(RAX, RSP, MATH_SLOT(result));
    if (type_is_complex(node->ty) || (type_is_wide(node->ty) && node->ty != TY_HALF)) {
        x64_mov_imm(RDI, 16);
        x64_call(alloc_label);
        x64_load(RCX, RSP, MATH_SLOT(result));
        x64_store(RAX, 0, RCX);
        x64_load(RCX, RSP, MATH_SLOT(result) + 8);
        x64_store(RAX, 8, RCX);
    }
    x64_add_imm(RSP, frame + 8 * k);
    depth -= frame / 8 + k;
    int done = new_label("math.ok");
    x64_test(R8, R8);
    x64_jcc(CC_Z, done);
    const int codes[] = {0, ERROR_MATH_DOMAIN, ERROR_RUNTIME_DIVISION_BY_ZERO,
                         ERROR_RUNTIME_NON_FINITE_VALUE, ERROR_RUNTIME_ARITHMETIC_OVERFLOW};
    const char *messages[] = {NULL, QMSG_1106, QMSG_1110, QMSG_1111, QMSG_1109};
    for (int j = 1; j <= NM_OVERFLOW; j++) {
        int next = new_label("math.next");
        rt_cmp(R8, j);
        x64_jcc(CC_NZ, next);
        gen_runtime_raise(node->tok, messages[j], codes[j], EX_SOFTWARE);
        x64_bind(next);
    }
    x64_bind(done);
}
#undef MATH_SLOT

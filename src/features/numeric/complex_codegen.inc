/* Immutable two-component boxes keep the existing eight-byte scalar ABI.
 * A null box is the default value 0+0i. GC scans boxes and aggregate slots. */
static void gen_complex_constructor(Node *node)
{
    Node *arg; int base;
    x64_sub_imm(RSP, 16); depth += 2; base = emitting_function->stack_size + depth * 8;
    x64_store_imm(RBP, -base, 0); x64_store_imm(RBP, -base + 8, 0);
    for (arg = node->lhs; arg; arg = arg->next) {
        /* Keep a finite source finite until nm_pair checks narrowing. */
        gen_expr(arg); gen_convert(arg->ty, TY_QUAD);
        x64_store(RBP, -base + arg->option_index * 8, RAX);
    }
    x64_load(RAX, RBP, -base); x64_load(RDI, RBP, -base + 8);
    gen_pair(PAIR_MAKE,TY_QUAD,node->ty,node->tok);
    x64_add_imm(RSP, 16); depth -= 2;
}
static void print_component(Type ty, int op)
{
    Type part = complex_component(ty);
    rt_load(RAX,1); gen_pair(op,ty,part,NULL);
    x64_mov_imm(RDI,10); x64_mov_imm(RSI,-1);
    gen_wide(W_FORMAT,part,part,0,NULL); x64_call(print_str_label);
}
static void gen_complex_runtime(void)
{
    for (int j=0;j<4;j++) {
        Type ty = TY_C32+j;
        int positive=new_label("complex.plus"), mag=new_label("complex.mag");
        rt_enter(complex_print_labels[j],2); rt_save(1,RAX);
        print_component(ty, PAIR_REAL);
        rt_load(RAX,1); gen_pair(PAIR_SIGN,ty,TY_BOOL,NULL);
        x64_test(RAX,RAX); x64_jcc(CC_Z,positive);
        gen_write_const(" - i"); x64_jmp(mag);
        x64_bind(positive); gen_write_const(" + i");
        x64_bind(mag); print_component(ty, PAIR_MAG); rt_leave();
    }
}

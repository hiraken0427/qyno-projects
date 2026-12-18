static void gen_complex_input_runtime(void)
{
    for (int j = 0; j < 4; j++) {
        x64_bind(complex_parse_labels[j]);
        x64_mov_imm(R8,W_PAIR_READ); x64_mov_imm(R9,complex_tag(TY_C32+j));
        x64_xor(R10,R10); x64_xor(R11,R11); x64_jmp(wide_call_label);
    }
}

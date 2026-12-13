/* Bridge the QYNO stack convention to the Windows x64 C calling convention. */
static size_t dll_wide_name(const char *name)
{
    Buffer wide;
    size_t remaining = strlen(name), offset;
    buf_init(&wide);
    while (remaining) {
        uint32_t cp;
        size_t width;
        if (!utf8_next((const unsigned char *)name, remaining, &cp, &width))
            fatal(QMSG_0437);
        name += width;
        remaining -= width;
        if (cp > 0xffff) {
            uint32_t high = 0xd800 + ((cp - 0x10000) >> 10);
            buf_add_u8(&wide, (uint8_t)high);
            buf_add_u8(&wide, (uint8_t)(high >> 8));
            cp = 0xdc00 + ((cp - 0x10000) & 0x3ff);
        }
        buf_add_u8(&wide, (uint8_t)cp);
        buf_add_u8(&wide, (uint8_t)(cp >> 8));
    }
    buf_add_u8(&wide, 0);
    buf_add_u8(&wide, 0);
    offset = prog_add_str(prog, (const char *)wide.data, wide.len) + 8;
    buf_free(&wide);
    return offset;
}

static void gen_dll_error(Function *fn, int code, const char *format)
{
    size_t size = strlen(format) + strlen(fn->dll->dll_name) + (size_t)fn->name_len + 1;
    char *message = malloc(size);
    if (!message) fatal(QMSG_0437);
    snprintf(message, size, format, fn->dll->dll_name, fn->name);
    x64_lea_data(RAX, prog_add_str(prog, message, strlen(message)));
    free(message);
    x64_mov_imm(RDI, code);
    x64_mov_imm(RSI, EX_SOFTWARE);
    x64_call(runtime_raise_label);
    x64_jmp(io_function_error);
}

static void gen_dll_function(Function *fn)
{
    static const Reg integer_regs[] = {RCX, RDX, R8, R9};
    const int load_library_search_system32 = 0x800;
    const int load_library_search_application_dir = 0x200;
    int handle = STATE_SIZE + 8 * fn->dll->dll_handle_slot;
    int address = STATE_SIZE + 8 * fn->dll_symbol_slot;
    int stack_bytes = ((fn->param_count > 4 ? fn->param_count : 4) * 8 + 15) & ~15;
    int resolved = rt_label("dll.symbol.cached"), loaded = rt_label("dll.loaded");
    int load_failed = rt_label("dll.load.failed"), symbol_failed = rt_label("dll.symbol.failed");
    size_t dll_name = dll_wide_name(fn->dll->dll_name);
    size_t symbol_name = prog_add_data(prog, fn->name, (size_t)fn->name_len + 1);
    Var *param;
    int i;

    /* Each argument slot belongs to this invocation. Keep already converted
     * buffers rooted on the stack while later arguments allocate or fail. */
    for (param = fn->params; param; param = param->next) {
        if (param->ty != TY_STR) continue;
        x64_load(RAX, RBP, -param->offset);
        x64_call(param->dll_utf16 ? dll_utf16_label : dll_utf8_label);
        gen_pending_check();
        x64_store(RBP, -param->offset, RAX);
    }

    /* Shadow space, then the slots for parameters after the first four. */
    x64_and_imm(RSP, -16);
    while (stack_bytes >= 4096) {
        x64_sub_imm(RSP, 4096);
        x64_store_imm(RSP, 0, 0);
        stack_bytes -= 4096;
    }
    if (stack_bytes) x64_sub_imm(RSP, stack_bytes);

    x64_load(R11, R14, address);
    x64_test(R11, R11);
    x64_jcc(CC_NZ, resolved);
    x64_load(RAX, R14, handle);
    x64_test(RAX, RAX);
    x64_jcc(CC_NZ, loaded);
    x64_lea_data(RCX, dll_name);
    x64_xor(RDX, RDX);
    x64_mov_imm(R8, load_library_search_system32);
    x64_call_import(IMP_LOAD_LIBRARY_EX_W);
    x64_test(RAX, RAX);
    x64_jcc(CC_NZ, loaded);
    x64_lea_data(RCX, dll_name);
    x64_xor(RDX, RDX);
    x64_mov_imm(R8, load_library_search_application_dir);
    x64_call_import(IMP_LOAD_LIBRARY_EX_W);
    x64_test(RAX, RAX);
    x64_jcc(CC_Z, load_failed);
    x64_bind(loaded);
    x64_store(R14, handle, RAX);
    x64_mov(RCX, RAX);
    x64_lea_data(RDX, symbol_name);
    x64_call_import(IMP_GET_PROC_ADDRESS);
    x64_test(RAX, RAX);
    x64_jcc(CC_Z, symbol_failed);
    x64_store(R14, address, RAX);
    x64_mov(R11, RAX);

    x64_bind(resolved);
    for (param = fn->params, i = 0; param; param = param->next, i++) {
        x64_load(R10, RBP, -param->offset);
        if (i >= 4) x64_store(RSP, i * 8, R10);
        else if (param->ty == TY_FLOAT) x64_movd_to_xmm(i, R10);
        else if (param->ty == TY_DOUBLE) x64_movq_to_xmm(i, R10);
        else x64_mov(integer_regs[i], R10);
    }
    x64_call_register(R11);
    if (fn->ret == TY_FLOAT) x64_movd_from_xmm(RAX, 0);
    else if (fn->ret == TY_DOUBLE) x64_movq_from_xmm(RAX, 0);
    else if (fn->ret == TY_VOID) x64_xor(RAX, RAX);
    else if (fn->ret == TY_BOOL) {
        /* Win32 BOOL is a 32-bit integer. Any nonzero low DWORD is true. */
        gen_integer_normalize(TY_U32);
        x64_test(RAX, RAX);
        x64_setcc(CC_NZ, RAX);
        x64_movzx8(RAX, RAX);
    } else if (type_is_integer(fn->ret)) gen_integer_normalize(fn->ret);
    x64_jmp(return_label);

    x64_bind(load_failed);
    gen_dll_error(fn, ERROR_RUNTIME_DLL_LOAD, QMSG_1049);
    x64_bind(symbol_failed);
    gen_dll_error(fn, ERROR_RUNTIME_DLL_SYMBOL, QMSG_1050);
}

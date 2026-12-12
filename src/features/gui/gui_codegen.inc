/* R14 is rooted for the lifetime of the application, including modal loops.
 * The engine never retains pointers to user values, titles or event models. */
#define GUI_SLOT(field) (gui_offset + (int)offsetof(GuiRuntime,field))

static void gen_gui_runtime(void)
{
    if (!gui_enabled) return;
    rt_enter(gui_bridge_label, 0);
    x64_lea(RDI, R14, gui_offset);
    x64_and_imm(RSP, -16);
    x64_call(gui_engine_label);
    rt_leave();

    x64_provide(gui_engine_label);
    while (x64_output_enabled() && prog->text.len % 16) {
        unsigned char nop = 0x90;
        x64_blob(&nop, 1);
    }
    x64_directive(".p2align 4");
    x64_blob(gui_blob, GUI_ENTRY_OFFSET);
    x64_bind(gui_engine_label);
    x64_blob(gui_blob + GUI_ENTRY_OFFSET, sizeof(gui_blob) - GUI_ENTRY_OFFSET);

    rt_enter(gui_failure_label, 1);
    rt_save(1, RAX);
    const int codes[] = { ERROR_WINDOW_SIZE, ERROR_WINDOW_ACTIVE, ERROR_WINDOW_CREATE };
    const char *messages[] = { QMSG_1067, QMSG_1063, QMSG_1068 };
    int chosen = new_label("gui.failure.message");
    for (int i=0; i<3; i++) {
        int next = new_label("gui.failure.next");
        rt_cmp(RAX, codes[i]);
        x64_jcc(CC_NZ, next);
        x64_lea_data(RAX, prog_add_str(prog, messages[i], strlen(messages[i])));
        x64_jmp(chosen);
        x64_bind(next);
    }
    x64_lea_data(RAX, prog_add_str(prog, QMSG_1069, strlen(QMSG_1069)));
    x64_bind(chosen);
    x64_lea(RDI, R14, GUI_SLOT(error_length));
    x64_call(concat_label);
    rt_load(RDI, 1);
    x64_mov_imm(RSI, EX_SOFTWARE);
    x64_call(runtime_raise_label);
    rt_leave();
}

static void gen_gui(Node *node)
{
    int op = (int)node->val;
    int done;
    if (op == GUI_HANDLE || op == GUI_WIDTH || op == GUI_HEIGHT) {
        x64_load(RAX, R14, op == GUI_HANDLE ? GUI_SLOT(hwnd) :
                 op == GUI_WIDTH ? GUI_SLOT(width) : GUI_SLOT(height));
        return;
    }

    done = new_label("gui.done");
    if (op == GUI_CLOSE) {
        /* Failed opens, including an attempt to reopen from a helper, must
         * never unwind somebody else's window. */
        x64_load(RAX, RBP, -node->var->offset);
        x64_test(RAX, RAX);
        x64_jcc(CC_Z, done);
        x64_store_imm(RBP, -node->var->offset, 0);
        gen_os_context(node->tok, "gui", "close");
    } else if (op == GUI_OPEN || op == GUI_TITLE) {
        Node *title = node->lhs;
        if (op == GUI_OPEN) {
            x64_store_imm(RBP, -node->var->offset, 0);
            /* A function value may hide a call from static effect analysis. */
            if (async_enabled) {
                int sync = new_label("gui.sync");
                x64_load(RAX, R14, ASYNC_STATE_RUNTIME);
                x64_test(RAX, RAX);
                x64_jcc(CC_Z, sync);
                x64_load(RAX, RAX, (int)offsetof(AsyncRuntime,current));
                x64_test(RAX, RAX);
                x64_jcc(CC_Z, sync);
                gen_runtime_raise(node->tok, QMSG_1062, ERROR_WINDOW_OPERATION, EX_SOFTWARE);
                x64_bind(sync);
            }
        }
        if (title->kind == ND_FORMAT) gen_capture_parts(title->lhs, 1);
        else gen_expr(title);
        push();
        if (op == GUI_OPEN) {
            gen_expr(title->next);
            push();
            gen_expr(title->next->next);
            push();
        }
        gen_os_context(node->tok, "gui", op == GUI_OPEN ? "open" : "set_title");
        x64_load(RAX, RSP, op == GUI_OPEN ? 16 : 0);
        x64_call(dll_utf16_label);
        gen_pending_check();
        x64_mov(RDX, RAX);
        if (op == GUI_OPEN) {
            pop(node->reversed_options ? RCX : R8);
            pop(node->reversed_options ? R8 : RCX);
        }
        pop(R11);
    } else gen_os_context(node->tok, "gui", "events");

    x64_mov_imm(RSI, op);
    x64_call(gui_bridge_label);
    int success = new_label("gui.success");
    x64_test(RAX, RAX);
    x64_jcc(CC_Z, success);
    x64_call(gui_failure_label);
    gen_pending_check();
    x64_bind(success);
    if (op == GUI_OPEN) x64_store_imm(RBP, -node->var->offset, 1);
    if (op == GUI_NEXT) {
        x64_load(RCX, R14, GUI_SLOT(event));
        x64_xor(RAX, RAX);
        rt_cmp(RCX, -1);
        x64_jcc(CC_Z, done);
        gen_model_allocate(type_model(node->var->ty));
        x64_store(RBP, -node->var->offset, RAX);
        x64_load(RDX, RAX, 24);
        int slots[] = {GUI_SLOT(event), GUI_SLOT(event_width), GUI_SLOT(event_height)};
        for (int i=0; i<3; i++) {
            x64_load(RCX, R14, slots[i]);
            x64_store(RDX, i*8, RCX);
        }
        x64_store_imm(R14, GUI_SLOT(event), -1);
        x64_mov_imm(RAX, 1);
    }
    x64_bind(done);
}
#undef GUI_SLOT

#include "../../../generated/plot_blob.h"
#define PS(f) ((int)offsetof(PlotRequest, f))
static int plot_bridge, plot_entry;
static int plot_tag(Type t) {
    t = array_base(t);
    if (standard_type_named(t, "io", "Table"))
        return PT_TABLE;
    if (standard_type_named(t, "time", "DateTime"))
        return PT_DATE;
    if (t == TY_STR || t == TY_CHAR)
        return PT_STRING;
    if (type_is_function(t))
        return PT_FUNC;
    if (t == TY_BOOL)
        return PT_BOOL;
    return wide_tag(t);
}
static void gen_invoke(Node *node);
static void call_plot(void) {
    for (int i = 0; i < 4; i++)
        x64_store(RSP, PS(net.saved[i]), heap_regs[i]);
    x64_mov(RDI, RSP);
    x64_call(plot_bridge);
    for (int i = 0; i < 2; i++)
        x64_load(heap_regs[i], RSP, PS(net.saved[i]));
}
static void gen_plot(Node *n) {
    int frame = (sizeof(PlotRequest) + 15) & ~15;
    for (Node *p = n->lhs; p; p = p->next) {
        gen_expr(p);
        push();
    }
    x64_sub_imm(RSP, frame);
    depth += frame / 8;
    for (int i = 0; i < frame; i += 8)
        x64_store_imm(RSP, i, 0);
    int k = 0;
    for (Node *p = n->lhs; p; p = p->next, k++) {
        int j = n->plot_slots[k];
        x64_load(RAX, RSP, frame + 8 * (n->nargs - 1 - k));
        x64_store(RSP, PS(a[j]), RAX);
        x64_store_imm(RSP, PS(tag[j]), plot_tag(p->ty));
        x64_store_imm(RSP, PS(rank[j]), array_rank(p->ty));
    }
    int view=n->kind==ND_GUI;
    if (view) {
        x64_load(RAX,RBP,-n->gui_owner->offset);
        x64_store(RSP,PS(view_id),RAX);
    }
    x64_store_imm(RSP, PS(op), view?(n->var?BI_PLOT_CANVAS:BI_PLOT_LINE):n->val);
    x64_store_imm(RSP, PS(jp), diagnostic_japanese);
    if (n->var)
        x64_lea(RAX, RBP, -n->var->offset);
    else if (view) x64_lea(RAX,RSP,PS(local));
    else
        x64_lea(RAX, R14, gui_offset + (gui_enabled ? sizeof(GuiRuntime) : 0));
    x64_store(RSP, PS(root), RAX);
    x64_lea_label(RAX, wide_engine_label);
    x64_store(RSP, PS(wide), RAX);
    if (gui_enabled) {
        x64_lea_label(RAX, gui_engine_label);
        x64_store(RSP, PS(gui), RAX);
        x64_lea(RAX, R14, gui_offset);
        x64_store(RSP, PS(window), RAX);
    }
    x64_lea_label(RAX, numeric_alloc);
    x64_store(RSP, PS(net.allocate), RAX);
    if (n->numeric_flags) {
        int loop = rt_label("plot.sample"), finish = rt_label("plot.finish");
        x64_store_imm(RSP, PS(sampling), n->numeric_flags);
        call_plot();
        x64_load(RAX, RSP, PS(error));
        x64_test(RAX, RAX);
        x64_jcc(CC_NZ, finish);
        x64_bind(loop);
        x64_load(RAX, RSP, PS(xs));
        x64_load(RCX, RSP, PS(current));
        x64_shl_imm(RCX, 3);
        x64_add(RAX, RCX);
        x64_load(RAX, RAX, 0);
        push();
        /* Type checking constrains the sampling callback to double(double).
         * Supply that synchronous signature to the shared invocation path. */
        Function sample = {.param_count = 1, .ret = TY_DOUBLE};
        Node invoke = {.kind = ND_INVOKE, .func = &sample, .nargs = 1,
                       .val = PS(a[0]), .tok = n->tok};
        gen_invoke(&invoke);
        x64_add_imm(RSP, 8);
        depth--;
        gen_pending_check();
        x64_load(RDX, RSP, PS(ys));
        x64_load(RCX, RSP, PS(current));
        x64_shl_imm(RCX, 3);
        x64_add(RDX, RCX);
        x64_store(RDX, 0, RAX);
        x64_load(RCX, RSP, PS(current));
        x64_add_imm(RCX, 1);
        x64_store(RSP, PS(current), RCX);
        x64_load(RAX, RSP, PS(count));
        x64_cmp(RCX, RAX);
        x64_jcc(CC_NZ, loop);
        call_plot();
        x64_bind(finish);
    } else if (n->val == BI_PLOT_SAVE) {
        x64_store_imm(RSP, PS(net.op), NET_PLOT_FILE);
        x64_store_imm(RSP, PS(net.abi), 2);
        x64_store_imm(RSP, PS(net.jp), diagnostic_japanese);
        x64_lea_label(RAX, plot_entry);
        x64_store(RSP, PS(net.dispatch), RAX);
        for (int i = 0; i < 4; i++)
            x64_store(RSP, PS(net.saved[i]), heap_regs[i]);
        x64_mov(RDI, RSP);
        x64_call(net_os);
        for (int i = 0; i < 2; i++)
            x64_load(heap_regs[i], RSP, PS(net.saved[i]));
        int ok = rt_label("plot.file");
        x64_load(RDI, RSP, PS(net.status));
        x64_test(RDI, RDI);
        x64_jcc(CC_Z, ok);
        gen_os_context(n->tok, "plot", "save");
        x64_load(RCX, RSP, PS(a[0]));
        x64_store(R14, FILE_PATH, RCX);
        x64_load(RAX, RSP, PS(net.message));
        x64_load(RSI, RSP, PS(net.os));
        x64_call(runtime_raise_label);
        x64_store_imm(RAX, ERROR_DOMAIN_SLOT, 0);
        x64_bind(ok);
    } else
        call_plot();
    int done = rt_label("plot.done");
    x64_load(RDI, RSP, PS(error));
    x64_load(RAX, RSP, PS(result));
    x64_test(RDI, RDI);
    x64_jcc(CC_Z, done);
    gen_os_context(n->tok, "plot", view?n->name:builtin_name(n->val));
    x64_load(RAX, RSP, PS(message));
    x64_mov_imm(RSI, EX_SOFTWARE);
    x64_call(runtime_raise_label);
    x64_bind(done);
    x64_add_imm(RSP, frame + 8 * k);
    depth -= frame / 8 + k;
    gen_pending_check();
}
static void gen_plot_runtime(void) {
    if (!emitting_ast->plot_used)
        return;
    plot_bridge = rt_label("plot.bridge");
    plot_entry = rt_label("plot.entry");
    rt_enter(plot_bridge, 0);
    if (target == TARGET_WINDOWS) {
        for (int i = 0; i < 32; i++) {
            x64_sub_imm(RSP, 4096);
            x64_store_imm(RSP, 0, 0);
        }
        x64_add_imm(RSP, 131072);
    }
    x64_and_imm(RSP, -16);
    x64_call(plot_entry);
    rt_leave();
    x64_provide(plot_entry);
    while (x64_output_enabled() && prog->text.len % 16) {
        unsigned char nop = 0x90;
        x64_blob(&nop, 1);
    }
    x64_blob(plot_blob, PLOT_ENTRY);
    x64_bind(plot_entry);
    x64_blob(plot_blob + PLOT_ENTRY, sizeof(plot_blob) - PLOT_ENTRY);
}
#undef PS

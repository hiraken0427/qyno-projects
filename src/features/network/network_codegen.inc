#include "net_runtime.h"
#include "../../../generated/net_blob.h"
static int net_label, net_entry, net_os;
#include "../sqlite/ops.h"
#define NSLOT(f) ((int)offsetof(NetRequest, f))

static void gen_network(Node *n)
{
    int frame = (sizeof(NetRequest) + 15) & ~15;
    Builtin b = n->val;
    Type output=n->net_async?task_result(n->ty):n->ty;
    int os = b >= BI_NET_TCP_CONNECT || b == BI_NET_HOSTNAME || b == BI_NET_ADDRESSES || b == BI_NET_RESOLVE ||
             (b >= BI_NET_GET && b <= BI_NET_UPLOAD);
    for (Node *p = n->lhs; p; p = p->next) {
        gen_expr(p);
        if(n->net_async && type_is_model(p->ty)){
            x64_call(type_model(p->ty)->copy_label);gen_copy_check(p->ty);
        }else if(n->net_async && type_is_array(p->ty)){
            x64_load(RDI,RAX,16);x64_xor(RSI,RSI);x64_call(array_runtime_label(p->ty,AR_COPY));gen_copy_check(p->ty);
        }
        push();
    }
    x64_sub_imm(RSP, frame);
    depth += frame / 8;
    for (int i = 0; i < frame; i += 8)
        x64_store_imm(RSP, i, 0);
    int k = 0;
    for (Node *p = n->lhs; p; p = p->next, k++) {
        int j;
        if(n->net_method==DB_EXEC||n->net_method==DB_QUERY){
            if(k>=2&&k<2+(int)n->schema_size/4)continue;
            j=n->net_slots[k<2?k:k-(int)n->schema_size/4];
        }else j=n->net_slots[k];
        x64_load(RAX, RSP, frame + (n->nargs - 1 - k) * 8);
        x64_store(RSP, NSLOT(arg[j]), RAX);
    }
    x64_store_imm(RSP, NSLOT(abi), 2);
    if(b>=BI_NET_TCP_CONNECT){
        x64_lea(RAX,R14,NET_OWNER_COUNT);
        x64_store(RSP,NSLOT(owners),RAX);
    }
    x64_store_imm(RSP, NSLOT(op), b - BI_NET_HOSTNAME);
    x64_store_imm(RSP, NSLOT(mask), n->net_mask);
    x64_store_imm(RSP, NSLOT(jp), diagnostic_japanese);
    if (type_is_array(output) || b>=BI_NET_TCP_CONNECT) {
        collection_shape(type_is_array(output)?output:array_type(TY_U8), NULL, RDI);
        x64_store(RSP, NSLOT(shape), RDI);
    }
    if(n->net_method==DB_EXEC||n->net_method==DB_QUERY){
        x64_store_imm(RSP,NSLOT(arg[10]),n->schema_size/4);
        if(n->schema_size){
            x64_lea(RAX,RSP,frame+(n->nargs-3)*8);
            x64_store(RSP,NSLOT(arg[9]),RAX);
        }
    }
    if(n->net_method==DB_GET||n->net_method==DB_TABLE){
        x64_store_imm(RSP,NSLOT(arg[11]),n->numeric_hint);
        x64_lea_label(RAX,wide_engine_label);
        x64_store(RSP,NSLOT(wide),RAX);
    }
    if(n->net_method==DB_QUERY||n->net_method==DB_TABLE){
        collection_shape(array_type(n->net_method==DB_TABLE?array_type(TY_STR):n->numeric_hint),NULL,RAX);
        x64_store(RSP,NSLOT(arg[12]),RAX);
        collection_shape(array_type(TY_STR),NULL,RAX);
        x64_store(RSP,NSLOT(arg[13]),RAX);
    }
    if (b >= BI_NET_GET && b <= BI_NET_UPLOAD) {
        const char agent[] = "QYNO/" QYC_VERSION;
        x64_lea_data(RAX, prog_add_data(prog, agent, sizeof(agent)));
        x64_store(RSP, NSLOT(agent), RAX);
    }
    if (n->json_schema) {
        x64_lea_data(RAX, prog_add_data(prog, n->json_schema, n->schema_size));
        x64_store(RSP, NSLOT(schema), RAX);
        x64_lea_label(RAX, wide_engine_label);
        x64_store(RSP, NSLOT(wide), RAX);
    }
    x64_store_imm(RSP, NSLOT(method), n->net_method);
    if (b == BI_NET_JSON_READ) {
        gen_os_context(n->tok, "io.json", "read");
        x64_load(RAX, RSP, NSLOT(arg[0]));
        x64_push(RAX);
        if (n->net_mask & 4)
            x64_load(RAX, RSP, NSLOT(arg[2]) + 8);
        else
            x64_mov_imm(RAX, 16777216);
        int valid = rt_label("json.limit.valid"), invalid = rt_label("json.limit.invalid");
        rt_cmp(RAX, 0);
        x64_jcc(CC_LE, invalid);
        rt_cmp(RAX, 67108864);
        x64_jcc(CC_LE, valid);
        int skip = rt_label("json.limit.skip");
        x64_bind(invalid);
        x64_add_imm(RSP, 8);
        x64_jmp(skip);
        x64_bind(valid);
        x64_push(RAX);
        x64_call(file_labels[BI_FILE_READ_TEXT - BI_FILE_OPEN]);
        x64_add_imm(RSP, 16);
        gen_pending_check();
        x64_store(RSP, NSLOT(arg[0]), RAX);
        x64_bind(skip);
    }
    const char *operation=n->net_method==DB_OPEN?"open":n->net_method==DB_MEMORY?"memory":n->net_method && n->name?n->name:builtin_name(b);
    char qualified[64];
    const char *ns = builtin_namespace(b);
    if (b >= BI_NET_BIN_ENCODE && b <= BI_NET_GZ_READ) {
        snprintf(qualified, sizeof(qualified), "%s.%s", b >= BI_NET_GZ_COMPRESS ? "gzip" : "binary", operation);
        ns = "io";
        operation = qualified;
    }
    if(n->net_async){
        gen_os_context(n->tok, ns, operation);
        x64_mov(RAX,RSP);x64_lea_label(RDI,net_os);x64_call(async_net_label);
        x64_add_imm(RSP,frame+8*k);depth-=frame/8+k;gen_pending_check();return;
    }
    x64_lea_label(RAX, numeric_alloc);
    x64_store(RSP, NSLOT(allocate), RAX);
    for (int i = 0; i < 4; i++)
        x64_store(RSP, NSLOT(saved[i]), heap_regs[i]);
    x64_mov(RDI, RSP);
    x64_call(os ? net_os : net_label);
    for (int i = 0; i < 2; i++)
        x64_load(heap_regs[i], RSP, NSLOT(saved[i]));
    x64_load(RDI, RSP, NSLOT(status));
    x64_load(RAX, RSP, NSLOT(result));
    int done = new_label("net.done");
    x64_test(RDI, RDI);
    x64_jcc(CC_Z, done);
    gen_os_context(n->tok, ns, operation);
    x64_load(RAX, RSP, NSLOT(message));
    x64_load(RSI, RSP, NSLOT(os));
    x64_load(RCX, RSP, NSLOT(host));
    x64_store(R14, FILE_PATH, RCX);
    x64_call(runtime_raise_label);
    x64_load(RCX, RSP, NSLOT(domain));
    x64_store(RAX, ERROR_DOMAIN_SLOT, RCX);
    x64_bind(done);
    if (b == BI_NET_JSON_WRITE) {
        gen_pending_check();
        gen_os_context(n->tok, "io.json", "write");
        x64_load(RCX, RSP, NSLOT(arg[0]));
        x64_push(RCX);
        x64_push(RAX);
        x64_call(file_labels[BI_FILE_WRITE_TEXT - BI_FILE_OPEN]);
        x64_add_imm(RSP, 16);
    }
    x64_add_imm(RSP, frame + 8 * k);
    depth -= frame / 8 + k;
    gen_pending_check();
}
static void gen_network_runtime(void)
{
    net_label = rt_label("net.call");
    net_os = rt_label("net.os");
    net_entry = rt_label("net.entry");
    x64_provide(net_os);
    x64_bind(net_os);
    if (target == TARGET_WINDOWS) {
        x64_load_import(RAX, IMP_LOAD_LIBRARY_EX_W);
        x64_store(RDI, NSLOT(load), RAX);
        x64_load_import(RAX, IMP_GET_PROC_ADDRESS);
        x64_store(RDI, NSLOT(symbol), RAX);
        x64_load_import(RAX, IMP_FREE_LIBRARY);
        x64_store(RDI, NSLOT(unload), RAX);
    } else {
        prog->uses_net = x64_provider_needed(net_os);
        x64_store_imm(RDI, NSLOT(linux_call), NET_HOST_CALL);
    }
    x64_jmp(net_label);
    rt_enter(net_label, 0);
    if (target == TARGET_WINDOWS) {
        for (int i = 0; i < 64; i++) {
            x64_sub_imm(RSP, 4096);
            x64_store_imm(RSP, 0, 0);
        }
        x64_add_imm(RSP, 262144);
    }
    x64_and_imm(RSP, -16);
    x64_call(net_entry);
    rt_leave();
    x64_provide(net_entry);
    while (x64_output_enabled() && prog->text.len % 16) {
        unsigned char nop = 0x90;
        x64_blob(&nop, 1);
    }
    x64_blob(net_blob, NET_ENTRY);
    x64_bind(net_entry);
    x64_blob(net_blob + NET_ENTRY, sizeof(net_blob) - NET_ENTRY);
}
#undef NSLOT

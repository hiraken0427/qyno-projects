enum { JOURNAL_ENTRIES = 256, JOURNAL_HEADER = 16, JOURNAL_ENTRY = 16 };

static int transaction_records(const IoScope *scope, const Var *root)
{
    return scope->transaction && root->depth <= scope->node->try_depth;
}

/* Zero records the live element slots. A negative count records the spare
 * append slot, if the operation can write into the existing allocation. */
static void gen_transaction_record(Var *root, Reg place, int slots)
{
    IoScope *scope;
    if (!root) return;
    for (scope=io_scope; scope && !transaction_records(scope,root); scope=scope->outer) { }
    if (!scope) return;

    x64_push(RAX); x64_push(RDX);
    if (slots > 0) {
        x64_mov(RDI,place);
        x64_mov_imm(RSI,slots);
    } else if (!slots) {
        x64_load(RSI,place,0);
        x64_load(RDI,place,24);
    } else {
        int full=rt_label("journal.append.full");
        x64_xor(RSI,RSI);
        x64_load(RCX,place,0);x64_load(RDX,place,8);
        x64_cmp(RCX,RDX);x64_jcc(CC_AE,full);
        x64_load(RDX,place,24);x64_lea_index(RDI,RDX,RCX,3);
        x64_mov_imm(RSI,1);
        x64_bind(full);
    }
    x64_push(RDI); x64_push(RSI);
    for (;scope;scope=scope->outer) if (transaction_records(scope,root)) {
        x64_load(RSI,RSP,0); x64_load(RDI,RSP,8);
        x64_lea(RAX,RBP,-scope->node->try_journal->offset);
        x64_call(transaction_record_label);
    }
    x64_add_imm(RSP,16);
    x64_pop(RDX); x64_pop(RAX);
}

static void gen_transaction_finish(Node *node, int publish)
{
    int discard=rt_label("transaction.discard");
    if (publish) {
        x64_load(RAX,RBP,-node->try_flag->offset);
        x64_test(RAX,RAX); x64_jcc(CC_NZ,discard);
    }
    x64_load(RAX,RBP,-node->try_journal->offset);
    x64_call(transaction_restore_label);
    x64_bind(discard);
    x64_store_imm(RBP,-node->try_journal->offset,0);
}

static void gen_transaction_runtime(void)
{
    int loop=rt_label("journal.record.next"), grow=rt_label("journal.record.grow");
    int put=rt_label("journal.record.put"), done=rt_label("journal.record.done");
    /* RAX points to the journal head in the source frame. Entries store the
     * original slot address as well as its value, keeping both GC roots. */
    rt_enter(transaction_record_label,4);
    rt_save(1,RAX); rt_save(2,RDI); rt_save(3,RSI);
    x64_bind(loop);
    rt_load(RSI,3); x64_test(RSI,RSI); x64_jcc(CC_Z,done);
    rt_load(RAX,1); x64_load(RAX,RAX,0);
    rt_save(4,RAX); x64_test(RAX,RAX); x64_jcc(CC_Z,grow);
    x64_load(RCX,RAX,8); rt_cmp(RCX,JOURNAL_ENTRIES); x64_jcc(CC_B,put);
    x64_bind(grow);
    x64_mov_imm(RDI,JOURNAL_HEADER+JOURNAL_ENTRIES*JOURNAL_ENTRY);
    x64_call(alloc_label);
    rt_load(RDX,4); x64_store(RAX,0,RDX);
    rt_load(RDX,1); x64_store(RDX,0,RAX);
    x64_xor(RCX,RCX);
    x64_bind(put);
    x64_mov(RDX,RCX); x64_add_imm(RCX,1); x64_store(RAX,8,RCX);
    x64_shl_imm(RDX,4); x64_add(RAX,RDX);
    rt_load(RDI,2); x64_store(RAX,JOURNAL_HEADER,RDI);
    x64_load(RDX,RDI,0); x64_store(RAX,JOURNAL_HEADER+8,RDX);
    x64_add_imm(RDI,8); rt_save(2,RDI);
    rt_load(RSI,3); x64_sub_imm(RSI,1); rt_save(3,RSI); x64_jmp(loop);
    x64_bind(done); rt_leave();

    int block=rt_label("journal.restore.block"), entry=rt_label("journal.restore.entry");
    int previous=rt_label("journal.restore.previous"); done=rt_label("journal.restore.done");
    x64_bind(transaction_restore_label);
    x64_bind(block);
    x64_test(RAX,RAX); x64_jcc(CC_Z,done);
    x64_load(RCX,RAX,8);
    x64_bind(entry);
    x64_test(RCX,RCX); x64_jcc(CC_Z,previous);
    x64_sub_imm(RCX,1);
    x64_mov(RDX,RCX); x64_shl_imm(RDX,4); x64_add(RDX,RAX);
    x64_load(RDI,RDX,JOURNAL_HEADER); x64_load(RDX,RDX,JOURNAL_HEADER+8);
    x64_store(RDI,0,RDX); x64_jmp(entry);
    x64_bind(previous); x64_load(RAX,RAX,0); x64_jmp(block);
    x64_bind(done); x64_ret();
}

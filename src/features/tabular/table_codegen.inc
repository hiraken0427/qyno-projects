/* Run the freestanding table engine with the same ABI on both OS targets. */
static int table_engine_label, table_error_label;

static void gen_table_engine_runtime(void)
{
    int frame = ((int)sizeof(WideRequest) + 15) & ~15;
    rt_enter(table_engine_label, frame / 8);
    for (int i = 0; i < frame; i += 8) x64_store_imm(RBP, -frame + i, 0);
    x64_store_imm(RBP, -frame + (int)offsetof(WideRequest, op), W_TABLE);
    x64_store(RBP, -frame + (int)offsetof(WideRequest, input), RDI);
    /* The shared C engine uses the same stack probe as other wide calls. */
    for (int i = 0; i < 16; i++) {
        x64_sub_imm(RSP, 4096);
        x64_store_imm(RSP, 0, 0);
    }
    x64_add_imm(RSP, 65536);
    x64_and_imm(RSP, -16);
    x64_lea(RDI, RBP, -frame);
    x64_call(wide_engine_label);
    rt_leave();
}

static void gen_table_error_runtime(void)
{
    const char *messages[] = {
        NULL, QMSG_0948, QMSG_0949, QMSG_0950, QMSG_0951, QMSG_0952,
        QMSG_0953, QMSG_0954, QMSG_0955, QMSG_0956
    };
    const char *positions[] = {QMSG_0957, QMSG_0958, QMSG_0959, QMSG_0960};
    int message = rt_label("table.error.message");
    rt_enter(table_error_label, 2);
    rt_save(1, RDI);
    rt_set(2, ERROR_IO_INVALID_DATA);
    x64_load(RCX, RDI, (int)offsetof(TableRequest, status));
    for (int status = TABLE_BAD_UTF8; status <= TABLE_BAD_LIMIT; status++) {
        int next = rt_label("table.error.next");
        rt_cmp(RCX, status);
        x64_jcc(CC_NZ, next);
        const char *detail = messages[status];
        x64_lea_data(RAX, prog_add_str(prog, detail, strlen(detail)));
        if ((status >= TABLE_BYTE_LIMIT && status <= TABLE_CELL_LIMIT) || status == TABLE_BAD_LIMIT)
            rt_set(2, ERROR_IO_OUT_OF_RANGE);
        x64_jmp(message);
        x64_bind(next);
    }
    x64_lea_data(RAX, prog_add_str(prog, QMSG_0948, strlen(QMSG_0948)));
    x64_bind(message);
    x64_store(RDI, (int)offsetof(TableRequest, detail), RAX);
    for (int i = 0; i < 4; i++) {
        x64_lea_data(RAX, prog_add_str(prog, positions[i], strlen(positions[i])));
        x64_store(RDI, (int)offsetof(TableRequest, position_names) + i * 8, RAX);
    }
    x64_mov_imm(RDI, TABLE_MESSAGE_BYTES);
    x64_call(alloc_label);
    rt_load(RDI, 1);
    x64_store(RDI, (int)offsetof(TableRequest, storage), RAX);
    x64_store_imm(RDI, (int)offsetof(TableRequest, operation), TABLE_MESSAGE);
    x64_call(table_engine_label);

    rt_load(RCX, 1);
    x64_load(RAX, RCX, (int)offsetof(TableRequest, storage));
    rt_load(RDI, 2);
    x64_store_imm(R14, FILE_OS_ERROR, 0);
    x64_call(io_raise_label);
    x64_load(RAX, RAX, 24);
    rt_load(RCX, 1);
    for (int i = 0; i < 4; i++) {
        x64_load(RDX, RCX, (int)offsetof(TableRequest, data_line) + i * 8);
        x64_store(RAX, (8 + i) * 8, RDX);
    }
    rt_leave();
}

static void gen_table_entry(Builtin builtin)
{
    int frame = ((int)sizeof(TableRequest) + 15) & ~15;
    int request = -frame - 32;
    int input = builtin == BI_CSV_READ || builtin == BI_TSV_READ ||
                builtin == BI_CSV_PARSE || builtin == BI_TSV_PARSE;
    int read = builtin == BI_CSV_READ || builtin == BI_TSV_READ;
    int write = builtin == BI_CSV_WRITE || builtin == BI_TSV_WRITE;
    int fail = rt_label("table.failed");
#define TABLE_OFFSET(field) (request + (int)offsetof(TableRequest, field))
    rt_enter(file_labels[builtin - BI_FILE_OPEN], -request / 8);
    for (int i = request; i < -32; i += 8) x64_store_imm(RBP, i, 0);
    x64_store_imm(RBP, TABLE_OFFSET(operation), input ? TABLE_PARSE : TABLE_FORMAT);
    x64_store_imm(RBP, TABLE_OFFSET(delimiter), builtin >= BI_TSV_READ ? '\t' : ',');
    if (read || write) {
        x64_load(RAX, RBP, write ? 40 : 32);
        rt_save(1, RAX);
        x64_store(R14, FILE_PATH, RAX);
    }
    if (input) {
        x64_load(RDI, RBP, 16);
        x64_store(RBP, TABLE_OFFSET(max_bytes), RDI);
        if (read) {
            int bad = rt_label("table.bad.limit"), valid = rt_label("table.valid.limit");
            x64_test(RDI, RDI);
            x64_jcc(CC_S, bad);
            rt_cmp(RDI, TABLE_MAX_BYTES);
            x64_jcc(CC_BE, valid);
            x64_bind(bad);
            x64_store_imm(RBP, TABLE_OFFSET(status), TABLE_BAD_LIMIT);
            x64_jmp(fail);
            x64_bind(valid);
            rt_load(RAX, 1);
            x64_call(file_bulk_read_label);
            io_rt_check();
            x64_load(RCX, RAX, 16);
        } else {
            x64_load(RAX, RBP, 32);
            x64_lea(RCX, RAX, 8);
        }
        x64_store(RBP, TABLE_OFFSET(input), RCX);
        x64_load(RCX, RAX, 0);
        x64_store(RBP, TABLE_OFFSET(length), RCX);
        x64_load(RAX, RBP, 24);
        x64_store(RBP, TABLE_OFFSET(header), RAX);
        collection_shape(array_type(TY_STR), NULL, RAX);
        x64_store(RBP, TABLE_OFFSET(row_shape), RAX);
        collection_shape(array_type(array_type(TY_STR)), NULL, RAX);
        x64_store(RBP, TABLE_OFFSET(rows_shape), RAX);
    } else {
        x64_load(RAX, RBP, 32);
        x64_store(RBP, TABLE_OFFSET(table), RAX);
        x64_load(RAX, RBP, 24);
        x64_store(RBP, TABLE_OFFSET(newline), RAX);
        x64_load(RAX, RBP, 16);
        x64_store(RBP, TABLE_OFFSET(bom), RAX);
    }
    for (int phase = 0; phase < 2; phase++) {
        x64_lea(RDI, RBP, request);
        x64_call(table_engine_label);
        x64_load(RAX, RBP, TABLE_OFFSET(status));
        x64_test(RAX, RAX);
        x64_jcc(CC_NZ, fail);
        if (!phase) {
            x64_load(RDI, RBP, TABLE_OFFSET(size));
            x64_call(alloc_label);
            x64_store(RBP, TABLE_OFFSET(storage), RAX);
        }
    }
    if (write) {
        bulk_open(1, "w");
        rt_save(2, RAX);
        x64_load(RSI, RBP, TABLE_OFFSET(storage));
        x64_load(RDX, RSI, 0);
        rt_save(3, RDX);
        x64_add_imm(RSI, 8);
        x64_call(file_write_all_label);
        rt_load(RAX, 2);
        x64_call(file_bulk_close_label);
        io_rt_check();
        rt_load(RAX, 3);
    } else x64_load(RAX, RBP, TABLE_OFFSET(storage));
    rt_leave();

    x64_bind(fail);
    x64_lea(RDI, RBP, request);
    x64_call(table_error_label);
    rt_leave();
#undef TABLE_OFFSET
}

static void gen_table_runtime(void)
{
    table_engine_label = rt_label("table.engine");
    table_error_label = rt_label("table.error");
    gen_table_engine_runtime();
    gen_table_error_runtime();
    for (int builtin = BI_CSV_READ; builtin <= BI_TSV_WRITE; builtin++)
        gen_table_entry((Builtin)builtin);
}

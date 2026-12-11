/* Run the freestanding table engine with the same ABI on both OS targets. */
static int table_engine_label, table_error_label;

static void gen_table_error_runtime(void)
{
    const char *messages[] = {
        NULL, QMSG_0948, QMSG_0949, QMSG_0950, QMSG_0951, QMSG_0952,
        QMSG_0953, QMSG_0954, QMSG_0955, QMSG_0956, QMSG_0966, QMSG_0967,
        QMSG_0968, QMSG_0969, QMSG_0970, QMSG_0971, QMSG_0965, QMSG_0992, QMSG_0994,
        QMSG_0997, QMSG_0998
    };
    const char *positions[] = {QMSG_0957, QMSG_0958, QMSG_0959, QMSG_0960};
    const char *values[] = {QMSG_0972, QMSG_0973, QMSG_0974};
    int message = rt_label("table.error.message");
    rt_enter(table_error_label, 2);
    rt_save(1, RDI);
    rt_set(2, ERROR_IO_INVALID_DATA);
    x64_load(RCX, RDI, (int)offsetof(TableRequest, status));
    for (int status = TABLE_BAD_UTF8; status <= TABLE_JOIN_COLUMN_CONFLICT; status++) {
        int next = rt_label("table.error.next");
        rt_cmp(RCX, status);
        x64_jcc(CC_NZ, next);
        const char *detail = messages[status];
        x64_lea_data(RAX, prog_add_str(prog, detail, strlen(detail)));
        if ((status >= TABLE_BYTE_LIMIT && status <= TABLE_CELL_LIMIT) ||
            status == TABLE_BAD_LIMIT || status == TABLE_COLUMN_RANGE || status == TABLE_VALUE_RANGE)
            rt_set(2, ERROR_IO_OUT_OF_RANGE);
        else if (status == TABLE_COLUMN_NOT_FOUND) rt_set(2, ERROR_IO_NOT_FOUND);
        x64_jmp(message);
        x64_bind(next);
    }
    x64_lea_data(RAX, prog_add_str(prog, QMSG_0948, strlen(QMSG_0948)));
    x64_bind(message);
    x64_store(RDI, (int)offsetof(TableRequest, detail), RAX);
    const char *side_text[] = {QMSG_0999, QMSG_1000};
    x64_load(RCX, RDI, (int)offsetof(TableRequest, error_side));
    for (int side = TABLE_SIDE_LEFT; side <= TABLE_SIDE_RIGHT; side++) {
        int next = rt_label("table.error.side.next");
        const char *text = side_text[side - TABLE_SIDE_LEFT];
        rt_cmp(RCX, side);
        x64_jcc(CC_NZ, next);
        x64_lea_data(RAX, prog_add_str(prog, text, strlen(text)));
        x64_store(RDI, (int)offsetof(TableRequest, error_prefix), RAX);
        x64_bind(next);
    }
    for (int i = 0; i < 4; i++) {
        x64_lea_data(RAX, prog_add_str(prog, positions[i], strlen(positions[i])));
        x64_store(RDI, (int)offsetof(TableRequest, position_names) + i * 8, RAX);
    }
    for (int i = 0; i < 3; i++) {
        x64_lea_data(RAX, prog_add_str(prog, values[i], strlen(values[i])));
        x64_store(RDI, (int)offsetof(TableRequest, value_names) + i * 8, RAX);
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

static void gen_table_step(int request, int fail)
{
    x64_lea(RDI, RBP, request);
    x64_call(table_engine_label);
    x64_load(RAX, RBP, request + (int)offsetof(TableRequest, status));
    x64_test(RAX, RAX);
    x64_jcc(CC_NZ, fail);
}

static void gen_table_fill(int request, int fail)
{
    gen_table_step(request, fail);
    x64_load(RDI, RBP, request + (int)offsetof(TableRequest, size));
    x64_call(alloc_label);
    x64_store(RBP, request + (int)offsetof(TableRequest, storage), RAX);
    gen_table_step(request, fail);
}

static void gen_table_entry(Builtin builtin)
{
    int frame = ((int)sizeof(TableRequest) + 15) & ~15;
    int request = -frame - 32;
    int operation = builtin_table_operation(builtin);
    int read = operation == TABLE_BUILTIN_READ, write = operation == TABLE_BUILTIN_WRITE;
    int input = read || operation == TABLE_BUILTIN_PARSE;
    int custom = builtin >= BI_DSV_READ, value_offset = custom ? 40 : 32;
    int fail = rt_label("table.failed");
#define TABLE_OFFSET(field) (request + (int)offsetof(TableRequest, field))
    rt_enter(file_labels[builtin - BI_FILE_OPEN], -request / 8);
    for (int i = request; i < -32; i += 8) x64_store_imm(RBP, i, 0);
    if (read || write) {
        x64_load(RAX, RBP, value_offset + (write ? 8 : 0));
        rt_save(1, RAX);
        x64_store(R14, FILE_PATH, RAX);
    }
    if (custom) {
        x64_load(RAX, RBP, 32);
        x64_store(RBP, TABLE_OFFSET(delimiter_text), RAX);
        x64_store_imm(RBP, TABLE_OFFSET(operation), TABLE_VALIDATE_DELIMITER);
        gen_table_step(request, fail);
    } else x64_store_imm(RBP, TABLE_OFFSET(delimiter), builtin >= BI_TSV_READ ? '\t' : ',');
    x64_store_imm(RBP, TABLE_OFFSET(operation), input ? TABLE_PARSE : TABLE_FORMAT);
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
            x64_load(RAX, RBP, value_offset);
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
        x64_load(RAX, RBP, value_offset);
        x64_store(RBP, TABLE_OFFSET(table), RAX);
        x64_load(RAX, RBP, 24);
        x64_store(RBP, TABLE_OFFSET(newline), RAX);
        x64_load(RAX, RBP, 16);
        x64_store(RBP, TABLE_OFFSET(bom), RAX);
    }
    gen_table_fill(request, fail);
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

static void gen_table_column_runtime(void)
{
    int frame = ((int)sizeof(TableRequest) + 15) & ~15;
    int request = -frame, fail = rt_label("table.column.failed");
    const int offsets[] = {
        offsetof(TableRequest, table), offsetof(TableRequest, column_key),
        offsetof(TableRequest, missing), offsetof(TableRequest, selector_kind),
        offsetof(TableRequest, column_type), offsetof(TableRequest, target),
        offsetof(TableRequest, type_name)
    };
    rt_enter(file_labels[BI_TABLE_COLUMN - BI_FILE_OPEN], frame / 8);
    for (int i = request; i < 0; i += 8) x64_store_imm(RBP, i, 0);
    x64_store_imm(RBP, request + (int)offsetof(TableRequest, operation), TABLE_COLUMN);
    for (int i = 0; i < 7; i++) {
        x64_load(RAX, RBP, 64 - i * 8);
        x64_store(RBP, request + offsets[i], RAX);
    }
    gen_table_fill(request, fail);
    x64_load(RAX, RBP, request + (int)offsetof(TableRequest, storage));
    rt_leave();
    x64_bind(fail);
    x64_lea(RDI, RBP, request);
    x64_call(table_error_label);
    rt_leave();
}

static void gen_table_transform_runtime(Builtin builtin, int operation, const int *offsets, int nargs)
{
    int frame = ((int)sizeof(TableRequest) + 15) & ~15;
    int request = -frame, fail = rt_label("table.transform.failed");
    rt_enter(file_labels[builtin - BI_FILE_OPEN], frame / 8);
    for (int i = request; i < 0; i += 8) x64_store_imm(RBP, i, 0);
    x64_store_imm(RBP, request + (int)offsetof(TableRequest, operation), operation);
    for (int i = 0; i < nargs; i++) {
        x64_load(RAX, RBP, 16 + (nargs - 1 - i) * 8);
        x64_store(RBP, request + offsets[i], RAX);
    }
    collection_shape(array_type(TY_STR), NULL, RAX);
    x64_store(RBP, request + (int)offsetof(TableRequest, row_shape), RAX);
    collection_shape(array_type(array_type(TY_STR)), NULL, RAX);
    x64_store(RBP, request + (int)offsetof(TableRequest, rows_shape), RAX);
    if (operation == TABLE_GROUP_BY) {
        collection_shape(array_type(standard_type(emitting_ast, "io", "TableGroup")), NULL, RAX);
        x64_store(RBP, request + (int)offsetof(TableRequest, groups_shape), RAX);
    }

    gen_table_step(request, fail);
    x64_load(RDI, RBP, request + (int)offsetof(TableRequest, size));
    x64_call(alloc_label);
    x64_store(RBP, request + (int)offsetof(TableRequest, scratch), RAX);
    gen_table_fill(request, fail);
    x64_load(RAX, RBP, request + (int)offsetof(TableRequest, storage));
    rt_leave();
    x64_bind(fail);
    x64_lea(RDI, RBP, request);
    x64_call(table_error_label);
    rt_leave();
}

static void gen_table_runtime(void)
{
    table_engine_label = rt_label("table.engine");
    table_error_label = rt_label("table.error");
    gen_wide_request_runtime(table_engine_label, W_TABLE);
    gen_table_error_runtime();
    for (int builtin = BI_CSV_READ; builtin <= BI_DSV_WRITE; builtin++)
        gen_table_entry((Builtin)builtin);
    gen_table_column_runtime();
    const int group_args[] = {offsetof(TableRequest, table), offsetof(TableRequest, column_key),
                              offsetof(TableRequest, selector_kind)};
    const int select_args[] = {offsetof(TableRequest, table), offsetof(TableRequest, columns),
                               offsetof(TableRequest, selector_kind)};
    const int sort_args[] = {offsetof(TableRequest, table), offsetof(TableRequest, column_key),
                             offsetof(TableRequest, descending), offsetof(TableRequest, selector_kind),
                             offsetof(TableRequest, target), offsetof(TableRequest, type_name)};
    const int join_args[] = {offsetof(TableRequest, table), offsetof(TableRequest, other_table),
                             offsetof(TableRequest, column_key)};
    gen_table_transform_runtime(BI_TABLE_GROUP_BY, TABLE_GROUP_BY, group_args, 3);
    gen_table_transform_runtime(BI_TABLE_SELECT, TABLE_SELECT, select_args, 3);
    gen_table_transform_runtime(BI_TABLE_SORT_BY, TABLE_SORT_BY, sort_args, 6);
    gen_table_transform_runtime(BI_TABLE_JOIN, TABLE_JOIN, join_args, 3);
}

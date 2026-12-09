typedef struct {
    TableString *key;
    TableArray *output_rows;
    uint64_t hash, count;
} TableGroupPlan;

static uint64_t table_text_hash(const TableString *key)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (uint64_t i = 0; i < key->length; i++)
        hash = (hash ^ key->bytes[i]) * UINT64_C(1099511628211);
    return hash;
}

static int validate_table_shape(TableRequest *q, const TableArray *header, const TableArray *rows,
                                uint64_t width)
{
    uint64_t cells = header->length;
    if (rows->length > TABLE_MAX_RECORDS - (header->length != 0)) {
        q->record = TABLE_MAX_RECORDS + 1;
        q->status = TABLE_ROW_LIMIT;
        return 0;
    }
    if (cells > TABLE_MAX_CELLS) {
        q->record = 1;
        q->field = TABLE_MAX_CELLS + 1;
        q->status = TABLE_CELL_LIMIT;
        return 0;
    }
    for (uint64_t i = 0; i < rows->length; i++) {
        const TableArray *row = rows->items[i];
        q->record = i + 1 + (header->length != 0);
        if (row->length != width) {
            q->field = (row->length < width ? row->length : width) + 1;
            q->status = TABLE_COLUMN_COUNT;
            return 0;
        }
        if (width > TABLE_MAX_CELLS - cells) {
            q->field = TABLE_MAX_CELLS - cells + 1;
            q->status = TABLE_CELL_LIMIT;
            return 0;
        }
        cells += width;
    }
    return 1;
}

static void plan_groups(TableRequest *q, const TableArray *rows, TableGroupPlan *plans,
                        uint32_t *membership, uint64_t slot_count)
{
    uint32_t *slots = membership + rows->length;
    uint64_t mask = slot_count - 1;
    for (uint64_t i = 0; i < slot_count; i++) slots[i] = 0;
    for (uint64_t i = 0; i < rows->length; i++) {
        const TableArray *row = rows->items[i];
        TableString *key = row->items[q->selected_column];
        uint64_t hash = table_text_hash(key), slot = hash & mask;
        while (slots[slot]) {
            const TableGroupPlan *plan = &plans[slots[slot] - 1];
            if (plan->hash == hash && table_text_equals(plan->key, key->bytes, key->length)) break;
            slot = (slot + 1) & mask;
        }
        if (!slots[slot]) {
            plans[q->group_count++] = (TableGroupPlan){key, 0, hash, 0};
            slots[slot] = (uint32_t)q->group_count;
        }
        membership[i] = slots[slot] - 1;
        plans[membership[i]].count++;
    }
}

static TableArray *copy_table_row(TableReader *storage, const TableArray *source, const void *shape)
{
    TableArray *copy = new_array(storage, source->length, shape);
    if (copy) for (uint64_t i = 0; i < source->length; i++) copy->items[i] = source->items[i];
    return copy;
}

static void write_groups(TableRequest *q, const TableArray *header, const TableArray *rows,
                         TableGroupPlan *plans, const uint32_t *membership)
{
    TableReader storage = {q, 0, 0, 0, 0};
    TableArray *groups = new_array(&storage, q->group_count, q->groups_shape);
    for (uint64_t i = 0; i < q->group_count; i++) {
        TableGroupPlan *plan = &plans[i];
        TableArray *group = new_array(&storage, 2, 0);
        TableArray *table = new_array(&storage, 2, 0);
        TableArray *copy_header = copy_table_row(&storage, header, q->row_shape);
        TableArray *copy_rows = new_array(&storage, plan->count, q->rows_shape);
        if (groups) {
            groups->items[i] = group;
            group->items[0] = plan->key;
            group->items[1] = table;
            table->items[0] = copy_header;
            table->items[1] = copy_rows;
            plan->output_rows = copy_rows;
            plan->count = 0;
        }
    }
    for (uint64_t i = 0; i < rows->length; i++) {
        TableArray *row = copy_table_row(&storage, rows->items[i], q->row_shape);
        if (groups) {
            TableGroupPlan *plan = &plans[membership[i]];
            plan->output_rows->items[plan->count++] = row;
        }
    }
    q->size = storage.used;
}

static void group_table(TableRequest *q)
{
    /* Measure the work area, plan and measure the output, then fill it. */
    const TableArray *header = q->table->items[0], *rows = q->table->items[1];
    TableGroupPlan *plans = q->scratch;
    if (!q->storage) {
        if (!plans) {
            uint64_t width = table_width(header, rows);
            q->selected_column = find_column(q, header, width);
            if (q->status) return;
            if (header->length) q->column_name = header->items[q->selected_column];
            if (!validate_table_shape(q, header, rows, width)) return;
        }
        uint64_t slot_count = 1;
        while (slot_count < 2 * rows->length) slot_count *= 2;
        if (!plans) {
            q->size = rows->length * sizeof(*plans) + (rows->length + slot_count) * sizeof(uint32_t);
            return;
        }
        plan_groups(q, rows, plans, (uint32_t *)(plans + rows->length), slot_count);
    }
    write_groups(q, header, rows, plans, (const uint32_t *)(plans + rows->length));
}

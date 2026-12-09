typedef struct {
    uint32_t first, duplicate;
} ColumnSlot;

static ColumnSlot *find_column_slot(const TableArray *header, ColumnSlot *slots,
                                    uint64_t mask, const TableString *key)
{
    uint64_t index = table_text_hash(key) & mask;
    while (slots[index].first) {
        const TableString *name = header->items[slots[index].first - 1];
        if (table_text_equals(name, key->bytes, key->length)) break;
        index = (index + 1) & mask;
    }
    return &slots[index];
}

static int plan_projection(TableRequest *q, const TableArray *header, uint32_t *indexes,
                           uint64_t slots_count)
{
    const TableArray *columns = q->columns;
    ColumnSlot *slots = (ColumnSlot *)(indexes + columns->length);
    if (slots_count) {
        for (uint64_t i = 0; i < slots_count; i++) slots[i] = (ColumnSlot){0, 0};
        for (uint64_t i = 0; i < header->length; i++) {
            ColumnSlot *slot = find_column_slot(header, slots, slots_count - 1, header->items[i]);
            if (!slot->first) slot->first = (uint32_t)(i + 1);
            else if (!slot->duplicate) slot->duplicate = (uint32_t)(i + 1);
        }
    }
    for (uint64_t i = 0; i < columns->length; i++) {
        uint64_t index;
        if (slots_count) {
            const TableString *key = columns->items[i];
            const ColumnSlot *slot = find_column_slot(header, slots, slots_count - 1, key);
            if (!slot->first || slot->duplicate) {
                q->column_name = key;
                q->status = slot->first ? TABLE_COLUMN_AMBIGUOUS : TABLE_COLUMN_NOT_FOUND;
                q->record = slot->first ? 1 : 0;
                q->field = slot->duplicate;
                return 0;
            }
            index = slot->first - 1;
        } else {
            q->column_key = (uintptr_t)columns->items[i];
            index = find_column(q, header, q->width);
            if (q->status) return 0;
        }
        indexes[i] = (uint32_t)index;
    }
    return 1;
}

static TableArray *project_row(TableReader *storage, const TableArray *source, uint64_t length,
                               const uint32_t *indexes)
{
    TableArray *row = new_array(storage, length, storage->request->row_shape);
    if (row) for (uint64_t i = 0; i < length; i++) row->items[i] = source->items[indexes[i]];
    return row;
}

static void project_table(TableRequest *q)
{
    const TableArray *header = q->table->items[0], *rows = q->table->items[1];
    uint64_t length = q->columns->length, slots_count = 0;
    uint32_t *indexes = q->scratch;
    if (!q->storage) {
        if (q->selector_kind == TABLE_NAME) {
            slots_count = 1;
            while (slots_count < 2 * header->length) slots_count *= 2;
        }
        if (!indexes) {
            if (!length) { q->status = TABLE_EMPTY_SELECTION; return; }
            q->width = table_width(header, rows);
            if (!validate_table_shape(q, header, rows, q->width)) return;
            uint64_t records = rows->length + (header->length != 0);
            if (length > TABLE_MAX_CELLS || (records && length > TABLE_MAX_CELLS / records)) {
                q->status = TABLE_CELL_LIMIT;
                return;
            }
            q->size = length * sizeof(*indexes) + slots_count * sizeof(ColumnSlot);
            return;
        }
        if (!plan_projection(q, header, indexes, slots_count)) return;
    }
    TableReader storage = {q, 0, 0, 0, 0};
    TableArray *table = new_array(&storage, 2, 0);
    TableArray *output_header = project_row(&storage, header, header->length ? length : 0, indexes);
    TableArray *output_rows = new_array(&storage, rows->length, q->rows_shape);
    if (table) {
        table->items[0] = output_header;
        table->items[1] = output_rows;
    }
    for (uint64_t i = 0; i < rows->length; i++) {
        TableArray *row = project_row(&storage, rows->items[i], length, indexes);
        if (output_rows) output_rows->items[i] = row;
    }
    q->size = storage.used;
}

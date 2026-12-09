/* Row links and hash entries use one-based indexes, leaving zero as the sentinel. */
typedef struct {
    uint32_t first, last, count;
} JoinSlot;

static uint64_t join_slot_count(uint64_t items)
{
    uint64_t slots = 1;
    while (slots < 2 * items) slots *= 2;
    return slots;
}

static int index_join_header(TableRequest *q, const TableArray *header, ColumnSlot *slots,
                             uint64_t slot_count, uint64_t *key_column)
{
    const TableString *key = (const TableString *)(uintptr_t)q->column_key;
    for (uint64_t i = 0; i < slot_count; i++) slots[i] = (ColumnSlot){0, 0};
    for (uint64_t i = 0; i < header->length; i++) {
        const TableString *name = header->items[i];
        ColumnSlot *slot = find_column_slot(header, slots, slot_count - 1, name);
        if (slot->first) {
            q->column_name = name;
            q->record = 1;
            q->field = i + 1;
            q->status = TABLE_COLUMN_AMBIGUOUS;
            return 0;
        }
        slot->first = (uint32_t)(i + 1);
    }
    const ColumnSlot *slot = find_column_slot(header, slots, slot_count - 1, key);
    if (!slot->first) {
        q->column_name = key;
        q->status = TABLE_COLUMN_NOT_FOUND;
        return 0;
    }
    *key_column = slot->first - 1;
    return 1;
}

static int check_join_headers(TableRequest *q, const TableArray *left, const TableArray *right)
{
    ColumnSlot *slots = q->scratch;
    uint64_t left_count = join_slot_count(left->length), right_count = join_slot_count(right->length);
    q->error_side = TABLE_SIDE_LEFT;
    if (!index_join_header(q, left, slots, left_count, &q->selected_column)) return 0;
    q->error_side = TABLE_SIDE_RIGHT;
    if (!index_join_header(q, right, slots + left_count, right_count, &q->other_column)) return 0;
    for (uint64_t i = 0; i < right->length; i++) {
        if (i == q->other_column) continue;
        const TableString *name = right->items[i];
        if (find_column_slot(left, slots, left_count - 1, name)->first) {
            q->column_name = name;
            q->record = 1;
            q->field = i + 1;
            q->status = TABLE_JOIN_COLUMN_CONFLICT;
            return 0;
        }
    }
    q->error_side = TABLE_SIDE_NONE;
    return 1;
}

static const TableString *join_key(const TableArray *rows, uint64_t row, uint64_t column)
{
    return ((const TableArray *)rows->items[row])->items[column];
}

static JoinSlot *find_join_slot(const TableArray *rows, uint64_t column, JoinSlot *slots,
                                uint64_t mask, const TableString *key)
{
    uint64_t index = table_text_hash(key) & mask;
    while (slots[index].first) {
        const TableString *other = join_key(rows, slots[index].first - 1, column);
        if (table_text_equals(other, key->bytes, key->length)) break;
        index = (index + 1) & mask;
    }
    return &slots[index];
}

static int plan_join_rows(TableRequest *q, const TableArray *left, const TableArray *right,
                          uint64_t slot_count, JoinSlot *slots, uint32_t *next)
{
    for (uint64_t i = 0; i < slot_count; i++) slots[i] = (JoinSlot){0, 0, 0};
    for (uint64_t i = 0; i < right->length; i++) {
        const TableString *key = join_key(right, i, q->other_column);
        if (!key->length) continue;
        JoinSlot *slot = find_join_slot(right, q->other_column, slots, slot_count - 1, key);
        uint32_t row = (uint32_t)(i + 1);
        if (slot->last) next[slot->last - 1] = row;
        else slot->first = row;
        next[i] = 0;
        slot->last = row;
        slot->count++;
    }

    uint64_t cell_capacity = TABLE_MAX_CELLS / q->width - 1;
    uint64_t row_capacity = TABLE_MAX_RECORDS - 1;
    for (uint64_t i = 0; i < left->length; i++) {
        const TableString *key = join_key(left, i, q->selected_column);
        if (!key->length) continue;
        const JoinSlot *slot = find_join_slot(right, q->other_column, slots, slot_count - 1, key);
        if (slot->count > row_capacity - q->records) { q->status = TABLE_ROW_LIMIT; return 0; }
        if (slot->count > cell_capacity - q->records) { q->status = TABLE_CELL_LIMIT; return 0; }
        q->records += slot->count;
    }
    return 1;
}

static TableArray *join_row(TableReader *storage, const TableArray *left, const TableArray *right)
{
    const TableRequest *q = storage->request;
    TableArray *row = new_array(storage, q->width, q->row_shape);
    if (row) {
        uint64_t out = 0;
        for (uint64_t i = 0; i < left->length; i++) row->items[out++] = left->items[i];
        for (uint64_t i = 0; i < right->length; i++) if (i != q->other_column) row->items[out++] = right->items[i];
    }
    return row;
}

static void join_table(TableRequest *q)
{
    const TableArray *left_header = q->table->items[0], *left = q->table->items[1];
    const TableArray *right_header = q->other_table->items[0], *right = q->other_table->items[1];
    if (!q->scratch) {
        q->error_side = TABLE_SIDE_LEFT;
        if (!left_header->length) { q->status = TABLE_JOIN_HEADER_REQUIRED; return; }
        if (!validate_table_shape(q, left_header, left, left_header->length)) return;
        q->record = 0;
        q->error_side = TABLE_SIDE_RIGHT;
        if (!right_header->length) { q->status = TABLE_JOIN_HEADER_REQUIRED; return; }
        if (!validate_table_shape(q, right_header, right, right_header->length)) return;
        q->record = 0;
        q->error_side = TABLE_SIDE_NONE;
        q->width = left_header->length + right_header->length - 1;
        if (q->width > TABLE_MAX_CELLS) { q->status = TABLE_CELL_LIMIT; return; }
        uint64_t header_bytes = (join_slot_count(left_header->length) + join_slot_count(right_header->length)) * sizeof(ColumnSlot);
        uint64_t row_bytes = join_slot_count(right->length) * sizeof(JoinSlot) + right->length * sizeof(uint32_t);
        q->size = header_bytes > row_bytes ? header_bytes : row_bytes;
        return;
    }

    uint64_t slot_count = join_slot_count(right->length);
    JoinSlot *slots = q->scratch;
    uint32_t *next = (uint32_t *)(slots + slot_count);
    if (!q->storage && (!check_join_headers(q, left_header, right_header) ||
                        !plan_join_rows(q, left, right, slot_count, slots, next))) return;

    TableReader storage = {q, 0, 0, 0, 0};
    TableArray *table = new_array(&storage, 2, 0);
    TableArray *header = join_row(&storage, left_header, right_header);
    TableArray *rows = new_array(&storage, q->records, q->rows_shape);
    if (!table) {
        /* Each resulting row has the same aligned header and slot count. */
        take(&storage, q->records * (sizeof(TableArray) + q->width * sizeof(void *)));
    } else {
        table->items[0] = header;
        table->items[1] = rows;
        uint64_t out = 0;
        for (uint64_t i = 0; i < left->length && out < q->records; i++) {
            const TableString *key = join_key(left, i, q->selected_column);
            if (!key->length) continue;
            const JoinSlot *slot = find_join_slot(right, q->other_column, slots, slot_count - 1, key);
            for (uint32_t row = slot->first; row; row = next[row - 1])
                rows->items[out++] = join_row(&storage, left->items[i], right->items[row - 1]);
        }
    }
    q->size = storage.used;
}

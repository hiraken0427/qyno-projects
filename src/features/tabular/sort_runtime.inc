static int text_order(const TableString *left, const TableString *right)
{
    uint64_t length = left->length < right->length ? left->length : right->length;
    for (uint64_t i = 0; i < length; i++) {
        if (left->bytes[i] != right->bytes[i]) return left->bytes[i] < right->bytes[i] ? -1 : 1;
    }
    return (left->length > right->length) - (left->length < right->length);
}

static int cell_order(WideBits left, WideBits right, int type)
{
    if (type == TABLE_STR || type == TABLE_CHAR)
        return text_order((const TableString *)(uintptr_t)left.lo, (const TableString *)(uintptr_t)right.lo);
    if (type == TABLE_BOOL) return (left.lo > right.lo) - (left.lo < right.lo);
    if (type >= 1000) {
        Q a = real(left, type), b = real(right, type);
        return (a > b) - (a < b);
    }
    U a = integer(left, type), b = integer(right, type);
    if (type < 0) return ((I)a > (I)b) - ((I)a < (I)b);
    return (a > b) - (a < b);
}

static int prepare_sort_keys(TableRequest *q, const TableArray *header, const TableArray *rows,
                             WideBits *keys)
{
    uint64_t column = q->selected_column;
    if (header->length) q->column_name = header->items[column];
    q->field = column + 1;
    for (uint64_t i = 0; i < rows->length; i++) {
        const TableArray *row = rows->items[i];
        const TableString *cell = row->items[column];
        if (q->target == TABLE_STR) { keys[i] = (WideBits){(uintptr_t)cell, 0}; continue; }
        const unsigned char *text = cell->bytes;
        uint64_t length = cell->length;
        if (q->target != TABLE_CHAR) column_trim(cell, &text, &length);
        keys[i] = (WideBits){0, 0};
        q->status = length ? column_value(q, cell, text, length, &keys[i]) : TABLE_MISSING_VALUE;
        if (q->status) {
            q->record = i + 1 + (header->length != 0);
            q->cell = cell;
            return 0;
        }
    }
    return 1;
}

static const uint32_t *merge_sort_rows(const TableRequest *q, const WideBits *keys, uint64_t length,
                                      uint32_t *order, uint32_t *scratch)
{
    for (uint64_t i = 0; i < length; i++) order[i] = (uint32_t)i;
    for (uint64_t step = 1; step < length; step *= 2) {
        for (uint64_t start = 0; start < length; start += 2 * step) {
            uint64_t mid = start + step < length ? start + step : length;
            uint64_t end = mid + step < length ? mid + step : length;
            uint64_t a = start, b = mid, next = start;
            while (a < mid && b < end) {
                int cmp = cell_order(keys[order[a]], keys[order[b]], (int)q->target);
                if (q->descending ? cmp >= 0 : cmp <= 0) scratch[next++] = order[a++];
                else scratch[next++] = order[b++];
            }
            while (a < mid) scratch[next++] = order[a++];
            while (b < end) scratch[next++] = order[b++];
        }
        uint32_t *previous = order;
        order = scratch;
        scratch = previous;
    }
    return order;
}

static void sort_table(TableRequest *q)
{
    const TableArray *header = q->table->items[0], *rows = q->table->items[1];
    if (!q->scratch) {
        uint64_t width = table_width(header, rows);
        q->selected_column = find_column(q, header, width);
        if (q->status || !validate_table_shape(q, header, rows, width)) return;
        q->size = rows->length * (sizeof(WideBits) + 2 * sizeof(uint32_t));
        return;
    }
    if (!q->storage) {
        WideBits *keys = q->scratch;
        uint32_t *order = (uint32_t *)(keys + rows->length);
        if (!prepare_sort_keys(q, header, rows, keys)) return;
        q->sort_order = merge_sort_rows(q, keys, rows->length, order, order + rows->length);
    }
    TableReader storage = {q, 0, 0, 0, 0};
    TableArray *table = new_array(&storage, 2, 0);
    TableArray *output_header = copy_table_row(&storage, header, q->row_shape);
    TableArray *output_rows = new_array(&storage, rows->length, q->rows_shape);
    if (table) {
        table->items[0] = output_header;
        table->items[1] = output_rows;
    }
    for (uint64_t i = 0; i < rows->length; i++) {
        TableArray *row = copy_table_row(&storage, rows->items[q->sort_order[i]], q->row_shape);
        if (output_rows) output_rows->items[i] = row;
    }
    q->size = storage.used;
}

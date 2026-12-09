static int table_text_equals(const TableString *left, const unsigned char *right, uint64_t length)
{
    if (left->length != length) return 0;
    for (uint64_t i = 0; i < length; i++)
        if (left->bytes[i] != right[i]) return 0;
    return 1;
}

static void column_trim(const TableString *cell, const unsigned char **text, uint64_t *length)
{
    GraphemeIterator it;
    uint64_t offset, width, start = cell->length, end = cell->length;
    int white;
    grapheme_begin(&it, cell->bytes, cell->length);
    while (grapheme_next(&it, &offset, &width, &white) > 0) if (!white) {
        if (start == cell->length) start = offset;
        end = offset + width;
    }
    *text = cell->bytes + start;
    *length = end - start;
}

static int column_boolean(const unsigned char *s, uint64_t length, const char *word, uint64_t size)
{
    if (length != size) return 0;
    for (uint64_t i = 0; i < size; i++) {
        unsigned char c = s[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != (unsigned char)word[i]) return 0;
    }
    return 1;
}

static int column_value(TableRequest *q, const TableString *cell, const unsigned char *text,
                        uint64_t length, WideBits *value)
{
    if (q->target == TABLE_STR || q->target == TABLE_CHAR) {
        if (q->target == TABLE_CHAR) {
            uint64_t offset, width, count;
            if (grapheme_scan(text, length, -1, &offset, &width, &count) || count != 1)
                return TABLE_INVALID_VALUE;
        }
        value->lo = (uint64_t)(uintptr_t)cell;
        return TABLE_OK;
    }
    if (q->target == TABLE_BOOL) {
        if (column_boolean(text, length, "true", 4)) value->lo = 1;
        else if (column_boolean(text, length, "false", 5)) value->lo = 0;
        else return TABLE_INVALID_VALUE;
        return TABLE_OK;
    }

    WideRequest r = {0};
    r.ty = q->target;
    r.input = (const char *)text;
    if (length > INT32_MAX) return TABLE_VALUE_RANGE;
    r.length = (int64_t)length;
    if (q->target < 1000) {
        uint64_t i = text[0] == '-' || text[0] == '+';
        if (i == length) return TABLE_INVALID_VALUE;
        for (; i < length; i++)
            if (text[i] < '0' || text[i] > '9') return TABLE_INVALID_VALUE;
        r.base = 10;
        r.status = read_integer(&r);
    } else {
        /* Validate the complete decimal token before reporting range errors. */
        uint64_t i = text[0] == '-' || text[0] == '+', digits = 0;
        while (i < length && text[i] >= '0' && text[i] <= '9') { i++; digits++; }
        if (i < length && text[i] == '.') {
            i++;
            while (i < length && text[i] >= '0' && text[i] <= '9') { i++; digits++; }
        }
        if (!digits) return TABLE_INVALID_VALUE;
        if (i < length && (text[i] == 'e' || text[i] == 'E')) {
            i++;
            if (i < length && (text[i] == '-' || text[i] == '+')) i++;
            uint64_t first = i;
            while (i < length && text[i] >= '0' && text[i] <= '9') i++;
            if (i == first) return TABLE_INVALID_VALUE;
        }
        if (i != length) return TABLE_INVALID_VALUE;
        r.status = read_real(&r);
    }
    if (r.status == 2) return TABLE_VALUE_RANGE;
    if (r.status || r.used != r.length) return TABLE_INVALID_VALUE;
    *value = r.out;
    return TABLE_OK;
}

static uint64_t find_column(TableRequest *q, const TableArray *header, uint64_t width)
{
    if (q->selector_kind != TABLE_NAME) {
        uint64_t index = q->column_key;
        if (q->selector_kind == TABLE_WIDE_INDEX) {
            const WideBits *value = (const WideBits *)(uintptr_t)q->column_key;
            index = value ? (value->hi ? UINT64_MAX : value->lo) : 0;
        }
        if (index >= width) q->status = TABLE_COLUMN_RANGE;
        return index;
    }
    const TableString *key = (const TableString *)(uintptr_t)q->column_key;
    uint64_t found = UINT64_MAX;
    q->column_name = key;
    for (uint64_t i = 0; i < header->length; i++) {
        if (!table_text_equals(header->items[i], key->bytes, key->length)) continue;
        if (found != UINT64_MAX) {
            q->record = 1;
            q->field = i + 1;
            q->status = TABLE_COLUMN_AMBIGUOUS;
            return found;
        }
        found = i;
    }
    if (found == UINT64_MAX) q->status = TABLE_COLUMN_NOT_FOUND;
    return found;
}

static uint64_t table_width(const TableArray *header, const TableArray *rows)
{
    if (!header->length && rows->length) return ((const TableArray *)rows->items[0])->length;
    return header->length;
}

static void select_column(TableRequest *q)
{
    const TableArray *header = q->table->items[0], *rows = q->table->items[1];
    uint64_t count = 0;
    int skip = table_text_equals(q->missing, (const unsigned char *)"skip", 4);
    int boxed = q->target == 128 || q->target == -128 || q->target == W_QUAD;
    if (!skip && !table_text_equals(q->missing, (const unsigned char *)"error", 5)) {
        q->status = TABLE_MISSING_MODE;
        q->cell = q->missing;
        return;
    }
    uint64_t width = table_width(header, rows);
    uint64_t column = find_column(q, header, width);
    if (q->status) return;
    if (header->length) q->column_name = header->items[column];
    if (rows->length > TABLE_MAX_RECORDS - (header->length != 0)) {
        q->record = TABLE_MAX_RECORDS + 1;
        q->status = TABLE_ROW_LIMIT;
        return;
    }
    if (!q->storage) {
        q->size = sizeof(TableArray) + 3 * sizeof(uint64_t) +
                  rows->length * (sizeof(void *) + (boxed ? sizeof(WideBits) : 0));
        return;
    }

    TableArray *result = q->storage;
    uint64_t *shape = (uint64_t *)(result + 1);
    void **items = (void **)(shape + 3);
    WideBits *boxes = (WideBits *)(items + rows->length);
    shape[0] = 1;
    shape[1] = q->column_type;
    shape[2] = UINT64_MAX;
    for (uint64_t i = 0; i < rows->length; i++) {
        const TableArray *row = rows->items[i];
        q->record = i + 1 + (header->length != 0);
        q->cell = 0;
        if (row->length != width) {
            q->field = (row->length < width ? row->length : width) + 1;
            q->status = TABLE_COLUMN_COUNT;
            return;
        }
        q->field = column + 1;
        const TableString *cell = row->items[column];
        const unsigned char *text = cell->bytes;
        uint64_t length = cell->length;
        if (q->target != TABLE_STR && q->target != TABLE_CHAR) column_trim(cell, &text, &length);
        if (!length && skip) continue;
        q->cell = cell;
        WideBits value = {0, 0};
        q->status = length ? column_value(q, cell, text, length, &value) : TABLE_MISSING_VALUE;
        if (q->status) return;
        if (boxed) {
            boxes[count] = value;
            items[count] = &boxes[count];
        } else items[count] = (void *)(uintptr_t)value.lo;
        count++;
    }
    result->length = result->capacity = count;
    result->shape = shape;
    result->items = count ? items : 0;
    result->borrows = 0;
}

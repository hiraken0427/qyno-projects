#include "table_runtime.h"
#include "../text/grapheme_runtime.h"

#define TABLE_MAX_RECORDS UINT64_C(1048576)
#define TABLE_MAX_CELLS UINT64_C(4194304)

static const unsigned char bom[] = {0xef, 0xbb, 0xbf};

typedef struct {
    TableRequest *request;
    uint64_t pos, line_start, line;
    uint64_t used;
} TableReader;

typedef struct {
    uint64_t start, end, length;
    int quoted;
} TableCell;

static int starts_with_bom(const unsigned char *text, uint64_t length)
{
    return length >= sizeof(bom) && text[0] == bom[0] && text[1] == bom[1] && text[2] == bom[2];
}

static int newline(unsigned char c)
{
    return c == '\n' || c == '\r';
}

static uint64_t newline_size(const unsigned char *text, uint64_t left)
{
    return text[0] == '\r' && left > 1 && text[1] == '\n' ? 2 : 1;
}

static int read_error(TableReader *reader, uint64_t status)
{
    TableRequest *q = reader->request;
    uint64_t offset, width, count;
    q->status = status;
    q->data_line = reader->line;
    grapheme_scan(q->input + reader->line_start, reader->pos - reader->line_start,
                  -1, &offset, &width, &count);
    q->data_column = count + 1;
    return 0;
}

static int read_cell(TableReader *reader, TableCell *cell)
{
    TableRequest *q = reader->request;
    const unsigned char *s = q->input;
    uint64_t pos = reader->pos;
    cell->quoted = pos < q->length && s[pos] == '"';
    cell->start = pos + cell->quoted;
    cell->length = 0;
    reader->pos = cell->start;
    while (reader->pos < q->length) {
        unsigned char c = s[reader->pos];
        unsigned width = 1;
        if (c == '"') {
            if (!cell->quoted) return read_error(reader, TABLE_BAD_QUOTE);
            if (reader->pos + 1 < q->length && s[reader->pos + 1] == '"') {
                reader->pos += 2;
                cell->length++;
                continue;
            }
            cell->end = reader->pos++;
            if (reader->pos < q->length && s[reader->pos] != q->delimiter &&
                !newline(s[reader->pos])) return read_error(reader, TABLE_BAD_QUOTE);
            return 1;
        }
        if (!cell->quoted && (c == q->delimiter || newline(c))) break;
        if (newline(c)) {
            width = (unsigned)newline_size(s + reader->pos, q->length - reader->pos);
            reader->line++;
            reader->line_start = reader->pos + width;
        } else if (c >= 128) {
            width = grapheme_utf8_width(s + reader->pos, q->length - reader->pos);
            if (!width) return read_error(reader, TABLE_BAD_UTF8);
        }
        reader->pos += width;
        cell->length += width;
    }
    if (cell->quoted) return read_error(reader, TABLE_OPEN_QUOTE);
    cell->end = reader->pos;
    return 1;
}

static void *take(TableReader *reader, uint64_t size)
{
    /* The collector recognizes aligned interior pointers into the table block. */
    unsigned char *base = reader->request->storage;
    uint64_t offset = reader->used;
    reader->used += (size + 7) & ~UINT64_C(7);
    return base ? base + offset : 0;
}

static TableArray *new_array(TableReader *reader, uint64_t length, const void *shape)
{
    TableArray *array = take(reader, sizeof(TableArray));
    void **items = take(reader, length * sizeof(*items));
    if (array) {
        array->length = array->capacity = length;
        array->shape = shape;
        array->items = length ? items : 0;
        array->borrows = 0;
    }
    return array;
}

static TableString *new_cell(TableReader *reader, const TableCell *cell)
{
    TableString *value = take(reader, sizeof(TableString) + cell->length);
    if (value) {
        const unsigned char *s = reader->request->input;
        uint64_t offset = 0;
        value->length = cell->length;
        for (uint64_t i = cell->start; i < cell->end; i++) {
            value->bytes[offset++] = s[i];
            if (cell->quoted && s[i] == '"') i++;
        }
    }
    return value;
}

static void parse_table(TableRequest *q)
{
    TableReader reader = {q, 0, 0, 1, 0};
    TableArray *table, *header, *rows;
    uint64_t records = 0, width = 0, cells = 0;
    if (q->max_bytes < 0 || q->max_bytes > TABLE_MAX_BYTES) {
        q->status = TABLE_BAD_LIMIT;
        return;
    }
    if (q->length > (uint64_t)q->max_bytes) {
        q->status = TABLE_BYTE_LIMIT;
        return;
    }
    if (starts_with_bom(q->input, q->length)) reader.line_start = reader.pos = sizeof(bom);

    table = new_array(&reader, 2, 0);
    header = new_array(&reader, q->header ? q->width : 0, q->row_shape);
    rows = new_array(&reader, q->records - (q->header && q->records > 0), q->rows_shape);
    if (table) {
        table->items[0] = header;
        table->items[1] = rows;
    }
    while (reader.pos < q->length) {
        TableArray *row = 0;
        int is_header = q->header && records == 0;
        uint64_t fields = 0;
        q->record = records + 1;
        q->field = 1;
        if (records == TABLE_MAX_RECORDS) {
            read_error(&reader, TABLE_ROW_LIMIT);
            return;
        }
        if (!is_header) {
            row = new_array(&reader, q->width, q->row_shape);
            if (rows) rows->items[records - q->header] = row;
        } else row = header;
        do {
            TableCell cell;
            TableString *value;
            q->field = fields + 1;
            if (records && fields == width) {
                read_error(&reader, TABLE_COLUMN_COUNT);
                return;
            }
            if (cells == TABLE_MAX_CELLS) {
                read_error(&reader, TABLE_CELL_LIMIT);
                return;
            }
            if (!read_cell(&reader, &cell)) return;
            value = new_cell(&reader, &cell);
            if (row) row->items[fields] = value;
            fields++;
            cells++;
            if (reader.pos == q->length || q->input[reader.pos] != q->delimiter) break;
            reader.pos++;
        } while (1);
        if (records && fields != width) {
            q->field = fields + 1;
            read_error(&reader, TABLE_COLUMN_COUNT);
            return;
        }
        width = fields;
        records++;
        if (reader.pos < q->length) {
            reader.pos += newline_size(q->input + reader.pos, q->length - reader.pos);
            reader.line_start = reader.pos;
            reader.line++;
        }
    }
    if (!table) {
        /* Slots whose counts are known only after the measuring pass. */
        q->size = reader.used + cells * sizeof(void *) +
            (records - (q->header && records > 0)) * sizeof(void *);
        if (q->size > TABLE_MAX_BYTES) q->status = TABLE_BYTE_LIMIT;
    }
    q->records = records;
    q->width = width;
}

static int put(TableRequest *q, const unsigned char *data, uint64_t count)
{
    TableString *out = q->storage;
    if (count > (uint64_t)TABLE_MAX_BYTES - q->size) {
        q->status = TABLE_BYTE_LIMIT;
        return 0;
    }
    if (out) for (uint64_t i = 0; i < count; i++) out->bytes[q->size + i] = data[i];
    q->size += count;
    return 1;
}

static int format_cell(TableRequest *q, const TableString *cell, int first)
{
    static const unsigned char quote = '"';
    unsigned char delimiter = (unsigned char)q->delimiter;
    const unsigned char *s = cell->bytes;
    uint64_t length = cell->length;
    int quoted = (length == 0 && q->width == 1) || (first && starts_with_bom(s, length));
    if (q->field > 1 && !put(q, &delimiter, 1)) return 0;
    for (uint64_t i = 0; i < length;) {
        unsigned char c = s[i];
        unsigned width = c < 128 ? 1 : grapheme_utf8_width(s + i, length - i);
        if (!width) {
            q->status = TABLE_BAD_UTF8;
            return 0;
        }
        if (c == delimiter || c == quote || newline(c)) quoted = 1;
        i += width;
    }
    if (!quoted) return put(q, s, length);
    if (!put(q, &quote, 1)) return 0;
    uint64_t start = 0;
    for (uint64_t i = 0; i < length; i++) if (s[i] == quote) {
        if (!put(q, s + start, i - start + 1) || !put(q, &quote, 1)) return 0;
        start = i + 1;
    }
    return put(q, s + start, length - start) && put(q, &quote, 1);
}

static void format_table(TableRequest *q)
{
    const TableArray *header = q->table->items[0], *rows = q->table->items[1];
    const TableString *end = q->newline;
    uint64_t with_header = header->length > 0, cells = 0;
    q->size = 0;
    if (!((end->length == 1 && end->bytes[0] == '\n') ||
          (end->length == 2 && end->bytes[0] == '\r' && end->bytes[1] == '\n'))) {
        q->status = TABLE_BAD_NEWLINE;
        return;
    }
    if (rows->length > TABLE_MAX_RECORDS - with_header) {
        q->record = TABLE_MAX_RECORDS + 1;
        q->status = TABLE_ROW_LIMIT;
        return;
    }
    if (q->bom && !put(q, bom, sizeof(bom))) return;
    for (uint64_t i = 0; i < rows->length + with_header; i++) {
        const TableArray *row = with_header && i == 0 ? header : rows->items[i - with_header];
        q->record = i + 1;
        if (i == 0) q->width = row->length;
        if (!row->length || row->length != q->width) {
            q->field = (row->length < q->width ? row->length : q->width) + 1;
            q->status = TABLE_COLUMN_COUNT;
            return;
        }
        if (row->length > TABLE_MAX_CELLS - cells) {
            q->field = TABLE_MAX_CELLS - cells + 1;
            q->status = TABLE_CELL_LIMIT;
            return;
        }
        cells += row->length;
        for (uint64_t field = 0; field < row->length; field++) {
            q->field = field + 1;
            if (!format_cell(q, row->items[field], i == 0 && field == 0)) return;
        }
        if (!put(q, end->bytes, end->length)) return;
    }
    if (q->storage) ((TableString *)q->storage)->length = q->size;
    q->size += sizeof(TableString);
}

#include "column_runtime.inc"
#include "group_runtime.inc"
#include "select_runtime.inc"
#include "sort_runtime.inc"
#include "join_runtime.inc"

static void message_text(TableString *out, const unsigned char *text, uint64_t length)
{
    for (uint64_t i = 0; i < length && out->length < TABLE_MESSAGE_BYTES - sizeof(TableString); i++)
        out->bytes[out->length++] = text[i];
}

static void message_position(TableString *out, const TableString *name, uint64_t number)
{
    unsigned char digits[20];
    unsigned start = sizeof(digits);
    if (!number) return;
    message_text(out, name->bytes, name->length);
    do {
        digits[--start] = (unsigned char)('0' + number % 10);
        number /= 10;
    } while (number);
    message_text(out, digits + start, sizeof(digits) - start);
}

static void message_value(TableString *out, const TableString *name, const TableString *value)
{
    static const unsigned char quote = '"';
    if (!value) return;
    message_text(out, name->bytes, name->length);
    message_text(out, &quote, 1);
    uint64_t i = 0;
    while (i < value->length && i < 64) {
        unsigned char c = value->bytes[i];
        unsigned width = grapheme_utf8_width(value->bytes + i, value->length - i);
        if (c < 32 || c == 127 || !width) {
            static const unsigned char hex[] = "0123456789abcdef";
            unsigned char escaped[] = {'\\','x',hex[c >> 4],hex[c & 15]};
            message_text(out, escaped, sizeof(escaped));
            i++;
        } else {
            if (c == '"' || c == '\\') message_text(out, (const unsigned char *)"\\", 1);
            message_text(out, value->bytes + i, width);
            i += width;
        }
    }
    if (i < value->length) message_text(out, (const unsigned char *)"...", 3);
    message_text(out, &quote, 1);
}

/* Null storage measures and validates. The next pass fills the allocation. */
static void table_execute(TableRequest *q)
{
    q->status = TABLE_OK;
    if (q->operation == TABLE_VALIDATE_DELIMITER) {
        const TableString *text = q->delimiter_text;
        if (!valid_table_delimiter(text->bytes, text->length)) { q->status = TABLE_BAD_DELIMITER; return; }
        q->delimiter = text->bytes[0];
        return;
    }
    if (q->operation == TABLE_MESSAGE) {
        TableString *out = q->storage;
        out->length = 0;
        if (q->error_prefix) message_text(out, q->error_prefix->bytes, q->error_prefix->length);
        message_text(out, q->detail->bytes, q->detail->length);
        message_position(out, q->position_names[0], q->data_line);
        message_position(out, q->position_names[1], q->data_column);
        message_position(out, q->position_names[2], q->record);
        message_position(out, q->position_names[3], q->field);
        message_value(out, q->value_names[0], q->column_name);
        message_value(out, q->value_names[1], q->type_name);
        message_value(out, q->value_names[2], q->cell);
        return;
    }
    q->data_line = q->data_column = q->record = q->field = 0;
    q->error_side = TABLE_SIDE_NONE;
    if (q->operation == TABLE_COLUMN) select_column(q);
    else if (q->operation == TABLE_GROUP_BY) group_table(q);
    else if (q->operation == TABLE_SELECT) project_table(q);
    else if (q->operation == TABLE_SORT_BY) sort_table(q);
    else if (q->operation == TABLE_JOIN) join_table(q);
    else if (q->operation == TABLE_PARSE) parse_table(q);
    else format_table(q);
}

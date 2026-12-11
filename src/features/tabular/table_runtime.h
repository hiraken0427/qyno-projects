#ifndef QYNO_TABLE_RUNTIME_H
#define QYNO_TABLE_RUNTIME_H

#include <stdint.h>

enum { TABLE_PARSE, TABLE_FORMAT, TABLE_MESSAGE, TABLE_COLUMN, TABLE_GROUP_BY, TABLE_SELECT, TABLE_SORT_BY,
       TABLE_VALIDATE_DELIMITER, TABLE_JOIN };
enum { TABLE_INDEX, TABLE_NAME, TABLE_WIDE_INDEX };
enum {
    TABLE_OK, TABLE_BAD_UTF8, TABLE_BAD_QUOTE, TABLE_OPEN_QUOTE,
    TABLE_COLUMN_COUNT, TABLE_BYTE_LIMIT, TABLE_ROW_LIMIT, TABLE_CELL_LIMIT,
    TABLE_BAD_NEWLINE, TABLE_BAD_LIMIT, TABLE_COLUMN_NOT_FOUND, TABLE_COLUMN_AMBIGUOUS,
    TABLE_COLUMN_RANGE, TABLE_MISSING_VALUE, TABLE_INVALID_VALUE, TABLE_VALUE_RANGE,
    TABLE_MISSING_MODE, TABLE_EMPTY_SELECTION, TABLE_BAD_DELIMITER, TABLE_JOIN_HEADER_REQUIRED, TABLE_JOIN_COLUMN_CONFLICT
};
enum { TABLE_SIDE_NONE, TABLE_SIDE_LEFT, TABLE_SIDE_RIGHT };

enum { TABLE_STR, TABLE_CHAR = 1, TABLE_BOOL = 2 };
#define TABLE_DEFAULT_BYTES INT64_C(67108864)
#define TABLE_MAX_BYTES (INT64_MAX - 32)
#define TABLE_MESSAGE_BYTES 512

static inline int valid_table_delimiter(const unsigned char *text, uint64_t length)
{
    return length == 1 && (text[0] == '\t' || (text[0] >= ' ' && text[0] <= '~' && text[0] != '"'));
}

typedef struct {
    uint64_t length;
    unsigned char bytes[];
} TableString;

/* Native collection layout. Models use the same header with fixed slots. */
typedef struct {
    uint64_t length, capacity;
    const void *shape;
    void **items;
    uint64_t borrows;
} TableArray;

typedef struct {
    uint64_t operation, delimiter, header, bom;
    int64_t max_bytes;
    const unsigned char *input;
    uint64_t length;
    const TableArray *table;
    const TableString *newline;
    const void *row_shape, *rows_shape;
    void *storage;
    uint64_t size, records, width;
    uint64_t status, data_line, data_column, record, field;
    const TableString *detail, *position_names[4];
    uint64_t column_key, selector_kind, column_type;
    int64_t target;
    const TableString *missing, *type_name, *column_name, *cell, *value_names[3];
    const void *groups_shape;
    void *scratch;
    uint64_t selected_column, group_count;
    const TableArray *columns;
    uint64_t descending;
    const uint32_t *sort_order;
    const TableString *delimiter_text;
    const TableArray *other_table;
    uint64_t other_column, error_side;
    const TableString *error_prefix;
} TableRequest;

#endif

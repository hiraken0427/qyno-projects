#ifndef QYNO_TABLE_RUNTIME_H
#define QYNO_TABLE_RUNTIME_H

#include <stdint.h>

enum { TABLE_PARSE, TABLE_FORMAT, TABLE_MESSAGE };
enum {
    TABLE_OK, TABLE_BAD_UTF8, TABLE_BAD_QUOTE, TABLE_OPEN_QUOTE,
    TABLE_COLUMN_COUNT, TABLE_BYTE_LIMIT, TABLE_ROW_LIMIT, TABLE_CELL_LIMIT,
    TABLE_BAD_NEWLINE, TABLE_BAD_LIMIT
};

#define TABLE_DEFAULT_BYTES INT64_C(67108864)
#define TABLE_MAX_BYTES (INT64_MAX - 32)
#define TABLE_MESSAGE_BYTES 512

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
} TableRequest;

#endif

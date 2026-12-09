#ifndef QYNO_AGGREGATE_RUNTIME_H
#define QYNO_AGGREGATE_RUNTIME_H

#include "wide_runtime.h"

enum { AGG_SUM, AGG_MIN, AGG_MAX, AGG_MEAN };
enum { AGG_OK, AGG_EMPTY, AGG_NONFINITE, AGG_RANGE };

typedef struct {
    const uint64_t *items;
    uint64_t length;
    int64_t operation, from, to, status;
    WideBits result;
} AggregateRequest;

#endif

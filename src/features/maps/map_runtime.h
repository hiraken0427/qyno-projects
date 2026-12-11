#ifndef QYNO_MAP_RUNTIME_H
#define QYNO_MAP_RUNTIME_H

#include <stdint.h>

enum { MAP_LOOKUP, MAP_PUT, MAP_REPLACE, MAP_REMOVE, MAP_CLONE, MAP_KEYS, MAP_INSERT };
enum { MAP_SCALAR_KEY, MAP_TEXT_KEY, MAP_WIDE_KEY };

typedef struct {
    uint64_t hash, key, value;
} MapEntry;

typedef struct {
    uint64_t length, used, capacity;
    MapEntry entries[];
} MapData;

typedef struct {
    MapData *state;
    void *output;
    uint64_t key, value, operation, key_kind, snapshot;
    uint64_t bytes, found, result, failed;
} MapRequest;

void map_execute(MapRequest *request);

#endif

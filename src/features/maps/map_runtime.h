#ifndef QYNO_MAP_RUNTIME_H
#define QYNO_MAP_RUNTIME_H

#include <stdint.h>

enum {
    MAP_LOOKUP, MAP_PUT, MAP_REPLACE, MAP_REMOVE, MAP_CLONE, MAP_KEYS, MAP_INSERT,
    MAP_SET_EQUAL, MAP_SET_UNION, MAP_SET_INTERSECTION, MAP_SET_DIFFERENCE, MAP_SET_XOR
};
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
    /* Set operations use value for the right-hand state and key for planned capacity. */
    uint64_t key, value, operation, key_kind, snapshot;
    uint64_t bytes, found, result, failed;
} MapRequest;

void map_execute(MapRequest *request);

#endif

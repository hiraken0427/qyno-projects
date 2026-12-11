#include "map_runtime.h"

static uint64_t *map_buckets(MapData *map)
{
    return (uint64_t *)(map->entries + map->capacity);
}

/* A nonzero hash marks a live entry in the insertion-order array. */
static uint64_t map_mix(uint64_t x)
{
    x ^= x >> 30;
    x *= UINT64_C(0xbf58476d1ce4e5b9);
    x ^= x >> 27;
    x *= UINT64_C(0x94d049bb133111eb);
    return x ^ (x >> 31);
}

static uint64_t map_hash(uint64_t key, uint64_t kind)
{
    if (kind == MAP_TEXT_KEY) {
        const uint64_t *text = (const uint64_t *)(uintptr_t)key;
        const unsigned char *bytes = (const unsigned char *)(text + 1);
        uint64_t hash = UINT64_C(14695981039346656037);
        for (uint64_t i = 0; i < *text; i++)
            hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
        return map_mix(hash) | 1;
    }
    if (kind == MAP_WIDE_KEY) {
        const uint64_t *bits = (const uint64_t *)(uintptr_t)key;
        key = bits ? bits[0] ^ map_mix(bits[1]) : 0;
    }
    return map_mix(key) | 1;
}

static int map_equal(uint64_t a, uint64_t b, uint64_t kind)
{
    if (a == b) return 1;
    if (kind == MAP_TEXT_KEY) {
        const uint64_t *left = (const uint64_t *)(uintptr_t)a;
        const uint64_t *right = (const uint64_t *)(uintptr_t)b;
        if (*left != *right) return 0;
        const unsigned char *x = (const unsigned char *)(left + 1);
        const unsigned char *y = (const unsigned char *)(right + 1);
        for (uint64_t i = 0; i < *left; i++)
            if (x[i] != y[i]) return 0;
        return 1;
    }
    if (kind == MAP_WIDE_KEY) {
        const uint64_t *left = (const uint64_t *)(uintptr_t)a;
        const uint64_t *right = (const uint64_t *)(uintptr_t)b;
        return (left ? left[0] : 0) == (right ? right[0] : 0) &&
               (left ? left[1] : 0) == (right ? right[1] : 0);
    }
    return 0;
}

static uint64_t *map_slot(MapData *map, uint64_t hash, uint64_t key,
                          uint64_t kind, int *found)
{
    uint64_t *buckets = map_buckets(map);
    uint64_t mask = map->capacity * 2 - 1;
    uint64_t *vacant = 0;
    for (uint64_t i = hash & mask;; i = (i + 1) & mask) {
        uint64_t item = buckets[i];
        if (!item) return vacant ? vacant : &buckets[i];
        if (item == UINT64_MAX) {
            if (!vacant) vacant = &buckets[i];
        } else {
            MapEntry *entry = &map->entries[item - 1];
            if (entry->hash == hash && map_equal(entry->key, key, kind)) {
                *found = 1;
                return &buckets[i];
            }
        }
    }
}

static void map_rebuild(MapData *out, MapData *source, uint64_t capacity)
{
    uint64_t *buckets;
    out->capacity = capacity;
    out->length = out->used = 0;
    buckets = map_buckets(out);
    for (uint64_t i = 0; i < capacity * 2; i++) buckets[i] = 0;
    if (!source) return;
    for (uint64_t i = 0; i < source->used; i++) {
        MapEntry entry = source->entries[i];
        if (!entry.hash) continue;
        uint64_t mask = capacity * 2 - 1;
        uint64_t slot = entry.hash & mask;
        while (buckets[slot]) slot = (slot + 1) & mask;
        out->entries[out->used++] = entry;
        buckets[slot] = out->used;
    }
    out->length = out->used;
}

void map_execute(MapRequest *q)
{
    MapData *map = q->state;
    uint64_t capacity = map ? map->capacity : 8;
    q->bytes = q->failed = q->found = q->result = 0;
    if (q->operation == MAP_KEYS) {
        uint64_t length = map ? map->length : 0;
        if (!q->output) {
            q->bytes = (length + 5) * sizeof(uint64_t);
            return;
        }
        uint64_t *array = q->output, *items = array + 5;
        array[0] = array[1] = length;
        array[2] = q->value; /* array shape */
        array[3] = (uint64_t)(uintptr_t)items;
        array[4] = 0;
        if (map) {
            for (uint64_t i = 0; i < map->used; i++)
                if (map->entries[i].hash) *items++ = map->entries[i].key;
        }
        q->result = (uint64_t)(uintptr_t)array;
        return;
    }
    if (q->operation == MAP_CLONE) {
        if (!map || !map->length) { q->state = 0; return; }
        while (capacity > 8 && map->length <= capacity / 4) capacity /= 2;
        if (q->output) {
            map_rebuild(q->output, map, capacity);
            q->state = q->output;
        } else q->bytes = sizeof(MapData) + capacity * (sizeof(MapEntry) + 2 * sizeof(uint64_t));
        return;
    }

    uint64_t hash = map_hash(q->key, q->key_kind);
    int found = 0;
    uint64_t *slot = map ? map_slot(map, hash, q->key, q->key_kind, &found) : 0;
    q->found = found;
    if (q->operation == MAP_LOOKUP) {
        if (found) q->result = map->entries[*slot - 1].value;
        return;
    }
    if ((q->operation == MAP_REMOVE || q->operation == MAP_REPLACE) && !found) return;
    if (q->operation == MAP_INSERT && found) return;

    int full = !map || (!found && map->used == capacity);
    if (full && map && map->length >= capacity / 2) {
        /* Keep the byte count representable in the generated allocator ABI. */
        if (capacity > ((UINT64_C(1) << 60) - sizeof(MapData)) /
                       (2 * (sizeof(MapEntry) + 2 * sizeof(uint64_t)))) {
            q->failed = 1;
            return;
        }
        capacity *= 2;
    }
    if (full || q->snapshot) {
        if (!q->output) {
            q->bytes = sizeof(MapData) + capacity * (sizeof(MapEntry) + 2 * sizeof(uint64_t));
            return;
        }
        map_rebuild(q->output, map, capacity);
        map = q->state = q->output;
        found = 0;
        slot = map_slot(map, hash, q->key, q->key_kind, &found);
    }
    if (q->operation == MAP_REMOVE) {
        MapEntry *entry = &map->entries[*slot - 1];
        entry->hash = entry->key = entry->value = 0;
        *slot = UINT64_MAX;
        map->length--;
    } else if (found) {
        map->entries[*slot - 1].value = q->value;
    } else {
        map->entries[map->used++] = (MapEntry){hash, q->key, q->value};
        *slot = map->used;
        map->length++;
    }
}

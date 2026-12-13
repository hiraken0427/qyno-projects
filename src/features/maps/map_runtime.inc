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

#define MAP_ENTRY_BYTES (sizeof(MapEntry) + 2 * sizeof(uint64_t))
#define MAP_MAX_CAPACITY (((UINT64_C(1) << 60) - sizeof(MapData)) / MAP_ENTRY_BYTES)

static void map_initialize(MapData *out, uint64_t capacity)
{
    out->capacity = capacity;
    out->length = out->used = 0;
    uint64_t *buckets = map_buckets(out);
    for (uint64_t i = 0; i < capacity * 2; i++) buckets[i] = 0;
}

/* The entry is known to be absent, and freshly built tables have no tombstones. */
static void map_append_unique(MapData *out, MapEntry entry)
{
    uint64_t *buckets = map_buckets(out);
    uint64_t mask = out->capacity * 2 - 1;
    uint64_t slot = entry.hash & mask;
    while (buckets[slot]) slot = (slot + 1) & mask;
    out->entries[out->used++] = entry;
    buckets[slot] = out->used;
    out->length++;
}

static void map_rebuild(MapData *out, MapData *source, uint64_t capacity)
{
    map_initialize(out, capacity);
    if (source)
        for (uint64_t i = 0; i < source->used; i++)
            if (source->entries[i].hash) map_append_unique(out, source->entries[i]);
}

static int map_has_entry(MapData *map, MapEntry entry, uint64_t key_kind)
{
    int found = 0;
    if (map) map_slot(map, entry.hash, entry.key, key_kind, &found);
    return found;
}

static int map_set_equal(MapData *left, MapData *right, uint64_t key_kind)
{
    uint64_t left_length = left ? left->length : 0;
    uint64_t right_length = right ? right->length : 0;
    if (left == right) return 1;
    if (left_length != right_length) return 0;
    if (!left_length) return 1;
    for (uint64_t i = 0; i < left->used; i++) {
        MapEntry entry = left->entries[i];
        if (entry.hash && !map_has_entry(right, entry, key_kind)) return 0;
    }
    return 1;
}

static uint64_t map_set_collect(MapData *out, MapData *source, MapData *other,
                                uint64_t key_kind, int match)
{
    uint64_t count = 0;
    if (!source) return 0;
    for (uint64_t i = 0; i < source->used; i++) {
        MapEntry entry = source->entries[i];
        if (!entry.hash || map_has_entry(other, entry, key_kind) != match) continue;
        if (out) map_append_unique(out, entry);
        count++;
    }
    return count;
}

static void map_set_operation(MapRequest *q)
{
    MapData *left = q->state, *right = (MapData *)(uintptr_t)q->value;
    MapData *out = q->output;
    if (q->operation == MAP_SET_EQUAL) {
        q->result = map_set_equal(left, right, q->key_kind);
        return;
    }

    /* Plan for the exact result so disjoint intersections need no allocation. */
    if (out) map_initialize(out, q->key);
    uint64_t length = map_set_collect(out, left, q->operation == MAP_SET_UNION ? 0 : right,
                                      q->key_kind, q->operation == MAP_SET_INTERSECTION);
    if (q->operation == MAP_SET_UNION || q->operation == MAP_SET_XOR)
        length += map_set_collect(out, right, left, q->key_kind, 0);
    if (out || !length) {
        q->state = out;
        return;
    }
    uint64_t capacity = 8;
    while (capacity < length) {
        if (capacity > MAP_MAX_CAPACITY / 2) {
            q->failed = 1;
            return;
        }
        capacity *= 2;
    }
    q->key = capacity;
    q->bytes = sizeof(MapData) + capacity * MAP_ENTRY_BYTES;
}

void map_execute(MapRequest *q)
{
    MapData *map = q->state;
    uint64_t capacity = map ? map->capacity : 8;
    q->bytes = q->failed = q->found = q->result = 0;
    if (q->operation >= MAP_SET_EQUAL) {
        map_set_operation(q);
        return;
    }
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
        } else q->bytes = sizeof(MapData) + capacity * MAP_ENTRY_BYTES;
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
        if (capacity > MAP_MAX_CAPACITY / 2) {
            q->failed = 1;
            return;
        }
        capacity *= 2;
    }
    if (full || q->snapshot) {
        if (!q->output) {
            q->bytes = sizeof(MapData) + capacity * MAP_ENTRY_BYTES;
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

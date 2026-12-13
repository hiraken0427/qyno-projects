#include <stddef.h>
#include "schema.h"
#include "../numeric/wide_runtime.h"
#include "../maps/map_runtime.inc"
enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ };
#define JSON_MAX (64u * 1024 * 1024)
typedef struct Item Item;
struct Item {
    Item *next, *child;
    Word begin, end, count;
    int kind;
    Bytes *key, *text;
    MapData *index;
};
typedef struct {
    NetRequest *q;
    const U8 *s;
    Word n, i, count, cap, indent;
    Bytes *out;
    Word *blocks;
    Item *pool;
    int remaining;
    char path[256];
    int pathlen;
} Json;
static void jerror(Json *j, int code, Word at)
{
    NetRequest *q = j->q;
    if (q->status)
        return;
    q->domain = 0;
    q->status = code;
    unsigned line = 1, col = 1;
    for (Word p = 0; p < at && p < j->n; p++) {
        if (j->s[p] == '\n') {
            line++;
            col = 1;
        } else if ((j->s[p] & 192) != 128)
            col++;
    }
    char msg[384];
    const char *reason = code == 13 ? (q->jp ? "JSON の上限を超えました" : "JSON limit exceeded")
                                    : (q->jp ? "JSON データが不正です" : "Invalid JSON");
    int k = length(reason);
    copy(msg, reason, k);
    msg[k++] = ' ';
    k += decimal(msg + k, line);
    msg[k++] = ':';
    k += decimal(msg + k, col);
    msg[k++] = ' ';
    copy(msg + k, j->path, j->pathlen);
    q->message = bytes(q, msg, k + j->pathlen);
}
static int peek(Json *j) { return j->i < j->n ? j->s[j->i] : -1; }
static int take(Json *j, int c)
{
    if (peek(j) != c)
        return 0;
    j->i++;
    return 1;
}
static void spaces(Json *j)
{
    while (take(j, 32) || take(j, 9) || take(j, 10) || take(j, 13)) {
    }
}
static int unit(Json *j)
{
    int x = 0;
    for (int i = 0; i < 4; i++) {
        int v = hex(peek(j));
        if (v < 0)
            return -1;
        x = 16 * x + v;
        j->i++;
    }
    return x;
}
static Bytes *jstring(Json *j)
{
    if (!take(j, '"'))
        return 0;
    Word k = j->i;
    while (k < j->n && j->s[k] != '"') {
        if (j->s[k] == '\\')
            k++;
        k++;
    }
    if (k >= j->n)
        return 0;
    Bytes *b = buffer(j->q, k - j->i);
    while (j->i < k) {
        int c = j->s[j->i++];
        if (c < 32)
            return 0;
        if (c != '\\') {
            b->s[b->n++] = c;
            continue;
        }
        c = j->s[j->i++];
        if (c == 'u') {
            c = unit(j);
            if (c < 0 || (c >= 56320 && c < 57344))
                return 0;
            if (c >= 55296 && c < 56320) {
                if (!take(j, '\\') || !take(j, 'u'))
                    return 0;
                int lo = unit(j);
                if (lo < 56320 || lo >= 57344)
                    return 0;
                c = 65536 + (c - 55296) * 1024 + lo - 56320;
            }
        } else if (c != '"' && c != '/' && c != '\\') {
            c = c == 'n' ? 10 : c == 'r' ? 13 : c == 't' ? 9 : c == 'b' ? 8 : c == 'f' ? 12 : -1;
            if (c < 0)
                return 0;
        }
        b->n += put_utf8(b->s + b->n, c);
    }
    if (!take(j, '"'))
        return 0;
    b->s[b->n] = 0;
    return b;
}
static int digits(Json *j)
{
    if (!digit(peek(j)))
        return 0;
    do {
        j->i++;
    } while (digit(peek(j)));
    return 1;
}
static MapData *table(Json *j, Word n)
{
    Word cap = 8;
    while (cap < n * 2)
        cap *= 2;
    MapData *t = alloc(j->q, sizeof(*t) + cap * MAP_ENTRY_BYTES);
    map_initialize(t, cap);
    return t;
}
static Item *lookup_item(Item *a, Bytes *key)
{
    if (!a->index)
        return NULL;
    int found = 0;
    Word *slot = map_slot(a->index, map_hash((Word)key, MAP_TEXT_KEY), (Word)key, MAP_TEXT_KEY, &found);
    return found ? (Item *)a->index->entries[*slot - 1].value : NULL;
}
static Item *jparse(Json *j, int depth)
{
    spaces(j);
    Word start = j->i;
    if (++j->count > 1048576) {
        jerror(j, 13, start);
        return NULL;
    }
    if (!j->remaining) {
        Word *block = alloc(j->q, sizeof(Item) * 64 + 8);
        *block = (Word)j->blocks;
        j->blocks = block;
        j->pool = (Item *)(block + 1);
        j->remaining = 64;
    }
    Item *a = &j->pool[--j->remaining];
    *a = (Item){.begin = start};
    int c = peek(j);
    if (c == '{' || c == '[') {
        if (depth >= 128) {
            jerror(j, 13, start);
            return NULL;
        }
        j->i++;
        a->kind = c == '{' ? J_OBJ : J_ARR;
        int close = c == '{' ? '}' : ']';
        spaces(j);
        Item **tail = &a->child;
        if (!take(j, close)) {
            do {
                spaces(j);
                Bytes *key = NULL;
                if (c == '{') {
                    key = jstring(j);
                    spaces(j);
                    if (!key || !take(j, ':'))
                        goto invalid;
                }
                Item *child = jparse(j, depth + 1);
                if (!child)
                    return NULL;
                child->key = key;
                *tail = child;
                tail = &child->next;
                a->count++;
                spaces(j);
            } while (take(j, ','));
            if (!take(j, close))
                goto invalid;
            if (c == '{') {
                a->index = table(j, a->count);
                for (Item *i = a->child; i; i = i->next) {
                    if (lookup_item(a, i->key)) {
                        jerror(j, 17, i->begin);
                        return NULL;
                    }
                    map_append_unique(
                        a->index, (MapEntry){map_hash((Word)i->key, MAP_TEXT_KEY), (Word)i->key, (Word)i});
                }
            }
        }
    } else if (c == '"') {
        a->kind = J_STR;
        a->text = jstring(j);
        if (!a->text)
            goto invalid;
    } else if (c == 'n' || c == 't' || c == 'f') {
        a->kind = c == 'n' ? J_NULL : J_BOOL;
        const char *s = c == 'n' ? "null" : c == 't' ? "true" : "false";
        while (*s)
            if (!take(j, *s++))
                goto invalid;
    } else {
        a->kind = J_NUM;
        take(j, '-');
        if (!take(j, '0') && !digits(j))
            goto invalid;
        if (take(j, '.') && !digits(j))
            goto invalid;
        if (take(j, 'e') || take(j, 'E')) {
            if (!take(j, '+'))
                take(j, '-');
            if (!digits(j))
                goto invalid;
        }
        if (j->i - start > 4096) {
            jerror(j, 13, start);
            return NULL;
        }
    }
    a->end = j->i;
    return a;
invalid:
    jerror(j, 17, j->i);
    return NULL;
}
static Item *parse_document(Json *j, Bytes *b)
{
    if (b->n > JSON_MAX) {
        jerror(j, 13, 0);
        return NULL;
    }
    j->s = b->s;
    j->n = b->n;
    j->i = 0;
    for (Word i = 0; i < b->n;) {
        Word at = i;
        if (utf8(b->s, b->n, &i) < 0) {
            jerror(j, 17, at);
            return NULL;
        }
    }
    Item *a = jparse(j, 0);
    spaces(j);
    if (j->i != j->n)
        jerror(j, 17, j->i);
    return j->q->status ? NULL : a;
}
static Word value(Json *j, Item *a)
{
    if (!a)
        return 0;
    Vector *v = vector(j->q, 3, 0);
    v->v[0] = a->kind;
    v->v[1] = a->count;
    v->v[2] = (Word)bytes(j->q, j->s + a->begin, a->end - a->begin);
    return (Word)v;
}
static int large_number(int tag) { return tag == 128 || tag == -128 || tag == W_QUAD; }
typedef struct __attribute__((packed)) {
    Word index, n;
    U8 s[];
} Field;
static const Schema *child_type(const Field *f) { return (const Schema *)(f->s + f->n); }
static Word convert(Json *j, Item *a, const Schema *t)
{
    NetRequest *q = j->q;
    int tag = t->tag;
    if (q->status)
        return 0;
    if (tag == JS_OPTION) {
        int present = a && a->kind != J_NULL;
        return option(q, present, present ? convert(j, a, t + 1) : 0);
    }
    if (!a)
        goto invalid;
    if (tag == JS_VALUE)
        return value(j, a);
    if (tag == JS_STR || tag == JS_CHAR) {
        if (a->kind != J_STR)
            goto invalid;
        if (tag == JS_CHAR) {
            WideRequest w = {.op = W_TEXT, .input = (char *)a->text->s, .length = a->text->n};
            q->wide(&w);
            if (w.status || w.used != 1)
                goto invalid;
        }
        return (Word)a->text;
    }
    if (tag == JS_BOOL && a->kind == J_BOOL)
        return j->s[a->begin] == 't';
    if (tag == JS_ENUM && a->kind == J_STR) {
        const Field *f = (const Field *)(t + 1);
        for (long long i = 0; i < t->count; i++, f = (const Field *)child_type(f))
            if (f->n == a->text->n && equal(f->s, a->text->s, f->n))
                return f->index;
    }
    if (tag == JS_ARRAY && a->kind == J_ARR) {
        const Word *shape = (const Word *)(t + 1);
        if (shape[2] != UINT64_MAX && shape[2] != a->count)
            goto invalid;
        const Schema *element = (const Schema *)(shape + 3 * shape[0]);
        Vector *v = vector(q, a->count, (Word)shape);
        Word k = 0;
        for (Item *p = a->child; p && !q->status; p = p->next, k++) {
            int old = j->pathlen;
            if (old < 240) {
                j->path[j->pathlen++] = '[';
                j->pathlen += decimal(j->path + j->pathlen, k);
                j->path[j->pathlen++] = ']';
            }
            v->v[k] = convert(j, p, element);
            j->pathlen = old;
        }
        return (Word)v;
    }
    if (tag == JS_MAP && a->kind == J_OBJ) {
        Vector *v = vector(q, 1, 0);
        MapData *map = table(j, a->count);
        v->v[0] = (Word)map;
        for (Item *p = a->child; p && !q->status; p = p->next)
            map_append_unique(
                map, (MapEntry){map_hash((Word)p->key, MAP_TEXT_KEY), (Word)p->key, convert(j, p, t + 1)});
        return (Word)v;
    }
    if (tag == JS_MODEL && a->kind == J_OBJ) {
        Vector *v = vector(q, t->count, 0);
        const U8 *end = (const U8 *)t + t->bytes;
        Word used = 0;
        for (const U8 *entry = (const U8 *)(t + 1); entry < end && !q->status;) {
            const Field *f = (const Field *)entry;
            const Schema *elem = child_type(f);
            Bytes *key = bytes(q, f->s, f->n);
            Item *p = lookup_item(a, key);
            used += !!p;
            int old = j->pathlen;
            if (old + f->n + 1 < 256) {
                j->path[j->pathlen++] = '.';
                copy(j->path + j->pathlen, f->s, f->n);
                j->pathlen += f->n;
            }
            v->v[f->index] = convert(j, p, elem);
            j->pathlen = old;
            entry = (const U8 *)elem + elem->bytes;
        }
        if (used != a->count)
            goto invalid;
        return (Word)v;
    }
    if (tag < JS_BOOL && a->kind == J_NUM) {
        WideRequest w = {
            .op = W_READ, .ty = tag, .input = (char *)j->s + a->begin, .length = a->end - a->begin};
        q->wide(&w);
        if (w.status || w.used != w.length)
            goto invalid;
        if (large_number(tag)) {
            WideBits *p = alloc(q, 16);
            *p = w.out;
            return (Word)p;
        }
        return w.out.lo;
    }
invalid:
    jerror(j, 17, a ? a->begin : 0);
    return 0;
}
static void emit(Json *j, const void *s, Word n)
{
    if (j->q->status)
        return;
    Word used = j->out ? j->out->n : 0;
    if (n > JSON_MAX - used) {
        jerror(j, 13, 0);
        return;
    }
    if (!j->out || used + n > j->cap) {
        Word cap = j->cap ? j->cap : 128;
        while (cap < used + n)
            cap *= 2;
        Bytes *b = buffer(j->q, cap);
        if (used)
            copy(b->s, j->out->s, used);
        j->out = b;
        j->cap = cap;
    }
    copy(j->out->s + used, s, n);
    j->out->n = used + n;
    j->out->s[used + n] = 0;
}
static void token(Json *j, const char *s) { emit(j, s, length(s)); }
static void quote(Json *j, const U8 *s, Word n)
{
    token(j, "\"");
    Word start = 0;
    for (Word i = 0; i < n; i++) {
        int c = s[i];
        if (c >= 32 && c != '"' && c != '\\')
            continue;
        emit(j, s + start, i - start);
        start = i + 1;
        const char *escape = c == '"'    ? "\\\""
                             : c == '\\' ? "\\\\"
                             : c == 8    ? "\\b"
                             : c == 9    ? "\\t"
                             : c == 10   ? "\\n"
                             : c == 12   ? "\\f"
                             : c == 13   ? "\\r"
                                         : 0;
        if (escape)
            token(j, escape);
        else {
            char code[] = {'\\', 'u', '0', '0', hex_digit(c >> 4), hex_digit(c)};
            emit(j, code, 6);
        }
    }
    emit(j, s + start, n - start);
    token(j, "\"");
}
static void newline(Json *j, Word depth)
{
    if (!j->indent)
        return;
    token(j, "\n");
    for (Word k = 0; k < depth; k++)
        emit(j, "        ", j->indent);
}
static void before(Json *j, int comma, int depth)
{
    if (comma)
        token(j, ",");
    newline(j, depth + 1);
}
static void property(Json *j, const U8 *s, Word n)
{
    quote(j, s, n);
    token(j, j->indent ? ": " : ":");
}
static void render(Json *j, Item *a, int depth)
{
    if (!a || j->q->status)
        return;
    if (a->kind == J_STR) {
        quote(j, a->text->s, a->text->n);
        return;
    }
    if (a->kind < J_STR) {
        emit(j, j->s + a->begin, a->end - a->begin);
        return;
    }
    if (depth >= 128) {
        jerror(j, 13, a->begin);
        return;
    }
    token(j, a->kind == J_OBJ ? "{" : "[");
    for (Item *p = a->child; p && !j->q->status; p = p->next) {
        before(j, p != a->child, depth);
        if (p->key)
            property(j, p->key->s, p->key->n);
        render(j, p, depth + 1);
    }
    if (a->count)
        newline(j, depth);
    token(j, a->kind == J_OBJ ? "}" : "]");
}
static int key_before(MapEntry *a, MapEntry *b)
{
    Bytes *x = (Bytes *)a->key, *y = (Bytes *)b->key;
    for (Word i = 0; i < x->n && i < y->n; i++)
        if (x->s[i] != y->s[i])
            return x->s[i] < y->s[i];
    return x->n < y->n;
}
static void sort_entries(MapEntry **a, MapEntry **tmp, Word n)
{
    if (n < 2)
        return;
    Word m = n / 2, i = 0, k = m;
    sort_entries(a, tmp, m);
    sort_entries(a + m, tmp, n - m);
    for (Word l = 0; l < n; l++)
        tmp[l] = k == n || (i < m && key_before(a[i], a[k])) ? a[i++] : a[k++];
    copy(a, tmp, n * sizeof(*a));
}
static void format_json(Json *j, Word x, const Schema *t, int depth)
{
    NetRequest *q = j->q;
    int tag = t->tag;
    if (q->status)
        return;
    Vector *v = (Vector *)x;
    if (tag == JS_VALUE) {
        Bytes *raw = (Bytes *)v->v[2];
        if (!raw || !raw->n) {
            token(j, "null");
            return;
        }
        Item *item = parse_document(j, raw);
        render(j, item, depth);
        return;
    }
    if (tag == JS_OPTION) {
        if (!v->v[0])
            token(j, "null");
        else
            format_json(j, v->v[1], t + 1, depth);
        return;
    }
    if (++j->count > 1048576) {
        jerror(j, 13, 0);
        return;
    }
    if (tag == JS_BOOL) {
        token(j, x ? "true" : "false");
        return;
    }
    if (tag == JS_CHAR || tag == JS_STR) {
        Bytes *s = (Bytes *)x;
        quote(j, s->s, s->n);
        return;
    }
    if (tag == JS_ENUM) {
        const Field *f = (const Field *)(t + 1);
        for (long long i = 0; i < t->count; i++, f = (const Field *)child_type(f))
            if (f->index == x) {
                quote(j, f->s, f->n);
                return;
            }
        jerror(j, 17, 0);
        return;
    }
    if (tag < JS_BOOL) {
        char s[160];
        WideRequest w = {.op = W_FORMAT, .ty = tag, .buffer = s, .aux = tag >= 1000 ? -1 : 0};
        w.a = large_number(tag) ? *(WideBits *)x : (WideBits){x, 0};
        q->wide(&w);
        int k = s[0] == '-';
        if (w.status || !digit(s[k])) {
            jerror(j, 17, 0);
            return;
        }
        Word n = w.out.lo;
        if (tag >= 1000) {
            Word end = 0;
            while (end < n && s[end] != 'e')
                end++;
            if (end >= 2 && s[end - 1] == '0' && s[end - 2] == '.') {
                emit(j, s, end - 2);
                emit(j, s + end, n - end);
                return;
            }
        }
        emit(j, s, n);
        return;
    }
    if (depth >= 128) {
        jerror(j, 13, 0);
        return;
    }
    Word count = 0;
    token(j, tag == JS_ARRAY ? "[" : "{");
    if (tag == JS_ARRAY) {
        const Word *shape = (const Word *)(t + 1);
        const Schema *elem = (const Schema *)(shape + 3 * shape[0]);
        for (Word i = 0; i < v->n && !q->status; i++) {
            before(j, count++, depth);
            format_json(j, v->v[i], elem, depth + 1);
        }
    } else if (tag == JS_MODEL) {
        for (const U8 *entry = (const U8 *)(t + 1); entry < (const U8 *)t + t->bytes && !q->status;) {
            const Field *f = (const Field *)entry;
            const Schema *elem = child_type(f);
            before(j, count++, depth);
            property(j, f->s, f->n);
            format_json(j, v->v[f->index], elem, depth + 1);
            entry = (const U8 *)elem + elem->bytes;
        }
    } else if (tag == JS_MAP && v->v[0]) {
        MapData *map = (MapData *)v->v[0];
        if (map->length > 1048576) {
            jerror(j, 13, 0);
            return;
        }
        if (map->length) {
            MapEntry **a = alloc(q, map->length * 16);
            Word k = 0;
            for (Word i = 0; i < map->used; i++)
                if (map->entries[i].hash)
                    a[k++] = map->entries + i;
            sort_entries(a, a + k, k);
            for (Word i = 0; i < k && !q->status; i++) {
                Bytes *key = (Bytes *)a[i]->key;
                before(j, count++, depth);
                property(j, key->s, key->n);
                format_json(j, a[i]->value, t + 1, depth + 1);
            }
        }
    }
    if (count)
        newline(j, depth);
    token(j, tag == JS_ARRAY ? "]" : "}");
}
static Bytes *json_encode(NetRequest *q, Word x, Word indent)
{
    Json j = {.q = q, .path = "$", .pathlen = 1, .indent = indent};
    if (indent > 8)
        jerror(&j, 17, 0);
    else
        format_json(&j, x, q->schema, 0);
    return j.out;
}
static void json_operation(NetRequest *q)
{
    q->domain = 0;
    Json j = {.q = q, .path = "$", .pathlen = 1};
    if (q->op == NET_JSON_FORMAT || q->op == NET_JSON_WRITE) {
        int k = q->op == NET_JSON_WRITE;
        q->result = (Word)json_encode(q, q->arg[k], q->arg[k + 1]);
        return;
    }
    if (q->op == NET_JSON_READ && (q->mask & 4) && (!q->arg[2] || q->arg[2] > JSON_MAX)) {
        jerror(&j, 13, 0);
        return;
    }
    Bytes *text = (Bytes *)q->arg[0];
    if (q->op == NET_JSON_READ && text->n >= 3 && equal(text->s, "\xef\xbb\xbf", 3))
        text = bytes(q, text->s + 3, text->n - 3);
    if (q->method) {
        Vector *self = (Vector *)text;
        text = (Bytes *)self->v[2];
        if (!text || !text->n)
            text = str(q, "null");
    }
    Item *a = parse_document(&j, text);
    if (!a)
        return;
    switch (q->method) {
    case JV_NONE:
    case JV_READ:
        q->result = convert(&j, a, q->schema);
        return;
    case JV_KIND_LENGTH:
        if (a->kind == J_ARR || a->kind == J_OBJ) {
            q->result = a->count;
            return;
        }
        break;
    case JV_KEYS:
        if (a->kind == J_OBJ) {
            Vector *v = vector(q, a->count, q->shape);
            Word i = 0;
            for (Item *p = a->child; p; p = p->next)
                v->v[i++] = (Word)p->key;
            q->result = (Word)v;
            return;
        }
        break;
    case JV_CONTAINS:
    case JV_KEY:
        if (a->kind == J_OBJ) {
            Item *p = lookup_item(a, (Bytes *)q->arg[1]);
            q->result = q->method == JV_CONTAINS ? (Word) !!p : option(q, p != NULL, value(&j, p));
            return;
        }
        break;
    case JV_INDEX:
        if (a->kind == J_ARR) {
            int64_t index = q->arg[1];
            if (index < 0)
                index += a->count;
            Item *p = index < 0 ? NULL : a->child;
            while (p && index-- > 0)
                p = p->next;
            q->result = option(q, p != NULL, value(&j, p));
            return;
        }
        break;
    }
    jerror(&j, 17, 0);
}

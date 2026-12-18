#include "../time/time_runtime.h"
#include "file.inc"
static unsigned crc32_bytes(const U8 *s, Word n) {
    unsigned crc = ~0u;
    while (n--) {
        crc ^= *s++;
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1));
    }
    return ~crc;
}
typedef struct {
    NetRequest *q;
    U8 *data;
    Word pos, limit, units, memory;
    int decode, build;
} Binary;
static int span(Binary *b, void *p, Word n) {
    if (b->q->status)
        return 0;
    if (n > b->limit - b->pos) {
        b->q->status = b->decode ? 17 : 13;
        return 0;
    }
    if (b->decode)
        copy(p, b->data + b->pos, n);
    else if (b->data)
        copy(b->data + b->pos, p, n);
    b->pos += n;
    return 1;
}
static Word scalar(Binary *b, Word value, Word n) {
    if (b->decode)
        value = 0;
    return span(b, &value, n) ? value : 0;
}
static int qyb_tag(int tag) {
    switch (tag) {
    case JS_BOOL:
        return 1;
    case JS_CHAR:
        return 2;
    case JS_STR:
        return 3;
    case JS_ARRAY:
        return 0x30;
    case JS_OPTION:
        return 0x31;
    case JS_MODEL:
    case JS_DATE:
    case JS_TABLE:
        return 0x32;
    case JS_ENUM:
        return 0x33;
    case W_HALF:
        return 0x20;
    case W_FLOAT:
        return 0x21;
    case W_DOUBLE:
        return 0x22;
    case W_QUAD:
        return 0x23;
    case NM_C32: return 0x26;
    case NM_C256: return 0x27;
    case NM_C64:
        return 0x24;
    case NM_C128:
        return 0x25;
    default: {
        int width = tag < 0 ? -tag : tag;
        return (tag < 0 ? 0x10 : 0x18) + (width == 8    ? 0
                                          : width == 16 ? 1
                                          : width == 32 ? 2
                                          : width == 64 ? 3
                                                        : 4);
    }
    }
}
static const Schema *array_child(const Schema *t) {
    const Word *shape = (const Word *)(t + 1);
    return (const Schema *)(shape + 3 * shape[0]);
}
static void descriptor(Binary *b, const Schema *t) {
    int tag = t->tag;
    scalar(b, qyb_tag(tag), 1);
    if (tag == JS_OPTION)
        descriptor(b, t + 1);
    else if (tag == JS_ARRAY)
        descriptor(b, array_child(t));
    else if (tag == JS_ENUM || tag == JS_MODEL || tag == JS_DATE || tag == JS_TABLE) {
        scalar(b, t->count, 2);
        const Field *f = (const Field *)(t + 1);
        for (int i = 0; i < t->count && !b->q->status; i++) {
            if (f->n > 65535) {
                b->q->status = 13;
                return;
            }
            scalar(b, f->n, 2);
            span(b, (void *)f->s, f->n);
            const Schema *c = child_type(f);
            if (tag == JS_ENUM)
                scalar(b, f->index, 4);
            else
                descriptor(b, c);
            f = (const Field *)((const U8 *)c + (tag == JS_ENUM ? 0 : c->bytes));
        }
    }
}
static int charge(Binary *b, Word count, Word bytes) {
    if (count > 1000000 - b->units || bytes > 134217728 - b->memory) {
        b->q->status = 13;
        return 0;
    }
    b->units += count;
    b->memory += bytes;
    return 1;
}
static void binary_model_check(NetRequest *q, Vector *v, int tag) {
    if (tag == JS_TABLE) {
        Vector *h = (Vector *)v->v[0], *rows = (Vector *)v->v[1];
        Word width = h->n;
        for (Word i = 0; i < rows->n; i++) {
            Word n = ((Vector *)rows->v[i])->n;
            if (!i && !width)
                width = n;
            if (n != width) {
                q->status = 17;
                return;
            }
        }
    } else if (tag == JS_DATE) {
        TimeRequest r = {.op = T_TO_TIMESTAMP};
        copy(&r.date, v->v, 40);
        if (v->v[5])
            r.date.second = *(WideBits *)v->v[5];
        r.date.offset_minutes = v->v[6];
        WideRequest w = {.op = W_TIME, .input = (const char *)&r};
        q->wide(&w);
        if (r.status)
            q->status = 17;
    }
}
/* Only walk the compiler's schema. The first pass checks all reads and
 * accounts for allocations without creating language objects. */
static Word walk_value(Binary *b, const Schema *t, Word x) {
    NetRequest *q = b->q;
    int tag = t->tag;
    if (q->status)
        return 0;
    int materialize = b->decode && b->build;
    Vector *v = (Vector *)x;
    if (tag == JS_BOOL) {
        Word value = scalar(b, x, 1);
        if (value > 1)
            q->status = 17;
        return value;
    }
    if (tag == JS_OPTION) {
        Word present = scalar(b, !b->decode && v && v->v[0], 1);
        if (present > 1) {
            q->status = 17;
            return 0;
        }
        if (!charge(b, 1, 64))
            return 0;
        Word item = present ? walk_value(b, t + 1, b->decode ? 0 : v->v[1]) : 0;
        return materialize ? option(q, present, item) : 0;
    }
    if (tag == JS_ARRAY) {
        const Word *shape = (const Word *)(t + 1);
        const Schema *c = array_child(t);
        Word n = scalar(b, b->decode ? 0 : v->n, 4);
        if (shape[2] != UINT64_MAX && shape[2] != n) {
            q->status = 17;
            return 0;
        }
        if (!charge(b, c->tag == 8 ? 0 : n, 40 + n * 8))
            return 0;
        if (materialize)
            v = vector(q, n, (Word)shape);
        for (Word i = 0; i < n && !q->status; i++) {
            Word val = walk_value(b, c, b->decode ? 0 : v->v[i]);
            if (materialize)
                v->v[i] = val;
        }
        return (Word)v;
    }
    if (tag == JS_MODEL || tag == JS_DATE || tag == JS_TABLE) {
        if (!charge(b, t->count, 40 + t->count * 8))
            return 0;
        if (materialize)
            v = vector(q, t->count, 0);
        const Field *f = (const Field *)(t + 1);
        for (int i = 0; i < t->count && !q->status; i++) {
            const Schema *c = child_type(f);
            Word val = walk_value(b, c, b->decode ? 0 : v->v[f->index]);
            if (materialize)
                v->v[f->index] = val;
            f = (const Field *)((const U8 *)c + c->bytes);
        }
        if (!q->status && (materialize || !b->decode))
            binary_model_check(q, v, tag);
        return (Word)v;
    }
    if (tag == JS_ENUM) {
        Word val = (int64_t)(int32_t)scalar(b, x, 4);
        const Field *f = (const Field *)(t + 1);
        for (int i = 0; i < t->count; i++, f = (const Field *)child_type(f))
            if (f->index == val)
                return val;
        q->status = 17;
        return 0;
    }
    if (tag == JS_STR || tag == JS_CHAR) {
        Bytes *s = (Bytes *)x;
        Word n = scalar(b, b->decode ? 0 : s->n, 4);
        if (n > b->limit - b->pos) {
            q->status = b->decode ? 17 : 13;
            return 0;
        }
        if (!charge(b, 0, n + 9))
            return 0;
        if (!b->decode) {
            span(b, s->s, n);
            return 0;
        }
        U8 *p = b->data + b->pos;
        if (!valid_utf8(p, n)) {
            q->status = 17;
            return 0;
        }
        if (tag == JS_CHAR) {
            WideRequest w = {.op = W_TEXT, .input = (char *)p, .length = n};
            q->wide(&w);
            if (w.status || w.used != 1) {
                q->status = 17;
                return 0;
            }
        }
        b->pos += n;
        return materialize ? (Word)bytes(q, p, n) : 0;
    }
    if (tag == NM_C256) {
        if (!charge(b,0,32)) return 0;
        WideBits pair[2] = {0};
        if (!b->decode && x) {
            pair[0]=((WideBits*)x)[0];
            pair[1]=((WideBits*)x)[1];
        }
        span(b,pair,32);
        if (!materialize) return 0;
        WideBits *p=alloc(q,32);
        p[0]=pair[0]; p[1]=pair[1];
        return (Word)p;
    }
    if (large_number(tag) || complex_number(tag)) {
        if (!charge(b, 0, 16))
            return 0;
        WideBits bits = {0};
        if (!b->decode && x)
            bits = *(WideBits *)x;
        if (tag == NM_C32) {
            for (int i=0;i<2;i++) {
                WideRequest w={.op=W_CONVERT,.from=W_DOUBLE,.ty=W_HALF};
                w.a.lo=i?bits.hi:bits.lo;
                q->wide(&w);
                span(b,&w.out.lo,2);
                w.a=w.out; w.from=W_HALF; w.ty=W_DOUBLE;
                q->wide(&w);
                if(i) bits.hi=w.out.lo; else bits.lo=w.out.lo;
            }
        } else if (tag == NM_C64) {
            union {
                double d;
                Word u;
            } pair[2] = {{.u = bits.lo}, {.u = bits.hi}};
            for (int i = 0; i < 2; i++) {
                float f = (float)pair[i].d;
                span(b, &f, 4);
                pair[i].d = f;
            }
            bits.lo = pair[0].u;
            bits.hi = pair[1].u;
        } else
            span(b, &bits, 16);
        if (materialize) {
            WideBits *p = alloc(q, 16);
            *p = bits;
            return (Word)p;
        }
        return 0;
    }
    int width = tag < 0 ? -tag : tag > 1000 ? tag - 1000 : tag;
    Word val = scalar(b, x, width / 8);
    if (tag < 0 && width < 64)
        val = (Word)((int64_t)(val << (64 - width)) >> (64 - width));
    return val;
}
static Bytes *qyb_encode(NetRequest *q, Word limit, Word x) {
    Binary b = {.q = q, .limit = limit};
    descriptor(&b, q->schema);
    Word size = b.pos;
    if (q->status || size > 65536 || size + 20 > limit) {
        q->status = 13;
        return 0;
    }
    b.pos += 20;
    walk_value(&b, q->schema, x);
    if (q->status)
        return 0;
    Bytes *out = buffer(q, b.pos);
    out->n = b.pos;
    b = (Binary){.q = q, .data = out->s, .limit = out->n};
    scalar(&b, 0x100425951ULL, 8);
    scalar(&b, size, 4);
    scalar(&b, out->n - size - 20, 4);
    b.pos = 20;
    descriptor(&b, q->schema);
    walk_value(&b, q->schema, x);
    unsigned crc = crc32_bytes(out->s + 20, out->n - 20);
    copy(out->s + 16, &crc, 4);
    return out;
}
static void qyb_failure(NetRequest *q, int code, Word offset) {
    const char *prefix = code == 12 ? (q->jp ? "未対応の形式です。バイト位置 " : "Unsupported format at byte ")
                                    : (q->jp ? "データまたは型が不正です。バイト位置 " : "Invalid data or type at byte ");
    char msg[128];
    Word n = length(prefix);
    copy(msg, prefix, n);
    n += decimal(msg + n, offset);
    q->message = bytes(q, msg, n);
    q->status = code;
}
static void qyb_decode(NetRequest *q, Bytes *src) {
    if (src->n < 20 || !equal(src->s, "QYB\0", 4)) {
        qyb_failure(q, 17, src->n < 20 ? src->n : 0);
        return;
    }
    unsigned hdr[4];
    copy(hdr, src->s + 4, 16);
    if (hdr[0] != 1) {
        qyb_failure(q, 12, 4);
        return;
    }
    if (!hdr[1] || hdr[1] > 65536 || 20ULL + hdr[1] + hdr[2] != src->n ||
        hdr[3] != crc32_bytes(src->s + 20, src->n - 20)) {
        qyb_failure(q, 17, (!hdr[1] || hdr[1] > 65536) ? 8 : 20ULL + hdr[1] + hdr[2] != src->n ? 12 : 16);
        return;
    }
    Binary desc = {.q = q, .limit = hdr[1], .data = alloc(q, hdr[1])};
    descriptor(&desc, q->schema);
    if (q->status || desc.pos != hdr[1] || !equal(desc.data, src->s + 20, hdr[1])) {
        qyb_failure(q, 17, 20);
        return;
    }
    for (int i = 0; i < 2 && !q->status; i++) {
        Binary b = {.q = q, .pos = 20 + hdr[1], .data = src->s, .limit = src->n, .decode = 1, .build = i};
        Word value = walk_value(&b, q->schema, 0);
        if (!q->status && b.pos != b.limit)
            q->status = 17;
        if (q->status == 17)
            qyb_failure(q, 17, b.pos);
        if (!q->status && i)
            q->result = value;
    }
}
#include "../gzip/runtime.inc"
static void binary_run(NetRequest *q) {
    q->domain = 0;
    Word limit = q->mask & 4 ? q->arg[2] : JSON_MAX;
    Bytes *data = 0;
    if (!limit || limit > JSON_MAX)
        q->status = 13;
    else if (q->op >= NET_GZ_COMPRESS)
        gzip_run(q, limit);
    else if (q->op == NET_BIN_READ || q->op == NET_BIN_DECODE) {
        if (q->op == NET_BIN_READ)
            data = binary_file(q, 0, limit);
        else if (((Vector *)q->arg[0])->n > limit)
            q->status = 13;
        else
            data = packed(q, (Vector *)q->arg[0]);
        if (!q->status && data)
            qyb_decode(q, data);
        if (q->status && q->message)
            return;
    } else {
        int file = q->op == NET_BIN_WRITE;
        data = qyb_encode(q, limit, q->arg[file]);
        if (!q->status && data) {
            if (file) {
                binary_file(q, data, limit);
                q->result = data->n;
            } else
                q->result = (Word)unpack(q, data->s, data->n);
        }
    }
    if (q->status == 17 && q->op >= NET_GZ_COMPRESS) {
        q->message = str(q, q->jp ? "gzip データが不正です" : "Invalid gzip stream");
        return;
    }
    if (q->status)
        q->message =
            str(q, q->status == 13   ? (q->jp ? "バイト数の上限を超えました" : "Byte limit exceeded")
                   : q->status == 17 ? (q->jp ? "バイナリの形式または型が一致しません"
                                              : "Invalid binary data or type mismatch")
                   : q->status == 12 ? (q->jp ? "対応していないバイナリ形式です" : "Unsupported binary format")
                                     : (q->jp ? "ファイルを処理できません" : "File operation failed"));
}

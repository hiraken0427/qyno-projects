/* RFC 1951. Bits within bytes are consumed low first. Canonical codes
 * themselves are transmitted most significant bit first. */
static const unsigned short lengths[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                           31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const unsigned short distances[30] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                             33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                             1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static int len_bits(int k) { return k < 8 || k == 28 ? 0 : k / 4 - 1; }
static int dist_bits(int k) { return k < 4 ? 0 : k / 2 - 1; }
typedef struct {
    const U8 *in;
    U8 *out;
    Word bit, end, n, limit;
    int error;
} Inflate;
static unsigned get_bits(Inflate *r, int count) {
    if (r->error)
        return 0;
    if (r->bit + count > r->end) {
        r->error = 17;
        return 0;
    }
    unsigned v = 0;
    for (int i = 0; i < count; i++, r->bit++)
        v |= ((r->in[r->bit >> 3] >> (r->bit & 7)) & 1) << i;
    return v;
}
typedef struct {
    unsigned short count[16], symbols[288];
} CodeTree;
static int tree(CodeTree *t, U8 *s, int n, int kind) {
    unsigned next[16] = {0};
    for (int i = 0; i < 16; i++)
        t->count[i] = 0;
    for (int i = 0; i < n; i++)
        t->count[s[i]]++;
    int free_codes = 1;
    for (int i = 1; i <= 15; i++) {
        free_codes = 2 * free_codes - t->count[i];
        if (free_codes < 0)
            return 0;
        if (i > 1)
            next[i] = next[i - 1] + t->count[i - 1];
    }
    if (free_codes && !(kind && t->count[1] == 1 && t->count[0] == n - 1) && !(kind == 2 && t->count[0] == n))
        return 0;
    for (int i = 0; i < n; i++)
        if (s[i])
            t->symbols[next[s[i]]++] = i;
    return 1;
}
static int symbol(Inflate *r, const CodeTree *t) {
    unsigned value = 0, first = 0, index = 0;
    for (int bits = 1; bits <= 15; bits++) {
        value = (value << 1) | get_bits(r, 1);
        unsigned count = t->count[bits];
        if (value - first < count)
            return t->symbols[index + value - first];
        index += count;
        first = (first + count) << 1;
    }
    r->error = 17;
    return 0;
}
static int load_trees(Inflate *r, int type, CodeTree *lit, CodeTree *dist) {
    U8 codes[320];
    if (type == 1) {
        for (int i = 0; i < 288; i++)
            codes[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        for (int i = 288; i < 320; i++)
            codes[i] = 5;
        return tree(lit, codes, 288, 1) && tree(dist, codes + 288, 32, 2);
    }
    static const U8 order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    int nl = get_bits(r, 5) + 257;
    int nd = get_bits(r, 5) + 1;
    int nc = get_bits(r, 4) + 4;
    if (nl > 286 || nd > 30)
        return 0;
    U8 widths[19] = {0};
    CodeTree parent;
    for (int i = 0; i < nc; i++)
        widths[order[i]] = get_bits(r, 3);
    if (!tree(&parent, widths, 19, 0))
        return 0;
    for (int i = 0; i < nl + nd;) {
        int code = symbol(r, &parent);
        if (r->error)
            return 0;
        if (code <= 15) {
            codes[i++] = code;
            continue;
        }
        if (code == 16 && !i)
            return 0;
        U8 length = code == 16 ? codes[i - 1] : 0;
        int repeat = code == 16 ? 3 + get_bits(r, 2) : code == 17 ? 3 + get_bits(r, 3) : 11 + get_bits(r, 7);
        if (repeat > nl + nd - i)
            return 0;
        while (repeat--)
            codes[i++] = length;
    }
    return codes[256] && tree(lit, codes, nl, 1) && tree(dist, codes + nl, nd, 2);
}
static int inflate_stream(Inflate *r) {
    int last = 0;
    while (!last && !r->error) {
        last = get_bits(r, 1);
        int type = get_bits(r, 2);
        if (type == 3 || r->error)
            return 17;
        if (!type) {
            r->bit = (r->bit + 7) & ~7ULL;
            unsigned n = get_bits(r, 16);
            if (get_bits(r, 16) != (n ^ 65535) || r->bit + 8 * n > r->end)
                return 17;
            if (n > r->limit - r->n)
                return 13;
            if (r->out)
                copy(r->out + r->n, r->in + r->bit / 8, n);
            r->bit += 8 * n;
            r->n += n;
            continue;
        }
        CodeTree lit, dist;
        if (!load_trees(r, type, &lit, &dist))
            return 17;
        for (;;) {
            int code = symbol(r, &lit);
            if (r->error || code > 285)
                return 17;
            if (code == 256)
                break;
            if (code < 256) {
                if (r->n >= r->limit)
                    return 13;
                if (r->out)
                    r->out[r->n] = code;
                r->n++;
                continue;
            }
            int k = code - 257;
            Word n = lengths[k] + get_bits(r, len_bits(k));
            k = symbol(r, &dist);
            if (k > 29)
                return 17;
            Word back = distances[k] + get_bits(r, dist_bits(k));
            if (r->error || back > r->n)
                return 17;
            if (n > r->limit - r->n)
                return 13;
            if (r->out)
                for (Word j = 0; j < n; j++)
                    r->out[r->n + j] = r->out[r->n + j - back];
            r->n += n;
        }
    }
    return r->error || ((r->bit + 7) & ~7ULL) != r->end ? 17 : 0;
}
static Bytes *gunzip(NetRequest *q, Bytes *b, Word limit) {
    const U8 *s = b->s;
    if (b->n < 20 || s[0] != 31 || s[1] != 139 || (s[3] & 224))
        goto bad;
    if (s[2] != 8) {
        q->status = 12;
        return 0;
    }
    Word end = b->n - 8, pos = 10;
    if (s[3] & 4)
        pos += 2 + s[10] + 256 * s[11];
    for (int flag = 8; flag <= 16; flag *= 2)
        if (s[3] & flag) {
            while (pos < end && pos <= 65536 && s[pos])
                pos++;
            if (pos >= end)
                goto bad;
            pos++;
        }
    if (pos + ((s[3] & 2) ? 2 : 0) > 65536) {
        q->status = 13;
        return 0;
    }
    if (s[3] & 2) {
        if (pos + 2 > end || (crc32_bytes(s, pos) & 65535u) != (unsigned)(s[pos] + 256 * s[pos + 1]))
            goto bad;
        pos += 2;
    }
    if (pos >= end)
        goto bad;
    unsigned crc, size;
    copy(&crc, s + end, 4);
    copy(&size, s + end + 4, 4);
    Inflate r = {.in = s, .bit = pos * 8, .end = end * 8, .limit = limit};
    q->status = inflate_stream(&r);
    if (q->status)
        return 0;
    if (size != r.n)
        goto bad;
    Bytes *out = buffer(q, r.n);
    out->n = r.n;
    r.out = out->s;
    r.limit = r.n;
    r.n = 0;
    r.bit = pos * 8;
    if (inflate_stream(&r) || crc32_bytes(out->s, r.n) != crc)
        goto bad;
    return out;
bad:
    q->status = 17;
    return 0;
}

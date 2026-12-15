/* Fixed-code LZ77 with bounded chain search. If a block expands, rewind
 * its bits and emit a stored block. The window crosses block boundaries. */
typedef struct {
    U8 *data;
    Word bit, capacity;
} BitWriter;
static void put_bits(BitWriter *w, unsigned x, unsigned n) {
    for (unsigned i = 0; i < n; i++, w->bit++) {
        Word off = w->bit / 8;
        int bit = w->bit % 8;
        if (off < w->capacity) {
            if (!bit)
                w->data[off] = 0;
            w->data[off] = (w->data[off] & ~(1 << bit)) | (((x >> i) & 1) << bit);
        }
    }
}
static void put_code(BitWriter *w, unsigned code, int n) {
    unsigned x = 0;
    for (int i = 0; i < n; i++) {
        x = 2 * x + (code & 1);
        code >>= 1;
    }
    put_bits(w, x, n);
}
static void put_literal(BitWriter *w, int code) {
    if (code < 144)
        put_code(w, 48 + code, 8);
    else if (code < 256)
        put_code(w, 400 + code - 144, 9);
    else if (code < 280)
        put_code(w, code - 256, 7);
    else
        put_code(w, 192 + code - 280, 8);
}
static unsigned remember(unsigned *chain, const U8 *s, unsigned pos) {
    unsigned hash = ((s[pos] * 251 + s[pos + 1]) * 251 + s[pos + 2]) & 32767;
    unsigned prev = chain[hash];
    chain[32768 + (pos & 32767)] = prev;
    chain[hash] = pos + 1;
    return prev;
}
static void matches_block(BitWriter *w, unsigned *chain, const U8 *s, unsigned start, unsigned end, int level) {
    for (unsigned i = start; i < end;) {
        unsigned best = 2, distance = 0;
        if (end - i >= 3) {
            unsigned at = remember(chain, s, i), attempts = 2u << level;
            unsigned max = end - i > 258 ? 258 : end - i;
            while (at && attempts--) {
                unsigned j = at - 1;
                if (j >= i || i - j > 32768)
                    break;
                if (s[j + best] == s[i + best]) {
                    unsigned k = 0;
                    while (k < max && s[j + k] == s[i + k])
                        k++;
                    if (k > best) {
                        best = k;
                        distance = i - j;
                        if (best == max)
                            break;
                    }
                }
                at = chain[32768 + (j & 32767)];
            }
        }
        if (best < 3) {
            put_literal(w, s[i++]);
            continue;
        }
        int k = 28;
        while (lengths[k] > best)
            k--;
        put_literal(w, 257 + k);
        put_bits(w, best - lengths[k], len_bits(k));
        k = 29;
        while (distances[k] > distance)
            k--;
        put_code(w, k, 5);
        put_bits(w, distance - distances[k], dist_bits(k));
        for (unsigned j = i + 1; j < i + best && j + 2 < end; j++)
            remember(chain, s, j);
        i += best;
    }
    put_literal(w, 256);
}
static Bytes *gzip_pack(NetRequest *q, Bytes *b, Word level, Word limit) {
    if (level > 9 || limit < 20) {
        q->status = 13;
        return 0;
    }
    Word cap = b->n + 23 + 5 * (b->n / 65535);
    if (cap > limit)
        cap = limit;
    Bytes *out = buffer(q, cap);
    static const U8 header[] = {31, 139, 8, 0, 0, 0, 0, 0, 0, 255};
    copy(out->s, header, 10);
    BitWriter w = {out->s, 80, cap - 8};
    unsigned *chain = 0;
    if (level) {
        chain = alloc(q, 65536 * sizeof(unsigned));
        for (int i = 0; i < 32768; i++)
            chain[i] = 0;
    }
    Word start = 0;
    do {
        Word end = start + 65535;
        if (end > b->n)
            end = b->n;
        int last = end == b->n;
        Word saved = w.bit, n = end - start;
        if (level) {
            put_bits(&w, last | 2, 3);
            matches_block(&w, chain, b->s, start, end, level);
        }
        if (!level || w.bit >= ((saved + 10) & ~7ULL) + 32 + 8 * n) {
            w.bit = saved;
            put_bits(&w, last, 3);
            put_bits(&w, 0, (-w.bit) & 7);
            put_bits(&w, n, 16);
            put_bits(&w, n ^ 65535, 16);
            if (w.bit / 8 + n > w.capacity) {
                q->status = 13;
                return 0;
            }
            copy(out->s + w.bit / 8, b->s + start, n);
            w.bit += 8 * n;
        }
        if (w.bit > 8 * w.capacity) {
            q->status = 13;
            return 0;
        }
        start = end;
    } while (start < b->n);
    put_bits(&w, 0, (-w.bit) & 7);
    Word offset = w.bit / 8;
    unsigned crc = crc32_bytes(b->s, b->n);
    copy(out->s + offset, &crc, 4);
    copy(out->s + offset + 4, &b->n, 4);
    out->n = offset + 8;
    return out;
}

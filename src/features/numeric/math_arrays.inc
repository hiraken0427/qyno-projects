/* QYNO arrays have a managed descriptor and a separately managed data block.
 * Keep all allocations reachable during construction, including partial rows. */
typedef uint64_t Word;
typedef struct {
    Word n, capacity, limit;
    Word *data;
    Word refs;
} Samples;
static void *nm_alloc(MathRequest *r, Word n)
{
    if (!n)
        return 0;
    /* Managed blocks start at an 8-byte boundary. Q work arrays need 16. */
    Word p = (Word)r->allocate(r, n + 8);
    return (void *)((p + 15) & ~(Word)15);
}
static Samples *nm_new(MathRequest *r, int n)
{
    Samples *a = nm_alloc(r, sizeof(*a));
    a->n = a->capacity = n;
    a->limit = r->shape;
    a->refs = 0;
    a->data = nm_alloc(r, (Word)n * 8);
    return a;
}
static Word nm_box(MathRequest *r, WideBits v, int t)
{
    if (t == NM_C256) {
        WideBits *box = nm_alloc(r, 32);
        box[0] = v;
        box[1] = r->imaginary;
        return (Word)box;
    }
    if (width(t) == 128 || t >= W_QUAD) {
        /* Box immutable results in pages. The collector marks interior
         * pointers, so a retained single element also keeps its page alive. */
        if (!r->remaining) {
            r->remaining = 1024;
            r->pool = (Word)nm_alloc(r, 16 * r->remaining);
        }
        WideBits *p = (WideBits *)r->pool;
        r->remaining--;
        r->pool += 16;
        *p = v;
        return (Word)p;
    }
    return t < 1000 ? (Word)integer(v, t) : v.lo;
}
static inline Word nm_pack(MathRequest *r, Q x, int t)
{
    WideBits y = real_bits(x, t);
    if (!finite_q(real(y, t)))
        r->status = NM_OVERFLOW;
    return nm_box(r, y, t);
}
static Q nm_read(Word raw, int t) { return real(nm_unpack(raw, t), t); }
static U nm_int(Word raw, int t) { return integer(nm_unpack(raw, t), t); }
static void nm_range(MathRequest *r)
{
    int t = r->to, a = r->tag[0], b = r->tag[1], k = r->tag[2];
    int down = r->flags & 1, open = (r->flags >> 1) & 1, exclude = r->flags & 4;
    Samples *out;
    if (r->op == NM_ARANGE) {
        U x = nm_int(r->arg[0], a), y = nm_int(r->arg[1], b), step = k ? nm_int(r->arg[2], k) : 1;
        if (!step || negative(step, k)) {
            r->status = NM_DOMAIN;
            return;
        }
        int greater = t < 0 ? (I)x > (I)y : x > y;
        int n = 0;
        if ((x == y && !exclude) || (x != y && greater == down)) {
            U last = ((down ? x - y : y - x) - (exclude != 0)) / step;
            if (last >= (U)open) {
                if (last - open >= 2147483647) {
                    r->status = NM_OVERFLOW;
                    return;
                }
                n = (int)(last - open) + 1;
            }
        }
        out = nm_new(r, n);
        for (int j = 0; j < n; j++) {
            if (j || open)
                x = down ? x - step : x + step;
            out->data[j] = nm_box(r, parts(x), t);
        }
    } else {
        Q x = nm_read(r->arg[0], a), y = nm_read(r->arg[1], b);
        int n = (int)r->arg[2];
        if (!finite_q(x) || !finite_q(y)) {
            r->status = NM_FINITE;
            return;
        }
        if (n < 0 || (down ? x < y : x > y) || (x == y && exclude && n)) {
            r->status = NM_DOMAIN;
            return;
        }
        out = nm_new(r, n);
        for (int j = 0; j < n; j++) {
            Q u = j == 0 ? x : (!exclude && j == n - 1) ? y : nm_lerp(x, y, (Q)j / (n - !exclude));
            WideBits v = real_bits(u, t);
            if (j && exclude && real(v, t) == y) {
                U bits_y = bits(v);
                if (!y)
                    bits_y = 1 | ((U)(x < 0) << signbit_pos(t));
                else
                    bits_y += ((x > y) == (y > 0)) ? 1 : -1;
                v = parts(bits_y);
            }
            out->data[j] = nm_box(r, v, t);
        }
    }
    r->result.lo = (Word)out;
}

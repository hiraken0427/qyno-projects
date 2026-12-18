/* Element-wise evaluation. Shape validation precedes arithmetic, including
 * the portion of allclose following the first unequal element. */
typedef struct {
    Q x, y;
} Pair;
static Pair nm_get_pair(Word raw, int tag)
{
    if (tag == NM_C256) {
        WideBits *z = (WideBits *)raw;
        return z ? (Pair){real(z[0],W_QUAD),real(z[1],W_QUAD)} : (Pair){0};
    }
    if (!complex_number(tag))
        return (Pair){nm_read(raw, tag), 0};
    WideBits a = raw ? *(WideBits *)raw : parts(0);
    return (Pair){real(parts(a.lo), W_DOUBLE), real(parts(a.hi), W_DOUBLE)};
}
static Pair nm_mul_pair(Pair a, Pair b) { return (Pair){a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x}; }
static Pair nm_div_pair(MathRequest *r, Pair a, Pair b)
{
    Q left = nm_abs(a.x) > nm_abs(a.y) ? nm_abs(a.x) : nm_abs(a.y);
    Q right = nm_abs(b.x) > nm_abs(b.y) ? nm_abs(b.x) : nm_abs(b.y);
    if (!right) { r->status = NM_ZERO; return (Pair){0}; }
    int lx=0, rx=0;
    if(left){nm_mant(left,&lx);lx+=112;}
    nm_mant(right,&rx);rx+=112;
    Q c=nm_scale(b.x,-rx), d=nm_scale(b.y,-rx), den=c*c+d*d;
    Q x=nm_scale(a.x,-lx), y=nm_scale(a.y,-lx);
    return (Pair){nm_scale((x*c+y*d)/den,lx-rx),nm_scale((y*c-x*d)/den,lx-rx)};
}
static void nm_pair_operation(MathRequest *r)
{
    Pair a = nm_get_pair(r->arg[0], r->tag[0]), b = {0}, z = {0};
    if (r->tag[1])
        b = nm_get_pair(r->arg[1], r->tag[1]);
    switch (r->op) {
    case NM_EABS:
        r->result = real_bits(nm_hypot(a.x, a.y), r->to);
        return;
    case NM_ESQRT: {
        Q scale = nm_abs(a.x) > nm_abs(a.y) ? nm_abs(a.x) : nm_abs(a.y);
        if (!scale) { z.y = a.y; break; }
        Q x = nm_abs(a.x)/scale, y = a.y/scale;
        Q s = square_root((nm_hypot(x,y) + x)/2) * square_root(scale);
        z = a.x < 0 ? (Pair){(nm_abs(a.y)/s)/2, nm_sign(a.y) ? -s : s} : (Pair){s, (a.y/s)/2};
        break;
    }
    case NM_ENEG:
        z = (Pair){-a.x, -a.y};
        break;
    case NM_EADD:
        z = (Pair){a.x + b.x, a.y + b.y};
        break;
    case NM_ESUB:
        z = (Pair){a.x - b.x, a.y - b.y};
        break;
    case NM_EMUL:
        z = nm_mul_pair(a, b);
        break;
    case NM_EDIV:
        z = nm_div_pair(r, a, b);
        break;
    case NM_EPOW: {
        int64_t n = (int64_t)nm_int(r->arg[1], r->tag[1]);
        Word k = n < 0 ? 0 - (Word)n : (Word)n;
        z.x = 1;
        if (n < 0)
            a = nm_div_pair(r, z, a);
        while (k) {
            if (k & 1)
                z = nm_mul_pair(z, a);
            k >>= 1;
            if (k)
                a = nm_mul_pair(a, a);
        }
        break;
    }
    }
    r->result = nm_pair(r, z.x, z.y, r->to);
}
static void nm_element(MathRequest *r)
{
    int op = r->op, t = r->to;
    if (complex_number(t) || complex_number(r->tag[0])) {
        nm_pair_operation(r);
        return;
    }
    if (op == NM_ECLAMP) {
        WideBits a = nm_unpack(r->arg[0], t), b = nm_unpack(r->arg[1], t), c = nm_unpack(r->arg[2], t);
        if (t >= 1000 && !finite_q(real(a, t)))
            r->status = NM_FINITE;
        r->result = nm_diff(a, t, b, t) < 0 ? b : nm_diff(a, t, c, t) > 0 ? c : a;
        return;
    }
    WideRequest w = {0};
    w.ty = t;
    w.op = op == NM_ENEG    ? W_NEG
           : op == NM_EADD  ? W_ADD
           : op == NM_ESUB  ? W_SUB
           : op == NM_EMUL  ? W_MUL
           : op == NM_EDIV  ? W_DIV
           : op == NM_EABS  ? W_ABS
           : op == NM_ESQRT ? W_SQRT
                            : W_POW;
    for (int j = 0; j < 2 && r->tag[j]; j++) {
        int p = r->tag[j];
        WideBits a = nm_unpack(r->arg[j], p);
        if (op == NM_EPOW && j)
            a = parts(integer(a, p));
        else
            a = t < 1000 ? parts(integer(a, p)) : real_bits(real(a, p), t);
        if (j)
            w.b = a;
        else
            w.a = a;
    }
    if (op == NM_ESQRT && real(w.a, t) < 0) {
        r->status = NM_DOMAIN;
        return;
    }
    if (op == NM_EDIV && t >= 1000 && !real(w.b, t)) {
        r->status = NM_ZERO;
        return;
    }
    wide_execute(&w);
    r->status = w.status == 3 ? NM_ZERO : w.status == 4 ? NM_DOMAIN : w.status ? NM_OVERFLOW : NM_OK;
    r->result = w.out;
}
static void math_execute(MathRequest *);
static int nm_length(Word x) { return x ? (int)((Samples *)x)->n : 0; }
static void nm_index(MathRequest *r, int index)
{
    Word *tail = (Word *)r->detail;
    int extra = tail ? (int)*tail - 1 : 0;
    char digits[12];
    int len = 0;
    do {
        digits[len++] = '0' + index % 10;
        index /= 10;
    } while (index);
    Word *message = nm_alloc(r, 8 + len + 3 + extra);
    *message = len + 3 + extra;
    char *p = (char *)(message + 1);
    *p++ = ' ';
    *p++ = '[';
    while (len)
        *p++ = digits[--len];
    *p++ = ']';
    for (int i = 0; i < extra; i++)
        *p++ = ((char *)(tail + 1))[i + 1];
    r->detail = (Word)message;
}
static int nm_shape(MathRequest *r, Word a, Word b, int rank)
{
    int n = nm_length(a);
    if (n != nm_length(b))
        return 0;
    if (rank > 1)
        for (int j = 0; j < n; j++)
            if (!nm_shape(r, ((Samples *)a)->data[j], ((Samples *)b)->data[j], rank - 1)) {
                nm_index(r, j);
                return 0;
            }
    return 1;
}
static Word nm_walk(MathRequest *r, Word a, Word b, int rank, int all)
{
    if (!rank) {
        MathRequest leaf = *r;
        leaf.arg[0] = a;
        leaf.arg[1] = b;
        leaf.rank[0] = leaf.rank[1] = leaf.out_rank = 0;
        if (all)
            leaf.op = NM_ISCLOSE;
        math_execute(&leaf);
        r->status = leaf.status;
        if (r->status)
            return 0;
        r->imaginary = leaf.imaginary;
        return nm_box(r, leaf.result, r->to);
    }
    Samples *x = r->rank[0] ? (Samples *)a : 0, *y = r->rank[1] ? (Samples *)b : 0;
    int n = nm_length(r->rank[0] ? a : b);
    Samples *out = all ? 0 : nm_new(r, n);
    if (out)
        out->limit += 24 * (r->out_rank - rank);
    int ok = 1;
    for (int j = 0; j < n; j++) {
        Word item = nm_walk(r, x ? x->data[j] : a, y ? y->data[j] : b, rank - 1, all);
        if (r->status) {
            nm_index(r, j);
            return 0;
        }
        if (all)
            ok = ok && item;
        else
            out->data[j] = item;
    }
    return all ? (Word)ok : (Word)out;
}
static void nm_map(MathRequest *r)
{
    int rank = r->rank[0] ? r->rank[0] : r->rank[1];
    if (r->rank[0] && r->rank[1] && !nm_shape(r, r->arg[0], r->arg[1], rank)) {
        r->status = NM_SHAPE;
        return;
    }
    if (r->op == NM_REMAP || r->op == NM_ECLAMP || r->op == NM_ALLCLOSE) {
        for (int i = r->op == NM_ALLCLOSE ? 2 : 1; i < 5; i++)
            if (r->tag[i]) {
                Q x = nm_read(r->arg[i], r->tag[i]);
                if (!finite_q(x)) {
                    r->status = NM_FINITE;
                    return;
                }
                if (r->op == NM_ALLCLOSE && x < 0) {
                    r->status = NM_DOMAIN;
                    return;
                }
            }
        if (r->op != NM_ALLCLOSE) {
            Q d = nm_diff(nm_unpack(r->arg[2], r->tag[2]), r->tag[2], nm_unpack(r->arg[1], r->tag[1]),
                          r->tag[1]);
            if (d < 0 || (!d && r->op == NM_REMAP)) {
                r->status = NM_DOMAIN;
                return;
            }
        }
    }
    r->result.lo = nm_walk(r, r->arg[0], r->arg[1], rank, r->op == NM_ALLCLOSE);
}

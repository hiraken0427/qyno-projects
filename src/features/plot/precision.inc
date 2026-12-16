/* Keep low-order spacing even when adjacent wide inputs map to one double.
 * Tick labels give displacements relative to the printed origin. */
static WideBits wide_op(Req *, int, int, int, WideBits, WideBits);
static WideBits coordinate_bits(W raw, int t) {
    if (t == W_QUAD || t == 128 || t == -128)
        return *(WideBits *)raw;
    return (WideBits){raw, t < 0 && (int64_t)raw < 0 ? ~(W)0 : 0};
}
static void choose_origin(Req *q, Origin *o, int k) {
    int t = q->tag[k];
    if (o->tag || !(t == 64 || t == -64 || t == 128 || t == -128 || t == W_QUAD))
        return;
    W raw = array(q, k)->v[0];
    double v = number(q, raw, t);
    if (!pl_finite(v) || !v)
        return;
    for (W i = 1; i < array(q, k)->n; i++) {
        W other = array(q, k)->v[i];
        if (number(q, other, t) != v)
            continue;
        WideBits a = coordinate_bits(raw, t), b = coordinate_bits(other, t);
        if (a.hi == b.hi && a.lo == b.lo)
            continue;
        o->tag = t;
        o->raw = a;
        o->approx = v;
        return;
    }
}
static double delta_value(Req *q, Origin o, W raw, int t) {
    if (!o.tag)
        return number(q, raw, t);
    if (t != o.tag)
        return number(q, raw, t) - o.approx;
    WideBits a = coordinate_bits(raw, t), b = o.raw;
    if (t == W_QUAD) {
        WideBits v = wide_op(q, W_SUB, W_QUAD, W_QUAD, a, b);
        return number(q, (W)&v, W_QUAD);
    }
    W mask = t < 0 ? (W)1 << 63 : 0;
    int neg = (a.hi ^ mask) < (b.hi ^ mask) || (a.hi == b.hi && a.lo < b.lo);
    if (neg) {
        WideBits tmp = a;
        a = b;
        b = tmp;
    }
    WideBits diff = {a.lo - b.lo, a.hi - b.hi - (a.lo < b.lo)};
    double z = number(q, (W)&diff, 128);
    return neg ? -z : z;
}

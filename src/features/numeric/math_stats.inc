typedef struct {
    Q sum, err;
} Total;
static void nm_sum(Total *s, Q x)
{
    Q y = s->sum + x;
    s->err += nm_abs(s->sum) >= nm_abs(x) ? (s->sum - y) + x : (x - y) + s->sum;
    s->sum = y;
}
static Q nm_total(Total s) { return s.sum + s.err; }
static void nm_result(MathRequest *r, Q x)
{
    r->result = real_bits(x, r->to);
    if (!finite_q(real(r->result, r->to)))
        r->status = NM_OVERFLOW;
}
static int nm_valid(MathRequest *r, Word *a, int n, int t)
{
    if (t >= 1000)
        for (int i = 0; i < n; i++) {
            Pair z = nm_get_pair(a[i], t);
            if (!finite_q(z.x) || !finite_q(z.y)) {
                r->status = NM_FINITE;
                nm_index(r, i);
                return 0;
            }
        }
    return 1;
}
static int nm_less(Word a, Word b, int t) { return aggregate_less(nm_unpack(a, t), nm_unpack(b, t), t); }
static Q nm_delta(Word a, Word b, int t) { return nm_diff(nm_unpack(a, t), t, nm_unpack(b, t), t); }
static void nm_sift(Word *a, int i, int n, int t)
{
    while (i < n / 2) {
        int k = 2 * i + 1;
        if (k + 1 < n && nm_less(a[k], a[k + 1], t))
            k++;
        if (!nm_less(a[i], a[k], t))
            return;
        Word tmp = a[i];
        a[i] = a[k];
        a[k] = tmp;
        i = k;
    }
}
static void nm_quantile(MathRequest *r, Word *a, int n, int t)
{
    Q q = r->op == NM_MEDIAN ? 0.5 : nm_read(r->arg[1], r->tag[1]);
    if (!finite_q(q)) {
        r->status = NM_FINITE;
        return;
    }
    if (r->op == NM_PERCENTILE)
        q /= 100;
    if (q < 0 || q > 1) {
        r->status = NM_DOMAIN;
        return;
    }
    Word *v = nm_alloc(r, (Word)n * 8);
    for (int j = 0; j < n; j++)
        v[j] = a[j];
    for (int j = n / 2; j--;)
        nm_sift(v, j, n, t);
    for (int j = n - 1; j > 0; j--) {
        Word x = v[0];
        v[0] = v[j];
        v[j] = x;
        nm_sift(v, 0, j, t);
    }
    Q pos = (n - 1) * q;
    int j = (int)pos;
    nm_result(r, pos == j ? nm_read(v[j], t) : nm_lerp(nm_read(v[j], t), nm_read(v[j + 1], t), pos - j));
}
static void nm_variance(MathRequest *r, Word *a, int n, int t)
{
    int ddof = (int)r->arg[1];
    if (ddof < 0 || ddof >= n) {
        r->status = NM_DOMAIN;
        return;
    }
    Q scale = 0;
    int half = 0;
    for (int j = 0; j < n; j++) {
        Q d = nm_abs(nm_delta(a[j], a[0], t));
        if (!finite_q(d)) {
            half = 1;
            scale = nm_scale(1, 16383);
            break;
        }
        if (d > scale)
            scale = d;
    }
    if (!scale) {
        nm_result(r, 0);
        return;
    }
    Total sum = {0}, sq = {0};
    for (int pass = 0; pass < 2; pass++) {
        Q mean = nm_total(sum) / n;
        for (int j = 0; j < n; j++) {
            Q d = half ? nm_read(a[j], t) / scale - nm_read(a[0], t) / scale
                       : nm_delta(a[j], a[0], t) / scale;
            if (!pass)
                nm_sum(&sum, d);
            else
                nm_sum(&sq, (d - mean) * (d - mean));
        }
    }
    Q v = nm_total(sq) / (n - ddof);
    nm_result(r, r->op == NM_STD ? square_root(v) * scale : v * scale * scale);
}
static Q nm_fraction(Q x, int64_t *e)
{
    if (!x)
        return x;
    int p;
    U m = nm_mant(x, &p);
    while (m < ((U)1 << 112)) {
        m <<= 1;
        p--;
    }
    *e += p + 112;
    return (nm_sign(x) ? -(Q)m : (Q)m) * power2(-112);
}
static void nm_accumulate(MathRequest *r, Word *a, int n, int t)
{
    int sum = r->op == NM_CUMSUM, to = r->to, neg = 0;
    U u = !sum;
    Q f = 1;
    int64_t exp = 0;
    Total total = {0};
    Samples *out = r->op == NM_PROD ? 0 : nm_new(r, n);
    if (!out)
        for (int j = 0; j < n; j++)
            if (!nm_read(a[j], t)) {
                if (t < 1000)
                    r->result = parts(0);
                else
                    nm_result(r, 0);
                return;
            }
    if (!n) {
        if (t < 1000)
            r->result = parts(1);
        else
            nm_result(r, 1);
    }
    for (int j = 0; j < n; j++) {
        if (t < 1000) {
            U x = nm_int(a[j], t);
            if (sum) {
                U y = u + x;
 if(to>0?(y<u||y>mask(to)):((I)x>=0?(I)y<(I)u:(I)y>(I)u)||!fits(y,-128,to))
     r->status = NM_OVERFLOW;
 u = y;
            } else {
                if (negative(x, t)) {
                    neg = !neg;
                    x = 0 - x;
                }
                if (x && u > mask(to) / x)
                    r->status = NM_OVERFLOW;
                u *= x;
                if ((out || j == n - 1) && to < 0 && u > (mask(to) >> 1) + neg)
                    r->status = NM_OVERFLOW;
            }
            r->result = parts(neg ? 0 - u : u);
        } else {
            Q x = nm_read(a[j], t);
            if (sum) {
                nm_sum(&total, x);
                nm_result(r, nm_total(total));
            } else {
                f = nm_fraction(f * nm_fraction(x, &exp), &exp);
                if (out || j == n - 1)
                    nm_result(r, !f             ? 0
                                 : exp > 16383  ? nm_infinity()
                                 : exp < -16500 ? 0
                                                : nm_scale(f, (int)exp));
            }
        }
        if (r->status) {
            nm_index(r, j);
            return;
        }
        if (out)
            out->data[j] = nm_box(r, r->result, to);
    }
    if (out)
        r->result.lo = (Word)out;
}
static void nm_stats(MathRequest *r)
{
    int n = nm_length(r->arg[0]), t = r->tag[0], op = r->op;
    Word *a = n ? ((Samples *)r->arg[0])->data : 0;
    if (!nm_valid(r, a, n, t))
        return;
    if (op <= NM_CUMPROD) {
        nm_accumulate(r, a, n, t);
        return;
    }
    if (!n) {
        r->status = NM_EMPTY;
        return;
    }
    if (op == NM_STD || op == NM_VAR) {
        nm_variance(r, a, n, t);
        return;
    }
    if (op >= NM_MEDIAN) {
        nm_quantile(r, a, n, t);
        return;
    }
    int lo = 0, hi = 0;
    for (int j = 1; j < n; j++) {
        if (nm_less(a[j], a[lo], t))
            lo = j;
        if (nm_less(a[hi], a[j], t))
            hi = j;
    }
    if (op != NM_PTP)
        r->result.lo = op == NM_ARGMIN ? lo : hi;
    else if (t >= 1000)
        nm_result(r, nm_delta(a[hi], a[lo], t));
    else {
        U d = nm_int(a[hi], t) - nm_int(a[lo], t);
        if (!fits(d, 128, r->to))
            r->status = NM_OVERFLOW;
        r->result = parts(d);
    }
}

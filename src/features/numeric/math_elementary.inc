#define NM_PI_VALUE (__extension__ 3.141592653589793238462643383279502884197169Q)
#define NM_LN2_VALUE (__extension__ 0.693147180559945309417232121458176568075500Q)
#define NM_LN10_VALUE (__extension__ 2.302585092994045684017991454684364207601101Q)
static Q nm_scale(Q x, int n)
{
    while (n > 16000) {
        x *= power2(16000);
        n -= 16000;
    }
    while (n < -16000) {
        x *= power2(-16000);
        n += 16000;
    }
    return x * power2(n);
}
static Q nm_infinity(void)
{
    Quad t = {.u = (U)32767 << 112};
    return t.q;
}
static Q nm_expm1_small(Q x)
{
    Q s = 1;
    for (int i = 28; i >= 2; i--)
        s = 1 + x * s / i;
    return x * s;
}
static Q nm_exp(Q x)
{
    if (x > 11400)
        return nm_infinity();
    if (x < -11500)
        return 0;
    int n = (int)(x / NM_LN2_VALUE + (x < 0 ? -0.5 : 0.5));
    Q r = (x - n * (__extension__ 0x1.62e42fefa39efp-1Q)) -
          n * (__extension__ 2.319046813846299615494855463875478650412068e-17Q);
    return nm_scale(1 + nm_expm1_small(r), n);
}
static Q nm_log_ratio(Q t)
{
    Q s = 0, b = t * t;
    for (int i = 61; i >= 1; i -= 2)
        s = 1 / (Q)i + b * s;
    return 2 * t * s;
}
static Q nm_log(Q x)
{
    if (!x)
        return -nm_infinity();
    if (!finite_q(x))
        return x;
    Quad q = {.q = x};
    int e = 0;
    if (!(q.u >> 112)) {
        q.q *= power2(120);
        e = -120;
    }
    e += (int)(q.u >> 112) - 16383;
    q.u = (q.u & (((U)1 << 112) - 1)) | ((U)16383 << 112);
    if (q.q > 1.5) {
        q.q /= 2;
        e++;
    }
    return e * NM_LN2_VALUE + nm_log_ratio((q.q - 1) / (q.q + 1));
}
static Q nm_log1p(Q x) { return nm_abs(x) < 0.5 ? nm_log_ratio(x / (2 + x)) : nm_log(1 + x); }
/* Multiply the full binary128 mantissa by the required limbs of 2/pi.
 * Keep the quadrant and a signed fraction, including for very large angles. */
static int nm_reduce(Q x, Q *r)
{
    static const uint32_t table[] = {
#include "two_over_pi.inc"
    };
    if (x <= NM_PI_VALUE / 4) {
        *r = x;
        return 0;
    }
    int e;
    U m = nm_mant(x, &e);
    int cut = 16896 - e, start = cut / 32 - 13;
    uint32_t p[15] = {0};
    for (int i = 0; i < 4; i++) {
        uint64_t carry = 0;
        for (int j = i; j < 15; j++) {
            int index = start + j - i;
            uint64_t limb = index >= 0 && index < 528 ? table[index] : 0;
            uint64_t v = limb * (uint32_t)(m >> (32 * i)) + p[j] + carry;
            carry = v >> 32;
            p[j] = (uint32_t)v;
        }
    }
    int n = cut % 32;
    int quadrant = (((uint64_t)p[14] << 32 | p[13]) >> n) & 3;
    int up = (n ? p[13] >> (n - 1) : p[12] >> 31) & 1;
    Q f = 0;
    for (int i = 0; i < 13; i++)
        f = (f + (up ? ~p[i] : p[i])) / 4294967296.0;
    Q fraction = (p[13] & ((1u << n) - 1));
    if (up)
        fraction -= power2(n) - 1;
    *r = (fraction + (up ? -f : f)) * power2(-n) * (NM_PI_VALUE / 2);
    return (quadrant + up) & 3;
}
static void nm_sincos(Q x, Q *s, Q *c)
{
    Q r, a = 1, b = 1;
    int k = nm_reduce(nm_abs(x), &r);
    Q z = r * r;
    for (int i = 32; i >= 2; i -= 2) {
        a = 1 - z * a / (i * (i + 1));
        b = 1 - z * b / (i * (i - 1));
    }
    a *= r;
    *s = k == 0 ? a : k == 1 ? b : k == 2 ? -a : -b;
    *c = k == 0 ? b : k == 1 ? -a : k == 2 ? -b : a;
    if (nm_sign(x))
        *s = -*s;
}
static Q nm_atan(Q x)
{
    Q t = nm_abs(x);
    int inv = t > 1;
    if (inv)
        t = 1 / t;
    int shift = t > 0.414;
    if (shift)
        t = (t - 1) / (t + 1);
    Q b = t * t, s = 0;
    for (int i = 95; i >= 1; i -= 2)
        s = 1 / (Q)i - b * s;
    s *= t;
    if (shift)
        s += NM_PI_VALUE / 4;
    if (inv)
        s = NM_PI_VALUE / 2 - s;
    return nm_sign(x) ? -s : s;
}
static Q nm_angle(Q y, Q x)
{
    Q a = !y ? 0 : !x ? NM_PI_VALUE / 2 : nm_atan(nm_abs(y) / nm_abs(x));
    if (nm_sign(x))
        a = NM_PI_VALUE - a;
    return nm_sign(y) ? -a : a;
}
static Q nm_hyper(Q x, int op)
{
    Q a = nm_abs(x), s;
    if (op == NM_TANH && a > 50)
        s = 1;
    else if (a < 0.5) {
        Q u = nm_expm1_small(a);
        if (op == NM_COSH)
            return 1 + u * u / (2 * (1 + u));
        s = u * (2 + u) / (2 * (1 + u) + (op == NM_TANH ? u * u : 0));
    } else {
        Q t = nm_exp(a - NM_LN2_VALUE), b = 1 / (4 * t);
        if (op == NM_COSH)
            return t + b;
        s = op == NM_TANH ? (t - b) / (t + b) : t - b;
    }
    return nm_sign(x) ? -s : s;
}
static Q nm_inverse_hyper(Q x, int op)
{
    Q a = nm_abs(x), s;
    if (op == NM_ATANH)
        s = nm_log1p(2 * a / (1 - a)) / 2;
    else if (a > power2(60))
        s = nm_log(a) + NM_LN2_VALUE;
    else if (op == NM_ACOSH)
        s = nm_log1p(a - 1 + square_root((a - 1) * (a + 1)));
    else
        s = nm_log1p(a + a * a / (1 + square_root(1 + a * a)));
    return nm_sign(x) ? -s : s;
}

static Q nm_pow(MathRequest *r, Q x, Q y)
{
    if (y == 0 || x == 1)
        return 1;
    int integral = nm_trunc(y) == y;
    int odd = integral && nm_trunc(y / 2) * 2 != y;
    if (!x) {
        if (y < 0)
            r->status = NM_ZERO;
        return odd ? x : 0;
    }
    if (x < 0 && !integral) {
        r->status = NM_DOMAIN;
        return 0;
    }
    Q b = nm_abs(x), v = 1;
    if (y == 0.5)
        return square_root(x);
    if (integral && nm_abs(y) <= 65536) {
        unsigned n = (unsigned)nm_abs(y);
        if (y < 0)
            b = 1 / b;
        while (n) {
            if (n & 1)
                v *= b;
            n >>= 1;
            if (n)
                b *= b;
        }
    } else
        v = nm_exp(y * (nm_abs(b - 1) < 0.25 ? nm_log1p(b - 1) : nm_log(b)));
    return x < 0 && odd ? -v : v;
}

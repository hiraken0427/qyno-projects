/* Freestanding numerical kernel shared by constant evaluation and both targets. */
static Q nm_abs(Q x)
{
    Quad t = {.q = x};
    t.u &= ~((U)1 << 127);
    return t.q;
}
static int nm_sign(Q x)
{
    Quad t = {.q = x};
    return t.u >> 127;
}
static WideBits nm_unpack(uint64_t a, int t)
{
    if (t == 128 || t == -128 || t == W_QUAD)
        return a ? *(const WideBits *)(uintptr_t)a : parts(0);
    return parts(a);
}
static Q nm_hypot(Q x, Q y)
{
    x = nm_abs(x);
    y = nm_abs(y);
    if (x < y) {
        Q tmp = x;
        x = y;
        y = tmp;
    }
    if (!x)
        return 0;
    Q ratio = y / x;
    return x * square_root(1 + ratio * ratio);
}
static Q nm_lerp(Q a, Q b, Q t)
{
    if (t == 0 || a == b)
        return a;
    if (t == 1)
        return b;
    if ((a < 0) != (b < 0))
        return a * (1 - t) + b * t;
    return a + (b - a) * t;
}
static Q nm_trunc(Q x)
{
    Quad t = {.q = x};
    int e = (int)(t.u >> 112 & 32767) - 16383;
    if (e < 0)
        t.u &= (U)1 << 127;
    else if (e < 112)
        t.u &= ~(((U)1 << (112 - e)) - 1);
    return t.q;
}
static Q nm_mod(Q x, Q y)
{
    int neg = nm_sign(x);
    x = nm_abs(x);
    y = nm_abs(y);
    if (x >= y) {
        Q base = y;
        while (y <= x - y)
            y += y;
        for (;;) {
            if (x >= y)
                x -= y;
            if (y == base)
                break;
            y /= 2;
        }
    }
    return neg ? -x : x;
}
static Q nm_cbrt(Q x)
{
    if (!x)
        return x;
    Quad q = {.q = nm_abs(x)};
    int sub = (q.u >> 112) == 0;
    if (sub)
        q.q *= power2(120);
    int e = (int)(q.u >> 112) - 16383;
    int k = e / 3 - (e % 3 < 0);
    q.u = (q.u & (((U)1 << 112) - 1)) | ((U)(16383 + e - 3 * k) << 112);
    Q r = 2;
    for (int i = 0; i < 9; i++)
        r = (2 * r + q.q / (r * r)) / 3;
    return (x < 0 ? -r : r) * power2(k - 40 * sub);
}
static U nm_mag(WideBits b, int t)
{
    U n = integer(b, t);
    return negative(n, t) ? -n : n;
}
static Q nm_diff(WideBits a, int ta, WideBits b, int tb)
{
    if (ta < 1000 && tb < 1000) {
        U x = integer(a, ta), y = integer(b, tb);
        if (negative(x, ta) == negative(y, tb))
            return x >= y ? (Q)(x - y) : -(Q)(y - x);
    }
    return real(a, ta) - real(b, tb);
}
/* Multiply the two integer significands without rounding. A gap beyond
 * 512 bits can only affect the final sticky bit, never cancellation. */
static U nm_mant(Q x, int *e)
{
    Quad t = {.q = x};
    int exp = t.u >> 112 & 32767;
    *e = (exp ? exp : 1) - 16383 - 112;
    return (t.u & (((U)1 << 112) - 1)) | ((U)(!!exp) << 112);
}
static int nm_fma(MathRequest *r, Q x, Q y, Q z)
{
    int a, b, c;
    U u = nm_mant(x, &a), v = nm_mant(y, &b), w = nm_mant(z, &c);
    int p = a + b, neg = nm_sign(x) ^ nm_sign(y);
    if (!u || !v) {
        r->result = real_bits(z == 0 && !neg ? 0 : z, r->to);
        return 1;
    }
    if (!w)
        c = p;
    int unit = p < c ? p : c;
    if (p - unit > 512)
        unit = p - 512;
    if (c - unit > 512)
        unit = c - 512;
    Big pos, subtrahend;
    zero(&pos);
    zero(&subtrahend);
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            aggregate_add(&pos, (U)(uint32_t)(u >> (32 * i)) * (uint32_t)(v >> (32 * j)),
                          (p > unit ? p - unit : 0) + 32 * (i + j));
    aggregate_add(neg == nm_sign(z) ? &pos : &subtrahend, w, c > unit ? c - unit : 0);
    int d = cmp(&pos, &subtrahend);
    Big *n = d < 0 ? &subtrahend : &pos;
    sub(n, d < 0 ? &pos : &subtrahend);
    return aggregate_real_result(n, 1, unit, neg ^ (d < 0), r->to, &r->result);
}
static int nm_precision(int a, int b)
{
    a = width(a);
    b = width(b);
    if (a < 1000)
        a = a == 128 ? W_QUAD : W_DOUBLE;
    if (b < 1000)
        b = b == 128 ? W_QUAD : W_DOUBLE;
    return a > b ? a : b;
}
#include "math_elementary.inc"
#include "math_special.inc"
#include "math_arrays.inc"
#include "math_elementwise.inc"
#include "math_stats.inc"
#include "math_calculus.inc"
#include "math_matrix.inc"
#include "math_solver.inc"
#include "math_sampling.inc"
#include "math_fourier.inc"
static void math_execute(MathRequest *r)
{
    Q v[6] = {0};
    WideBits raw[6] = {{0, 0}};
    int op = r->op, t = r->tag[0], to = r->to;
    r->status = 0;
    if (op >= NM_PROD && op <= NM_PERCENTILE) {
        nm_stats(r);
        return;
    }
    if (op >= NM_DIFF && op <= NM_INTERP) {
        nm_calculus(r);
        return;
    }
    if (op >= NM_DOT && op <= NM_TRANSPOSE) {
        nm_matrix(r);
        return;
    }
    if (op >= NM_SOLVE && op <= NM_POLYVAL) {
        nm_solver(r);
        return;
    }
    if (op >= NM_FFT && op <= NM_RFFTFREQ) {
        nm_fourier(r);
        return;
    }
    if (op == NM_ARANGE || op == NM_LINSPACE) {
        nm_range(r);
        return;
    }
    if (r->rank[0] || r->rank[1]) {
        nm_map(r);
        return;
    }
    if (op >= NM_NORMAL && op <= NM_SHUFFLE) {
        nm_sampling(r);
        return;
    }
    if (op >= NM_EADD) {
        nm_element(r);
        return;
    }
    if (complex_number(t)) {
        nm_complex(r);
        return;
    }
    for (int i = 0; i < 6; i++)
        if (r->tag[i]) {
            int ty = r->tag[i];
            raw[i] = nm_unpack(r->arg[i], ty);
            v[i] = real(raw[i], ty);
            if (!finite_q(v[i]) && !(op == NM_ISCLOSE && i < 2) &&
                !(op >= NM_ISFINITE && op <= NM_COPYSIGN)) {
                r->status = NM_FINITE;
                return;
            }
        }
    Q x = v[0], y = v[1], z = v[2], value = 0;
    switch (op) {
    case NM_ERF:
    case NM_ERFC:
        value = nm_error_function(x, op == NM_ERFC);
        break;
    case NM_GAMMA:
    case NM_LGAMMA:
        value = nm_gamma(r, x);
        if (r->status)
            return;
        break;
    case NM_EXP:
        value = nm_exp(x);
        break;
    case NM_EXP2:
        if (x > 16400)
            value = nm_infinity();
        else if (x < -16500)
            value = 0;
        else
            value = nm_scale(nm_exp((x - (int)x) * NM_LN2_VALUE), (int)x);
        break;
    case NM_EXPM1:
        value = nm_abs(x) <= 0.5 ? nm_expm1_small(x) : nm_exp(x) - 1;
        break;
    case NM_LOG:
    case NM_LOG2:
    case NM_LOG10:
    case NM_LOG1P:
        if (x <= (op == NM_LOG1P ? -1 : 0)) {
            r->status = NM_DOMAIN;
            return;
        }
        value = op == NM_LOG1P ? nm_log1p(x) : nm_log(x);
        if (op == NM_LOG2)
            value /= NM_LN2_VALUE;
        if (op == NM_LOG10)
            value /= NM_LN10_VALUE;
        break;
    case NM_POW_REAL:
        value = nm_pow(r, x, y);
        if (r->status)
            return;
        break;
    case NM_PI:
        value = NM_PI_VALUE;
        break;
    case NM_TAU:
        value = 2 * NM_PI_VALUE;
        break;
    case NM_E:
        value = __extension__ 2.718281828459045235360287471352662497757247Q;
        break;
    case NM_SQRT2:
        value = square_root(2);
        break;
    case NM_LN2:
        value = NM_LN2_VALUE;
        break;
    case NM_LN10:
        value = NM_LN10_VALUE;
        break;
    case NM_SIN:
    case NM_COS:
    case NM_TAN: {
        Q s, c;
        nm_sincos(x, &s, &c);
        value = op == NM_SIN ? s : op == NM_COS ? c : s / c;
        break;
    }
    case NM_ASIN:
    case NM_ACOS: {
        if (nm_abs(x) > 1) {
            r->status = NM_DOMAIN;
            return;
        }
        Q side = square_root((1 - x) * (1 + x));
        value = op == NM_ASIN ? nm_angle(x, side) : nm_angle(side, x);
        break;
    }
    case NM_ATAN:
        value = nm_atan(x);
        break;
    case NM_ATAN2:
        value = nm_angle(x, y);
        break;
    case NM_RADIANS:
        value = x * (NM_PI_VALUE / 180);
        break;
    case NM_DEGREES:
        value = x * (180 / NM_PI_VALUE);
        break;
    case NM_SINH:
    case NM_COSH:
    case NM_TANH:
        value = nm_hyper(x, op);
        break;
    case NM_ASINH:
    case NM_ACOSH:
    case NM_ATANH:
        if ((op == NM_ACOSH && x < 1) || (op == NM_ATANH && nm_abs(x) >= 1)) {
            r->status = NM_DOMAIN;
            return;
        }
        value = nm_inverse_hyper(x, op);
        break;
    case NM_SIGN:
        r->result = parts((x > 0) - (x < 0));
        return;
    case NM_ISFINITE:
    case NM_ISNAN:
    case NM_ISINF:
        r->result = parts(op == NM_ISFINITE ? finite_q(x)
                          : op == NM_ISNAN  ? x != x
                                            : !finite_q(x) && x == x);
        return;
    case NM_COPYSIGN: {
        U sign = (U)1 << signbit_pos(t);
        r->result = parts((bits(raw[0]) & ~sign) | (nm_sign(y) ? sign : 0));
        return;
    }
    case NM_GCD:
    case NM_LCM: {
        U a = nm_mag(raw[0], t), b = nm_mag(raw[1], t), u = a, w = b;
        while (w) {
            U k = u % w;
            u = w;
            w = k;
        }
        U limit = t > 0 ? mask(t) : mask(t) >> 1;
        if (op == NM_LCM) {
            if (!a || !b)
                u = 0;
            else if (a / u > limit / b) {
                r->status = NM_OVERFLOW;
                return;
            } else
                u = (a / u) * b;
        }
        if (u > limit)
            r->status = NM_OVERFLOW;
        r->result = parts(u);
        return;
    }
    case NM_ISCLOSE: {
        int a = r->tag[1], p = nm_precision(t, a);
        Q rel = r->tag[2] ? z
                          : (t < 1000 && a < 1000 ? 0
                                                  : power2(p == W_QUAD     ? -109
                                                           : p == W_DOUBLE ? -49
                                                           : p == W_FLOAT  ? -20
                                                                           : -7));
        if (rel < 0 || v[3] < 0) {
            r->status = NM_DOMAIN;
            return;
        }
        if (!finite_q(x) || !finite_q(y)) {
            r->result = parts(x == y);
            return;
        }
        Q diff = nm_abs(nm_diff(raw[0], t, raw[1], a)), bound = v[3] + rel * nm_abs(y);
        if (!finite_q(diff)) {
            diff = nm_abs(x / 2 - y / 2);
            bound = v[3] / 2 + rel * (nm_abs(y) / 2);
        }
        r->result = parts(diff <= bound);
        return;
    }
    case NM_LERP:
        value = nm_lerp(x, y, z);
        break;
    case NM_HYPOT:
        value = nm_hypot(x, y);
        break;
    case NM_DISTANCE:
        value = nm_hypot(nm_diff(raw[0], t, raw[2], r->tag[2]),
                         nm_diff(raw[1], r->tag[1], raw[3], r->tag[3]));
        break;
    case NM_REMAP: {
        Q span = nm_diff(raw[2], r->tag[2], raw[1], r->tag[1]);
        Q delta = nm_diff(raw[0], t, raw[1], r->tag[1]);
        if (span <= 0) {
            r->status = NM_DOMAIN;
            return;
        }
        if (!finite_q(span) || !finite_q(delta)) {
            span = z / 2 - y / 2;
            delta = x / 2 - y / 2;
        }
        value = nm_lerp(v[3], v[4], delta / span);
        break;
    }
    case NM_CBRT:
        value = nm_cbrt(x);
        break;
    case NM_TRUNC:
    case NM_ROUNDEVEN: {
        if (t < 1000) {
            r->result = raw[0];
            return;
        }
        value = nm_trunc(x);
        Q f = nm_abs(x - value);
        if (op == NM_ROUNDEVEN && (f > 0.5 || (f == 0.5 && nm_trunc(value / 2) * 2 != value)))
            value += x < 0 ? -1 : 1;
        break;
    }
    case NM_FMOD:
        if (!y) {
            r->status = NM_ZERO;
            return;
        }
        value = nm_mod(x, y);
        break;
    case NM_FMA:
        if (!nm_fma(r, real(real_bits(x, to), to), real(real_bits(y, to), to),
                    real(real_bits(z, to), to)))
            r->status = NM_OVERFLOW;
        return;
    default:
        r->status = NM_DOMAIN;
        return;
    }
    r->result = real_bits(value, to);
    if (!finite_q(real(r->result, to)))
        r->status = NM_OVERFLOW;
}

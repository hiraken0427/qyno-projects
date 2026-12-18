/* Real special functions, evaluated with binary128 intermediates. */
static Q nm_error_function(Q x, int complement)
{
    Q a = nm_abs(x), tail, sum = 1, term = 1;
    if (a < 1.5) {
        for (int k = 1; k < 120; k++) {
            term *= -a * a / k;
            Q last = sum;
            sum += term / (2 * k + 1);
            if (last == sum)
                break;
        }
        Q y = x * sum * (2 / square_root(NM_PI_VALUE));
        return complement ? 1 - y : y;
    }
    if (a > 110)
        tail = 0;
    else {
        /* Continued fraction for the upper incomplete gamma at 1/2. */
        Q b = a * a + 0.5, c = power2(200), d = 1 / b, h = d;
        for (int i = 1; i <= 512; i++) {
            Q t = -i * (i - 0.5);
            b += 2;
            d = 1 / (b + t * d);
            c = b + t / c;
            Q f = d * c;
            h *= f;
            if (f == 1)
                break;
        }
        tail = nm_exp(-a * a) * a * h / square_root(NM_PI_VALUE);
    }
    return complement ? (x < 0 ? 2 - tail : tail) : (x < 0 ? tail - 1 : 1 - tail);
}
static Q nm_lgamma_positive(Q x)
{
    if (x == 1 || x == 2)
        return 0;
    Q delta = 0;
    while (x < 32) {
        delta -= nm_log(x);
        x++;
    }
    static const Q coef[] = {__extension__ 0.08333333333333333333333333333333333333333333Q,
                             __extension__ - 0.002777777777777777777777777777777777777777778Q,
                             __extension__ 0.0007936507936507936507936507936507936507936508Q,
                             __extension__ - 0.0005952380952380952380952380952380952380952381Q,
                             __extension__ 0.0008417508417508417508417508417508417508417508Q,
                             __extension__ - 0.001917526917526917526917526917526917526917527Q,
                             __extension__ 0.006410256410256410256410256410256410256410256Q,
                             __extension__ - 0.02955065359477124183006535947712418300653595Q,
                             __extension__ 0.1796443723688305731649384900158893966943503Q,
                             __extension__ - 1.392432216905901116427432216905901116427432Q,
                             __extension__ 13.40286404416839199447895100069013112491373Q,
                             __extension__ - 156.8482846260020173063651324520889738281043Q,
                             __extension__ 2193.103333333333333333333333333333333333333Q,
                             __extension__ - 36108.77125372498935717326521924223073648361Q,
                             __extension__ 691472.2688513130671083952507756734675533341Q,
                             __extension__ - 15238221.53940741619228336495888678051865908Q};
    Q t = 0;
    for (int i = sizeof(coef) / sizeof(*coef); i--;)
        t = coef[i] + t / (x * x);
    return (x - 0.5) * nm_log(x) - x + (nm_log(2 * NM_PI_VALUE) / 2 + delta + t / x);
}
static Q nm_gamma(MathRequest *r, Q x)
{
    int sign = 1;
    Q y;
    if (x <= 0) {
        Q n = nm_trunc(x), f = n - x, s, c;
        if (!f) {
            r->status = NM_DOMAIN;
            return 0;
        }
        if (f > 0.5)
            f = 1 - f;
        nm_sincos(NM_PI_VALUE * f, &s, &c);
        sign = nm_trunc(n / 2) * 2 == n ? -1 : 1;
        y = nm_log(NM_PI_VALUE) - nm_log(s) - nm_lgamma_positive(1 - x);
    } else
        y = nm_lgamma_positive(x);
    if (r->op == NM_LGAMMA)
        return y;
    if (x > 0 && x <= 34 && nm_trunc(x) == x) {
        y = 1;
        while (--x)
            y *= x;
        return y;
    }
    return sign * nm_exp(y);
}
static WideBits nm_pair(MathRequest *r, Q x, Q y, int tag)
{
    if (tag == NM_C256) {
        r->imaginary = real_bits(y, W_QUAD);
        return real_bits(x, W_QUAD);
    }
    int t = component_tag(tag);
    Q u = real(real_bits(x, t), t), v = real(real_bits(y, t), t);
    if ((finite_q(x) && !finite_q(u)) || (finite_q(y) && !finite_q(v)))
        r->status = NM_OVERFLOW;
    return (WideBits){real_bits(u, W_DOUBLE).lo, real_bits(v, W_DOUBLE).lo};
}
static void nm_complex(MathRequest *r)
{
    WideBits a = r->arg[0] ? *(WideBits *)(uintptr_t)r->arg[0] : parts(0);
    int quad = r->tag[0] == NM_C256;
    Q x = quad ? real(a, W_QUAD) : real(parts(a.lo), W_DOUBLE);
    Q y = quad ? (r->arg[0] ? real(((WideBits *)r->arg[0])[1], W_QUAD) : 0) : real(parts(a.hi), W_DOUBLE);
    Q s, c, u = x, v = -y;
    if (!finite_q(x) || !finite_q(y)) {
        r->status = NM_FINITE;
        return;
    }
    switch (r->op) {
    case NM_ARG:
        r->result = real_bits(nm_angle(y, x), r->to);
        return;
    case NM_EXP:
        nm_sincos(y, &s, &c);
        u = nm_exp(x);
        v = u * s;
        u *= c;
        break;
    case NM_LOG: {
        Q m = nm_abs(x), n = nm_abs(y);
        if (m < n) {
            Q t = m;
            m = n;
            n = t;
        }
        if (!m) {
            r->status = NM_DOMAIN;
            return;
        }
        u = m > 0.75 && m < 1.25 ? nm_log1p((m - 1) * (m + 1) + n * n) / 2
                                 : nm_log(m) + nm_log1p((n / m) * (n / m)) / 2;
        v = nm_angle(y, x);
        break;
    }
    case NM_SIN:
    case NM_COS:
        nm_sincos(x, &s, &c);
        u = (r->op == NM_SIN ? s : c) * nm_hyper(y, NM_COSH);
        v = (r->op == NM_SIN ? c : -s) * nm_hyper(y, NM_SINH);
        break;
    case NM_TAN: {
        nm_sincos(x, &s, &c);
        Q a = nm_abs(y), e = nm_exp(-2 * a), f = a < 0.25 ? -nm_expm1_small(-2 * a) : 1 - e;
        Q d = f * f + 4 * e * c * c;
        u = 4 * e * s * c / d;
        v = (nm_sign(y) ? -f : f) * (1 + e) / d;
        break;
    }
    }
    r->result = nm_pair(r, u, v, r->to);
}

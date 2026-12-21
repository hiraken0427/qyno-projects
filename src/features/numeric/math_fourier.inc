/* Leave exponent headroom for both radix stages and Bluestein convolution. */
static int nm_fft_scale(Pair *a, int n, int m)
{
    Q peak=0;
    for(int j=0;j<n;j++){
        if(nm_abs(a[j].x)>peak)peak=nm_abs(a[j].x);
        if(nm_abs(a[j].y)>peak)peak=nm_abs(a[j].y);
    }
    if(!peak)return 0;
    int exponent, growth=4;
    nm_mant(peak,&exponent);
    for(int size=m?m:n;size>1;size>>=1)growth+=m?3:1;
    int shift=exponent+112+growth-16383;
    if(shift<=0)return 0;
    for(int j=0;j<n;j++){
        a[j].x=nm_scale(a[j].x,-shift);
        a[j].y=nm_scale(a[j].y,-shift);
    }
    return shift;
}
static Pair nm_phase(int64_t k, int64_t n)
{
    Q s, c;
    nm_sincos((2 * NM_PI_VALUE * k) / n, &s, &c);
    return (Pair){c, s};
}
static void nm_radix(Pair *a, int n, int inverse)
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            Pair v = a[i];
            a[i] = a[j];
            a[j] = v;
        }
    }
    for (int half = 1; half < n; half *= 2) {
        int span = 2 * half;
        for (int k = 0; k < half; k++) {
            Pair omega = nm_phase(inverse ? k : -k, span);
            for (int j = k; j < n; j += span) {
                Pair u = a[j], v = nm_mul_pair(omega, a[j + half]);
                a[j] = (Pair){u.x + v.x, u.y + v.y};
                a[j + half] = (Pair){u.x - v.x, u.y - v.y};
            }
        }
    }
    if (inverse)
        for (int j = 0; j < n; j++) {
            a[j].x /= n;
            a[j].y /= n;
        }
}
static void nm_bluestein(MathRequest *r, Pair *a, int n, int m, int inverse)
{
    Pair *left = nm_alloc(r, (Word)m * sizeof(Pair)), *right = nm_alloc(r, (Word)m * sizeof(Pair));
    for (int j = 0; j < m; j++)
        left[j] = right[j] = (Pair){0, 0};
    for (int j = 0; j < n; j++) {
        int64_t phase = ((int64_t)j * j) % (2 * (int64_t)n);
        Pair z = nm_phase(inverse ? phase : -phase, 2 * (int64_t)n);
        left[j] = nm_mul_pair(a[j], z);
        a[j] = z;
        right[j] = (Pair){z.x, -z.y};
        if (j)
            right[m - j] = right[j];
    }
    nm_radix(left, m, 0);
    nm_radix(right, m, 0);
    for (int j = 0; j < m; j++)
        left[j] = nm_mul_pair(left[j], right[j]);
    nm_radix(left, m, 1);
    for (int j = 0; j < n; j++) {
        a[j] = nm_mul_pair(left[j], a[j]);
        if (inverse) {
            a[j].x /= n;
            a[j].y /= n;
        }
    }
}
static void nm_fourier(MathRequest *r)
{
    int op = r->op;
    if (op == NM_FFTFREQ || op == NM_RFFTFREQ) {
        int n = (int)r->arg[0];
        Q d = r->tag[1] ? nm_read(r->arg[1], r->tag[1]) : 1;
        if (!finite_q(d)) {
            r->status = NM_FINITE;
            return;
        }
        if (n <= 0 || d <= 0) {
            r->status = NM_DOMAIN;
            return;
        }
        int len = op == NM_RFFTFREQ ? n / 2 + 1 : n;
        Samples *out = nm_new(r, len);
        for (int k = 0; k < len; k++) {
            int bin = op == NM_FFTFREQ && k > (n - 1) / 2 ? k - n : k;
            out->data[k] = nm_pack(r, bin / (n * d), W_DOUBLE);
            if (r->status)
                return;
        }
        r->result.lo = (Word)out;
        return;
    }
    int length = nm_length(r->arg[0]), n = length, t = r->tag[0];
    if (!length) {
        r->status = NM_EMPTY;
        return;
    }
    Word *input = nm_data(r->arg[0]);
    if (op == NM_IRFFT) {
        int64_t count = r->tag[1] ? (int)r->arg[1] : length == 1 ? 1 : 2LL * (length - 1);
        if (count > 2147483647) {
            r->status = NM_OVERFLOW;
            return;
        }
        if (count <= 0) {
            r->status = NM_DOMAIN;
            return;
        }
        n = (int)count;
        if (length != n / 2 + 1) {
            r->status = NM_SHAPE;
            return;
        }
    }
    int m = 0;
    if (n & (n - 1)) {
        m = 1;
        while (m < 2LL * n - 1) {
            if (m > (2147483647 / 2)) {
                r->status = NM_OVERFLOW;
                return;
            }
            m *= 2;
        }
    }
    if (!nm_valid(r, input, length, t))
        return;
    Pair *a = nm_alloc(r, (Word)n * sizeof(Pair));
    for (int j = 0; j < length; j++) {
        Pair z = nm_get_pair(input[j], t);
        if (op == NM_IRFFT && (!j || (!(n & 1) && j == n / 2))) {
            if (z.y != 0) {
                r->status = NM_DOMAIN;
                nm_index(r, j);
                return;
            }
            z.y = 0;
        }
        a[j] = z;
        if (op == NM_IRFFT && j && j != n - j)
            a[n - j] = (Pair){z.x, -z.y};
    }
    int shift = (t==NM_C256 || t==W_QUAD) ? nm_fft_scale(a,n,m) : 0;
    int inverse = op == NM_IFFT || op == NM_IRFFT;
    if (m)
        nm_bluestein(r, a, n, m, inverse);
    else
        nm_radix(a, n, inverse);
    int count = op == NM_RFFT ? n / 2 + 1 : n;
    Samples *out = nm_new(r, count);
    for (int j = 0; j < count; j++) {
        if (op == NM_RFFT && (!j || (!(n & 1) && j == n / 2)))
            a[j].y = 0;
        if(shift){
            a[j].x=nm_scale(a[j].x,shift);
            a[j].y=nm_scale(a[j].y,shift);
            if(!finite_q(a[j].x)||!finite_q(a[j].y)){
                r->status=NM_OVERFLOW;nm_index(r,j);return;
            }
        }
        out->data[j] = op == NM_IRFFT ? nm_pack(r, a[j].x, r->to)
                                      : nm_box(r, nm_pair(r, a[j].x, a[j].y, r->to), r->to);
        if (r->status) {
            nm_index(r, j);
            return;
        }
    }
    r->result.lo = (Word)out;
}

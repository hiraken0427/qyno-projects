static void nm_polyval(MathRequest *r)
{
    int tc = r->tag[0], tx = r->tag[1], n = nm_length(r->arg[0]);
    Word *c = nm_data(r->arg[0]), *x = r->rank[1] ? nm_data(r->arg[1]) : r->arg + 1;
    int count = r->rank[1] ? nm_length(r->arg[1]) : 1;
    if (!n) {
        r->status = NM_EMPTY;
        return;
    }
    if (!nm_valid(r, c, n, tc) || !nm_valid(r, x, count, tx))
        return;
    Samples *out = r->rank[1] ? nm_new(r, count) : 0;
    for (int j = 0; j < count; j++) {
        Q u = real(real_bits(nm_read(x[j], tx), r->to), r->to);
        nm_result(r, nm_read(c[n - 1], tc));
        for (int i = n - 1; i-- > 0;) {
            Q v = real(r->result, r->to), z = real(real_bits(nm_read(c[i], tc), r->to), r->to);
            if (!nm_fma(r, u, v, z)) {
                r->status = NM_OVERFLOW;
                break;
            }
        }
        if (r->status) {
            if (out)
                nm_index(r, j);
            return;
        }
        if (out)
            out->data[j] = nm_box(r, r->result, r->to);
    }
    if (out)
        r->result.lo = (Word)out;
}
static void nm_swap(Q *a, Q *b)
{
    Q v = *a;
    *a = *b;
    *b = v;
}
/* Partial row pivoting. Apply each elimination to the right hand side. */
static int nm_lu(Q *a, Q *b, int n, Q threshold)
{
    for (int k = 0; k < n; k++) {
        int p = k;
        for (int i = k + 1; i < n; i++)
            if (nm_abs(a[i * n + k]) > nm_abs(a[p * n + k]))
                p = i;
        if (nm_abs(a[p * n + k]) <= threshold)
            return k;
        if (p != k) {
            for (int j = 0; j < n; j++)
                nm_swap(a + p * n + j, a + k * n + j);
            nm_swap(b + p, b + k);
        }
        for (int i = k + 1; i < n; i++) {
            Q f = a[i * n + k] / a[k * n + k];
            a[i * n + k] = f;
            for (int j = k + 1; j < n; j++)
                a[i * n + j] -= f * a[k * n + j];
            b[i] -= f * b[k];
        }
    }
    return -1;
}
static Q nm_column_norm(Q *a, int m, int n, int k, int j)
{
    Q scale = 0, sum = 0;
    for (int i = k; i < m; i++)
        nm_norm_add(a[i * n + j], &scale, &sum);
    return scale * square_root(sum);
}
/* Recompute column norms rather than subtracting nearly equal squares.
 * The reflector has an implicit leading 1 in column k. */
static int nm_qr(Q *a, Q *b, int m, int n, int *order, Q threshold)
{
    Q largest = 0;
    for (int k = 0; k < n; k++) {
        int p = k;
        Q norm = 0;
        for (int j = k; j < n; j++) {
            Q d = nm_column_norm(a, m, n, k, j);
            if (d > norm) {
                norm = d;
                p = j;
            }
        }
        if (p != k) {
            for (int i = 0; i < m; i++)
                nm_swap(a + i * n + k, a + i * n + p);
            int tmp = order[p];
            order[p] = order[k];
            order[k] = tmp;
        }
        if (norm > largest)
            largest = norm;
        if (norm <= largest * threshold)
            return order[k];
        Q pivot = a[k * n + k], diagonal = pivot >= 0 ? -norm : norm, den = pivot - diagonal;
        Q tau = -den / diagonal;
        a[k * n + k] = diagonal;
        for (int i = k + 1; i < m; i++)
            a[i * n + k] /= den;
        for (int j = k + 1; j <= n; j++) {
            int stride = j == n ? 1 : n;
            Q *v = j == n ? b : a + j;
            Total s = {v[k * stride], 0};
            for (int i = k + 1; i < m; i++)
                nm_sum(&s, a[i * n + k] * v[i * stride]);
            Q factor = tau * nm_total(s);
            v[k * stride] -= factor;
            for (int i = k + 1; i < m; i++)
                v[i * stride] -= factor * a[i * n + k];
        }
    }
    return -1;
}
static void nm_solver(MathRequest *r)
{
    if (r->op == NM_POLYVAL) {
        nm_polyval(r);
        return;
    }
    int fit = r->op == NM_POLYFIT, solve = r->op == NM_SOLVE;
    Matrix input = nm_matrix_input(r, 0), rhs = nm_matrix_input(r, 1);
    if (r->status)
        return;
    int m = fit ? input.cols : input.rows, n = input.cols;
    if (rhs.cols != m) {
        r->status = NM_SHAPE;
        return;
    }
    if (!m) {
        r->status = NM_EMPTY;
        return;
    }
    if (fit) {
        int degree = (int)r->arg[2];
        if (degree < 0 || degree >= m) {
            r->status = NM_DOMAIN;
            return;
        }
        n = degree + 1;
    }
    if (m < n || (solve && n != m)) {
        r->status = NM_SHAPE;
        return;
    }
    if (!nm_cells(r, m, n) || !nm_check_matrix(r, input) || !nm_check_matrix(r, rhs))
        return;
    Q *a = nm_alloc(r, 16 * (Word)m * n), *b = nm_alloc(r, 16 * (Word)m);
    int *order = nm_alloc(r, 4 * (Word)n);
    Q max = 0;
    for (int j = 0; j < n; j++)
        order[j] = j;
    for (int i = 0; i < m; i++) {
        b[i] = nm_read(rhs.data[i], rhs.type);
        Q x = fit ? nm_read(input.data[i], input.type) : 0;
        for (int j = 0; j < n; j++) {
            Q v = fit ? (j ? a[i * n + j - 1] * x : 1) : nm_read(nm_row(input, i)[j], input.type);
            if (!finite_q(v) ||
                (r->to == W_DOUBLE && !finite_q(real(real_bits(v, W_DOUBLE), W_DOUBLE)))) {
                r->status = NM_OVERFLOW;
                return;
            }
            a[i * n + j] = v;
            if (nm_abs(v) > max)
                max = nm_abs(v);
        }
    }
    if (max)
        for (int i = 0; i < m * n; i++)
            a[i] /= max;
    Q tol = m * power2(r->to == W_QUAD ? -112 : -52);
    int fail = solve ? nm_lu(a, b, n, tol) : nm_qr(a, b, m, n, order, tol);
    if (fail >= 0) {
        r->status = solve ? NM_SINGULAR : NM_RANK;
        nm_index(r, fail);
        return;
    }
    Samples *out = nm_new(r, n);
    for (int i = n; i--;) {
        Total s = {b[i], 0};
        for (int j = i + 1; j < n; j++)
            nm_sum(&s, -a[i * n + j] * b[j]);
        b[i] = nm_total(s) / a[i * n + i];
        out->data[order[i]] = nm_pack(r, b[i] / max, r->to);
        if (r->status)
            return;
    }
    r->result.lo = (Word)out;
}

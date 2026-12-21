/* Matrices keep their row descriptors. Validate all dimensions before
 * traversing the individual values. */
typedef struct {
    Word *data;
    int rows, cols, type, rank;
} Matrix;
static Word *nm_row(Matrix a, int i) { return a.rank == 1 ? a.data : nm_data(a.data[i]); }
static char *nm_count_text(char *p, int n)
{
    if (n >= 10)
        p = nm_count_text(p, n / 10);
    *p++ = '0' + n % 10;
    return p;
}
static void nm_columns(MathRequest *r, int expected, int actual)
{
    Word *message = nm_alloc(r, 40);
    char *begin = (char *)(message + 1), *p = begin;
    *p++ = ' ';
    *p++ = ' ';
    *p++ = '(';
    p = nm_count_text(p, expected);
    *p++ = ' ';
    *p++ = '!';
    *p++ = '=';
    *p++ = ' ';
    p = nm_count_text(p, actual);
    *p++ = ')';
    *message = p - begin;
    r->detail = (Word)message;
}
static Matrix nm_matrix_input(MathRequest *r, int slot)
{
    Word raw = r->arg[slot];
    int n = nm_length(raw);
    Matrix a = {nm_data(raw), 1, n, r->tag[slot], r->rank[slot]};
    if (a.rank == 1)
        return a;
    a.rows = n;
    a.cols = n ? nm_length(a.data[0]) : 0;
    for (int i = 1; i < n; i++)
        if (nm_length(a.data[i]) != a.cols) {
            r->status = NM_SHAPE;
            nm_columns(r, a.cols, nm_length(a.data[i]));
            nm_index(r, i);
            return a;
        }
    if (!n || !a.cols)
        r->status = NM_EMPTY;
    return a;
}
static int nm_check_matrix(MathRequest *r, Matrix a)
{
    for (int i = 0; i < a.rows; i++)
        if (!nm_valid(r, nm_row(a, i), a.cols, a.type)) {
            if (a.rank > 1)
                nm_index(r, i);
            return 0;
        }
    return 1;
}
static void nm_norm_add(Q value, Q *scale, Q *sum)
{
    Q x = nm_abs(value);
    if (x > *scale) {
        Q f = *scale / x;
        *sum = 1 + *sum * f * f;
        *scale = x;
    } else if (x) {
        Q f = x / *scale;
        *sum += f * f;
    }
}
static int nm_cells(MathRequest *r, int m, int n)
{
    if (m && n > 2147483647 / m) {
        r->status = NM_OVERFLOW;
        return 0;
    }
    return 1;
}
typedef struct {
    Total total;
    int64_t exponent;
    int started;
} Products;
static void nm_product(Products *p, Q a, Q b)
{
    if (!a || !b)
        return;
    int64_t e = 0;
    Q u = nm_fraction(a, &e), v = nm_fraction(b, &e);
    if (!p->started) {
        p->exponent = e;
        p->started = 1;
    }
    if (e > p->exponent) {
        int d = p->exponent - e;
        p->total.sum = nm_scale(p->total.sum, d);
        p->total.err = nm_scale(p->total.err, d);
        p->exponent = e;
    }
    nm_sum(&p->total, nm_scale(u * v, e - p->exponent));
}
static Pair nm_inner(Matrix a, Matrix b, int row, int col, int conj)
{
    Products x = {0}, y = {0};
    Word *left = nm_row(a, row);
    for (int j = 0; j < a.cols; j++) {
        Pair u = nm_get_pair(left[j], a.type),
             v = nm_get_pair(b.rank == 1 ? b.data[j] : nm_row(b, j)[col], b.type);
        if (conj)
            u.y = -u.y;
        nm_product(&x, u.x, v.x);
        nm_product(&x, -u.y, v.y);
        nm_product(&y, u.x, v.y);
        nm_product(&y, u.y, v.x);
    }
    return (Pair){nm_scale(nm_total(x.total), x.exponent), nm_scale(nm_total(y.total), y.exponent)};
}
static void nm_matrix(MathRequest *r)
{
    int op = r->op;
    Matrix a = nm_matrix_input(r, 0);
    if (r->status)
        return;
    Matrix b = {0};
    if (r->rank[1]) {
        b = nm_matrix_input(r, 1);
        if (r->status)
            return;
        if (a.cols != (b.rank == 1 ? b.cols : b.rows)) {
            r->status = NM_SHAPE;
            return;
        }
    }
    if (op != NM_TRANSPOSE && (!nm_check_matrix(r, a) || !nm_check_matrix(r, b)))
        return;
    if (op == NM_NORM) {
        Q scale = 0, sum = 0;
        for (int i = 0; i < a.rows; i++)
            for (int j = 0; j < a.cols; j++) {
                Pair z = nm_get_pair(nm_row(a, i)[j], a.type);
                nm_norm_add(z.x, &scale, &sum);
                nm_norm_add(z.y, &scale, &sum);
            }
        nm_result(r, scale * square_root(sum));
        return;
    }
    int m = op == NM_TRANSPOSE ? a.cols : a.rows, n = op == NM_TRANSPOSE ? a.rows
                                                      : b.rank == 1      ? 1
                                                                         : b.cols;
    if (!nm_cells(r, m, n))
        return;
    Samples *out = r->out_rank ? nm_new(r, m) : 0;
    for (int i = 0; i < m; i++) {
        Samples *row = out;
        if (r->out_rank == 2) {
            row = nm_new(r, n);
            row->limit += 24;
            out->data[i] = (Word)row;
        }
        for (int j = 0; j < n; j++) {
            if (op == NM_TRANSPOSE) {
                row->data[j] = nm_row(a, j)[i];
                continue;
            }
            Pair p = nm_inner(a, b, i, j, op == NM_VDOT);
            if (complex_number(r->to))
                r->result = nm_pair(r, p.x, p.y, r->to);
            else
                nm_result(r, p.x);
            if (r->status)
                return;
            if (row)
                row->data[r->out_rank == 2 ? j : i] = nm_box(r, r->result, r->to);
        }
    }
    if (out)
        r->result.lo = (Word)out;
}

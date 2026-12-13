static Word *nm_data(Word x) { return x ? ((Samples *)x)->data : 0; }
static Q nm_gap(Word *a, int j, int t) { return nm_delta(a[j + 1], a[j], t); }
static void nm_calculus(MathRequest *r)
{
    int op = r->op, interp = op == NM_INTERP;
    int n = nm_length(r->arg[interp ? 2 : 0]), ty = r->tag[interp ? 2 : 0], tx = r->tag[1];
    Word *y = nm_data(r->arg[interp ? 2 : 0]), *x = nm_data(r->arg[1]);
    if (op != NM_DIFF && nm_length(r->arg[1]) != n) {
        r->status = NM_SHAPE;
        return;
    }
    if (op != NM_DIFF && !n) {
        r->status = NM_EMPTY;
        return;
    }
    if ((op == NM_GRADIENT || interp) && n < 2) {
        r->status = NM_DOMAIN;
        return;
    }
    if (!nm_valid(r, y, n, ty) || (x && !nm_valid(r, x, n, tx)))
        return;
    if (op == NM_GRADIENT || interp) {
        int down = !interp && nm_less(x[1], x[0], tx);
        for (int j = 1; j < n; j++)
            if (!(down ? nm_less(x[j], x[j - 1], tx) : nm_less(x[j - 1], x[j], tx))) {
                r->status = NM_DOMAIN;
                nm_index(r, j);
                return;
            }
    }
    if (interp) {
        int tq = r->tag[0], many = r->rank[0], count = many ? nm_length(r->arg[0]) : 1;
        Samples *out = many ? nm_new(r, count) : 0;
        Word *queries = many ? nm_data(r->arg[0]) : r->arg;
        for (int j = 0; j < count; j++) {
            WideBits query = nm_unpack(queries[j], tq);
            if (!finite_q(real(query, tq)))
                r->status = NM_FINITE;
            int lo = 0, hi = n - 1;
            while (hi - lo > 1) {
                int mid = lo + (hi - lo) / 2;
                if (nm_diff(query, tq, nm_unpack(x[mid], tx), tx) < 0)
                    hi = mid;
                else
                    lo = mid;
            }
            Q left = nm_diff(query, tq, nm_unpack(x[lo], tx), tx);
            Q right = nm_diff(nm_unpack(x[hi], tx), tx, query, tq);
            if (!r->status && (left < 0 || right < 0))
                r->status = NM_DOMAIN;
            if (!r->status) {
                Q ratio;
                if (left == 0)
                    ratio = 0;
                else if (right == 0)
                    ratio = 1;
                else if (!finite_q(left + right)) {
                    Q q = real(query, tq) / 2, a = nm_read(x[lo], tx) / 2, b = nm_read(x[hi], tx) / 2;
                    ratio = (q - a) / (b - a);
                } else
                    ratio = left / (left + right);
                nm_result(r, nm_lerp(nm_read(y[lo], ty), nm_read(y[hi], ty), ratio));
            }
            if (r->status) {
                if (many)
                    nm_index(r, j);
                return;
            }
            if (many)
                out->data[j] = nm_box(r, r->result, r->to);
        }
        if (out)
            r->result.lo = (Word)out;
        return;
    }
    if (op == NM_TRAPEZOID) {
        Total s = {0};
        for (int j = 0; j < n - 1; j++) {
            Q d = nm_gap(x, j, tx), m = nm_lerp(nm_read(y[j], ty), nm_read(y[j + 1], ty), 0.5);
            if (!m || !d)
                continue;
            if (!finite_q(d)) {
                d = nm_read(x[j + 1], tx) / 2 - nm_read(x[j], tx) / 2;
                m *= 2;
            }
            nm_sum(&s, d * m);
        }
        nm_result(r, nm_total(s));
        return;
    }
    int count = op == NM_DIFF && n ? n - 1 : n;
    Samples *out = nm_new(r, count);
    Q previous = 0, width0 = 0;
    for (int j = 0; j < count; j++) {
        Q value = 0;
        if (op == NM_DIFF)
            value = nm_gap(y, j, ty);
        else if (j == n - 1)
            value = previous;
        else {
            Q width1 = nm_gap(x, j, tx), slope = nm_gap(y, j, ty) / width1;
            value = slope;
            if (j) {
                Q a = nm_abs(width0), b = nm_abs(width1);
                Q weight = a > b ? 1 / (1 + b / a) : (a / b) / (1 + a / b);
                value = nm_lerp(previous, slope, weight);
            }
            previous = slope;
            width0 = width1;
        }
        out->data[j] = nm_pack(r, value, r->to);
        if (r->status) {
            nm_index(r, j);
            return;
        }
    }
    r->result.lo = (Word)out;
}

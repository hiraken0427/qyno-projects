static void sift(double *a, int i, int n) {
    while (i * 2 + 1 < n) {
        int j = 2 * i + 1;
        if (j + 1 < n && a[j + 1] > a[j])
            j++;
        if (a[j] <= a[i])
            break;
        double tmp = a[j];
        a[j] = a[i];
        a[i] = tmp;
        i = j;
    }
}
static double quant(double *a, int n, double f) {
    double k = (n - 1) * f;
    int j = k;
    return j == n - 1 ? a[j] : a[j] * (1 - (k - j)) + a[j + 1] * (k - j);
}
static void statistics(Req *q, Panel *p, Series *s) {
    int n = s->n;
    if (s->kind == BI_PLOT_ERRORBAR) {
        s->width = opt(q, PA_CAP, 6);
        if (!(s->width >= 0 && s->width <= 64)) {
            bad(q);
            return;
        }
        if (q->rank[2] && array(q, 2)->n != (W)n) {
            shape(q);
            return;
        }
        s->aux = reserve(q, n * 8);
        for (int i = 0; i < n; i++) {
            double v = q->rank[2] ? at(q, 2, i) : opt(q, 2, 0), y = s->p[i].y;
            if (!(v >= 0) || !pl_finite(v) || (pl_finite(y) && (!pl_finite(y - v) || !pl_finite(y + v)))) {
                bad(q);
                return;
            }
            s->aux[i] = v;
        }
        return;
    }
    if (s->kind == BI_PLOT_PIE) {
        Arr *names = array(q, PA_LABELS), *colors = array(q, PA_COLORS);
        if (n > 256 || (names && names->n != (W)n) || (colors && colors->n != (W)n)) {
            bad(q);
            return;
        }
        s->colors = reserve(q, n * sizeof(int));
        s->labels = reserve(q, n * 8);
        double max = 0, sum = 0;
        for (int i = 0; i < n; i++) {
            double y = s->p[i].y;
            if (!(y >= 0) || (colors && colors->v[i] > 0xffffff)) {
                bad(q);
                return;
            }
            s->colors[i] = colors ? (int)colors->v[i] : palette(i);
            if (names)
                s->labels[i] = label(q, (Str *)names->v[i]);
            max = bigger(max, y);
        }
        if (!max) {
            bad(q);
            return;
        }
        for (int i = 0; i < n; i++)
            sum += s->p[i].y / max;
        for (int i = 0; i < n; i++)
            s->p[i].y = (s->p[i].y / max) / sum;
        s->where = !q->tag[PA_PERCENT] || q->a[PA_PERCENT];
        return;
    }
    double *v = reserve(q, n * 8), min = 0, max = 0;
    int m = 0;
    for (int i = 0; i < n; i++)
        if (pl_finite(s->p[i].y)) {
            double x = s->p[i].y;
            if (!m || x < min)
                min = x;
            if (!m || x > max)
                max = x;
            v[m++] = x;
        }
    if (s->kind == BI_PLOT_BOX) {
        double w = opt(q, PA_WHISKER, 1.5);
        if (!pl_finite(w) || w < 0) {
            bad(q);
            return;
        }
        for (int i = m / 2; i--;)
            sift(v, i, m);
        for (int i = m - 1; i > 0; i--) {
            double tmp = v[0];
            v[0] = v[i];
            v[i] = tmp;
            sift(v, 0, i);
        }
        s->q1 = quant(v, m, .25);
        s->median = quant(v, m, .5);
        s->q3 = quant(v, m, .75);
        double pad = (s->q3 - s->q1) * w;
        s->lo = v[0];
        s->hi = v[m - 1];
        s->n = m;
        for (int i = 0; i < m; i++) {
            s->p[i] = (Pt){p->count, v[i], i};
            if (v[i] < s->q1 - pad && i + 1 < m)
                s->lo = v[i + 1];
        }
        for (int i = m - 1; i > 0 && v[i] > s->q3 + pad; i--)
            s->hi = v[i - 1];
        return;
    }
    int custom = q->rank[PA_BINS];
    int bins = custom ? (int)array(q, PA_BINS)->n - 1 : q->tag[PA_BINS] ? (int)q->a[PA_BINS] : 10;
    if (bins < 1 || bins > 4096) {
        bad(q);
        return;
    }
    double *edge = s->aux = reserve(q, 8 * (bins + 1));
    s->p = reserve(q, bins * sizeof(Pt));
    s->n = bins;
    if (min == max) {
        min -= .5;
        max += .5;
    }
    for (int i = 0; i <= bins; i++) {
        double t = (double)i / bins;
        edge[i] = custom ? at(q, PA_BINS, i) : min * (1 - t) + max * t;
        if (!pl_finite(edge[i]) || (i && edge[i] <= edge[i - 1])) {
            bad(q);
            return;
        }
        if (i)
            s->p[i - 1].x = edge[i - 1] * .5 + edge[i] * .5;
    }
    int used = 0;
    for (int i = 0; i < m; i++)
        if (v[i] >= edge[0] && v[i] <= edge[bins]) {
            int l = 0, h = bins;
            while (h - l > 1) {
                int k = (l + h) / 2;
                if (edge[k] <= v[i])
                    l = k;
                else
                    h = k;
            }
            s->p[l].y++;
            used++;
        }
    if (!used) {
        empty(q);
        return;
    }
    if (q->a[PA_DENSITY])
        for (int j = 0; j < bins; j++)
            s->p[j].y /= used * (edge[j + 1] - edge[j]);
}

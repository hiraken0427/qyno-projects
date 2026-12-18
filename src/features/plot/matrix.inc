typedef struct Grid {
    int nx, ny, palette, count;
    double *x, *y, *z, *levels, min, max;
} Grid;
static double *grid_axis(Req *q, int slot, int n) {
    if (q->tag[slot] && array(q, slot)->n != (W)n) {
        shape(q);
        return NULL;
    }
    double *v = reserve(q, 8 * n);
    for (int i = 0; i < n; i++) {
        v[i] = q->tag[slot] ? at(q, slot, i) : i;
        if (!pl_finite(v[i]) || (i && v[i] <= v[i - 1])) {
            bad(q);
            return NULL;
        }
    }
    return v;
}
static double boundary(double *v, int n, int i) {
    if (n == 1)
        return v[0] + i - .5;
    if (!i)
        return v[0] + (v[0] - v[1]) * .5;
    if (i == n)
        return v[i - 1] + (v[i - 1] - v[i - 2]) * .5;
    return v[i] * .5 + v[i - 1] * .5;
}
static void grid_add(Req *q, PlotFigure *f, Panel *p) {
    Arr *z = array(q, 0);
    int contour = q->op == BI_PLOT_CONTOUR;
    if ((p->head && p->head->kind == BI_PLOT_POLAR) || p->x.base || p->y.base || p->categories || p->date ||
        (p->head && p->head->kind == BI_PLOT_PIE)) {
        bad(q);
        return;
    }
    if (!z->n) {
        empty(q);
        return;
    }
    W w = ((Arr *)z->v[0])->n, h = z->n;
    if (!w || (contour && (w < 2 || h < 2))) {
        shape(q);
        return;
    }
    if (w > 1048576 / h || w * h > 2000000 - f->points || f->series >= 256) {
        limit(q);
        return;
    }
    Grid *g = reserve(q, sizeof(*g));
    g->nx = w;
    g->ny = h;
    g->palette = choice(q, PA_PALETTE, "viridis gray coolwarm", p->scale ? p->scale->palette : 0);
    g->x = grid_axis(q, PA_X, w);
    g->y = grid_axis(q, PA_Y, h);
    if (q->error)
        return;
    g->z = reserve(q, w * h * 8);
    Axis zrange = {0};
    for (W i = 0; i < h; i++) {
        Arr *r = (Arr *)z->v[i];
        if (r->n != w) {
            shape(q);
            return;
        }
        for (W j = 0; j < w; j++) {
            double v = g->z[i * w + j] = number(q, r->v[j], q->tag[0]);
            if (check_point(q, v, 0))
                extend(&zrange, v);
            if (q->error)
                return;
        }
    }
    if (!zrange.set) {
        empty(q);
        return;
    }
    g->min = opt(q, PA_VMIN, p->scale ? p->scale->min : zrange.min);
    g->max = opt(q, PA_VMAX, p->scale ? p->scale->max : zrange.max);
    if (!pl_finite(g->min) || !pl_finite(g->max) ||
        ((q->tag[PA_VMIN] || q->tag[PA_VMAX]) && g->min >= g->max) ||
        (p->scale &&
         (g->min != p->scale->min || g->max != p->scale->max || g->palette != p->scale->palette))) {
        bad(q);
        return;
    }
    if (contour) {
        int custom = q->rank[PA_LEVELS],
            n = custom ? (int)array(q, PA_LEVELS)->n : (int)opt(q, PA_LEVELS, 10);
        if (n < 1 || n > 256) {
            bad(q);
            return;
        }
        if (w * h * n > 32000000) {
            limit(q);
            return;
        }
        g->count = n;
        g->levels = reserve(q, 8 * n);
        for (int i = 0; i < n; i++) {
            double t = (i + 1.) / (n + 1.);
            g->levels[i] = custom ? at(q, PA_LEVELS, i) : (1 - t) * zrange.min + t * zrange.max;
            if (!pl_finite(g->levels[i]) || (custom && i && g->levels[i] <= g->levels[i - 1])) {
                bad(q);
                return;
            }
        }
    }
    Series *s = reserve(q, sizeof(*s));
    s->kind = q->op;
    s->grid = g;
    s->n = w * h;
    s->weight = 1;
    p->data_x.set = 0;
    if (p->tail)
        p->tail->next = s;
    else
        p->head = s;
    p->tail = s;
    p->count++;
    p->scale = g;
    f->points += w * h;
    f->series++;
}
static void grid_bounds(Draw *d, Series *s) {
    Grid *g = s->grid;
    for (int j = 0; j < 2; j++) {
        double *v = j ? g->y : g->x;
        int n = j ? g->ny : g->nx;
        Axis *a = j ? &d->y : &d->x;
        extend(a, s->kind == BI_PLOT_HEATMAP ? boundary(v, n, 0) : v[0]);
        extend(a, s->kind == BI_PLOT_HEATMAP ? boundary(v, n, n) : v[n - 1]);
    }
}
static int ramp(Grid *g, double t) {
    int colors[] = {0x440154, 0x3b528b, 0x21918c, 0x5ec962, 0xfde725,
                    0,        0xffffff, 0x3b4cc0, 0xdddddd, 0xb40426};
    int a = g->palette == 0 ? 0 : g->palette == 1 ? 5 : 7, n = a == 0 ? 4 : a == 5 ? 1 : 2;
    t = smaller(1, bigger(0, t)) * n;
    int j = smaller(n - 1, (int)t), v = 0;
    t -= j;
    for (int k = 0; k < 24; k += 8)
        v |= pixel(((colors[a + j] >> k) & 255) * (1 - t) + ((colors[a + j + 1] >> k) & 255) * t) << k;
    return v;
}
static void draw_scale(Draw *d, Grid *g) {
    int x = d->left + d->w + 12;
    for (int i = 0; i <= d->h; i++) {
        d->color = ramp(g, 1 - (double)i / d->h);
        raw_line(d, x, d->top + i, x + 12, d->top + i);
    }
    char buf[40];
    d->color = 0x111827;
    format(buf, g->max);
    text(d, x + 16, d->top, buf, 13);
    format(buf, g->min);
    text(d, x + 16, d->top + d->h - 13, buf, 13);
    caption(d, x + 34, d->top - 19, d->p->bar_label, 14);
}
static void grid_draw(Draw *d, Series *s) {
    Grid *g = s->grid;
    int w = g->nx, h = g->ny;
    if (s->kind == BI_PLOT_HEATMAP) {
        for (int i = 0; i < h; i++)
            for (int j = 0; j < w; j++) {
                double z = g->z[i * w + j];
                if (!pl_finite(z))
                    continue;
                d->color = ramp(g, g->min == g->max ? .5 : (z - g->min) / (g->max - g->min));
                boxfill(d, px(d, boundary(g->x, w, j)), py(d, boundary(g->y, h, i)),
                        px(d, boundary(g->x, w, j + 1)), py(d, boundary(g->y, h, i + 1)));
            }
        return;
    }
    for (int k = 0; k < g->count; k++) {
        double v = g->levels[k];
        d->color = ramp(g, g->min == g->max ? .5 : (v - g->min) / (g->max - g->min));
        for (int i = 0; i < h - 1; i++)
            for (int j = 0; j < w - 1; j++) {
                double *p = g->z + i * w + j, z[] = {p[0], p[1], p[w + 1], p[w]}, m = absolute(v);
                int skip = 0;
                for (int a = 0; a < 4; a++) {
                    if (!pl_finite(z[a]))
                        skip = 1;
                    m = bigger(m, absolute(z[a]));
                }
                if (skip || !m)
                    continue;
                int x[4], y[4], n = 0;
                for (int a = 0; a < 4; a++) {
                    int b = (a + 1) % 4;
                    if ((z[a] >= v) == (z[b] >= v))
                        continue;
                    double t = (v / m - z[a] / m) / (z[b] / m - z[a] / m);
                    double u = a == 0   ? t
                               : a == 1 ? 1
                               : a == 2 ? 1 - t
                                        : 0,
                           l = a == 0   ? 0
                               : a == 1 ? t
                               : a == 2 ? 1
                                        : 1 - t;
                    x[n] = px(d, g->x[j] * (1 - u) + g->x[j + 1] * u);
                    y[n] = py(d, g->y[i] * (1 - l) + g->y[i + 1] * l);
                    n++;
                }
                if (n == 4 &&
                    (z[0] / m - v / m) * (z[2] / m - v / m) < (z[1] / m - v / m) * (z[3] / m - v / m)) {
                    int tmp = x[1];
                    x[1] = x[3];
                    x[3] = tmp;
                    tmp = y[1];
                    y[1] = y[3];
                    y[3] = tmp;
                }
                for (int a = 0; a < n; a += 2)
                    if (x[a] != x[a + 1] || y[a] != y[a + 1])
                        stroke(d, x[a], y[a], x[a + 1], y[a + 1]);
            }
    }
}

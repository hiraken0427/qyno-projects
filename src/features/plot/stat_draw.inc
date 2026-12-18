static double sine(double a) {
    double v;
    __asm__("fsin" : "=t"(v) : "0"(a));
    return v;
}
static double cosine(double a) {
    double v;
    __asm__("fcos" : "=t"(v) : "0"(a));
    return v;
}
static void draw_pie(Draw *d, Series *s) {
    int x = d->left + d->w / 2, y = d->top + d->h / 2, r = smaller(d->w, d->h) * .43;
    double a = 0;
    d->weight = 2;
    d->color = 0x111827;
    caption(d, x, d->top - 24, d->p->title, 18);
    for (int pass = 0; pass <= 1; pass++) {
        a = 0;
        for (int i = 0; i < s->n; i++) {
            double f = s->p[i].y, b = a + 6.283185307179586 * f;
            if (!f)
                continue;
            if (!pass) {
                d->color = s->colors[i];
                int count = 1 + (int)((b - a) * r * 1.3);
                for (int j = 0; j <= count; j++) {
                    double t = a + (b - a) * j / count;
                    stroke(d, x, y, x + pixel(r * sine(t)), y - pixel(r * cosine(t)));
                }
            } else {
                int X = x + pixel(.65 * r * sine((a + b) / 2)), Y = y - pixel(.65 * r * cosine((a + b) / 2));
                d->color = 0x111827;
                caption(d, X, Y - 14, s->labels[i], 14);
                if (s->where) {
                    char buf[40];
                    format(buf, pixel(1000 * f) * .1);
                    int n = length(buf);
                    buf[n] = '%';
                    buf[n + 1] = 0;
                    text(d, X - 14, Y, buf, 14);
                }
            }
            a = b;
        }
    }
}
static void draw_stat(Draw *d, Series *s) {
    if (s->kind == BI_PLOT_BOX) {
        int x = px(d, s->p[0].x), a = py(d, s->q1), b = py(d, s->q3), mid = py(d, s->median),
            lo = py(d, s->lo), hi = py(d, s->hi);
        stroke(d, x - 14, a, x + 14, a);
        stroke(d, x - 14, b, x + 14, b);
        stroke(d, x - 14, mid, x + 14, mid);
        stroke(d, x - 14, a, x - 14, b);
        stroke(d, x + 14, a, x + 14, b);
        stroke(d, x, a, x, lo);
        stroke(d, x, b, x, hi);
        stroke(d, x - 8, lo, x + 8, lo);
        stroke(d, x - 8, hi, x + 8, hi);
        for (int i = 0; i < s->n; i++) {
            double y = s->p[i].y;
            if (y < s->lo || y > s->hi)
                mark(d, &(Series){.marker = 1, .size = 2}, x, py(d, y));
        }
        return;
    }
    for (int i = 0; i < s->n; i++) {
        Pt v = s->p[i];
        if (!pl_finite(v.x) || !pl_finite(v.y))
            continue;
        if (s->kind == BI_PLOT_HIST)
            boxfill(d, px(d, s->aux[i]), py(d, v.y), px(d, s->aux[i + 1]) - 1, py(d, 0));
        else {
            int x = px(d, v.x), a = py(d, v.y - s->aux[i]), b = py(d, v.y + s->aux[i]),
                r = pixel(s->width * .5);
            stroke(d, x, a, x, b);
            stroke(d, x - r, a, x + r, a);
            stroke(d, x - r, b, x + r, b);
            mark(d, &(Series){.marker = 1, .size = 3}, x, py(d, v.y));
        }
    }
}

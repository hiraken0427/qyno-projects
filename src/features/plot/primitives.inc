static int clip_edge(double a, double b, double *lo, double *hi) {
    if (!a)
        return b >= 0;
    double t = b / a;
    if (a < 0)
        *lo = bigger(*lo, t);
    else
        *hi = smaller(*hi, t);
    return *lo <= *hi;
}
static double root(double x) {
    double a;
    __asm__("sqrtsd %1,%0" : "=x"(a) : "x"(x));
    return a;
}
static void stroke(Draw *d, int x, int y, int X, int Y) {
    double dx = X - x, dy = Y - y, lo = 0, hi = 1;
    if (d->clip && (!clip_edge(-dx, x - d->left, &lo, &hi) || !clip_edge(dx, d->left + d->w - x, &lo, &hi) ||
                    !clip_edge(-dy, y - d->top, &lo, &hi) || !clip_edge(dy, d->top + d->h - y, &lo, &hi)))
        return;
    if (!d->style) {
        raw_line(d, pixel(x + lo * dx), pixel(y + lo * dy), pixel(x + hi * dx), pixel(y + hi * dy));
        return;
    }
    double dist = root(dx * dx + dy * dy) / d->weight;
    if (!dist)
        return;
    int parts[] = {d->style == 2 ? 1 : 6, d->style == 1 ? 3 : 2, 1, 2}, n = d->style == 3 ? 4 : 2, i = 0;
    double a = lo * dist, b = hi * dist;
    while (a < b) {
        double phase = d->phase;
        i = 0;
        while (i < n - 1 && phase >= parts[i] - 1e-10)
            phase -= parts[i++];
        double c = smaller(a + parts[i] - phase, b);
        if (c <= a)
            break;
        if (!(i & 1))
            raw_line(d, pixel(x + a * dx / dist), pixel(y + a * dy / dist), pixel(x + c * dx / dist),
                     pixel(y + c * dy / dist));
        d->phase += c - a;
        if (d->phase >= (n == 4 ? 11 : parts[0] + parts[1]) - 1e-10)
            d->phase = 0;
        a = c;
    }
}
static void mark(Draw *d, Series *s, int x, int y) {
    int r = s->size;
    if (x < d->left || x > d->left + d->w || y < d->top || y > d->top + d->h)
        return;
    int save = d->style;
    d->style = 0;
    switch (s->marker) {
    case 1:
        dot(d, x, y, r);
        break;
    case 2:
        stroke(d, x - r, y - r, x + r, y - r);
        stroke(d, x + r, y - r, x + r, y + r);
        stroke(d, x + r, y + r, x - r, y + r);
        stroke(d, x - r, y + r, x - r, y - r);
        break;
    case 3:
        stroke(d, x, y - r, x + r, y + r);
        stroke(d, x + r, y + r, x - r, y + r);
        stroke(d, x - r, y + r, x, y - r);
        break;
    case 4:
        stroke(d, x - r, y - r, x + r, y + r);
        stroke(d, x - r, y + r, x + r, y - r);
        break;
    }
    d->style = save;
}
static void caption(Draw *d, int x, int y, Str *s, int size) {
    if (s && s->n)
        text(d, x - s->n * size / 4, y, (char *)s->s, size);
}
static void legend(Draw *d) {
    int l = d->p->legend;
    if (!l)
        return;
    int x = d->left + (l == 2 || l == 3 ? 8 : l == 5 ? d->w + 15 : d->w - 120);
    int y = d->top + 6;
    if (l == 3 || l == 4)
        y += d->h - 20 * d->p->count - 8;
    for (Series *s = d->p->head; s; s = s->next)
        if (s->label && s->label->n) {
            d->color = s->color;
            d->weight = 3;
            stroke(d, x, y + 7, x + 18, y + 7);
            text(d, x + 24, y, (char *)s->label->s, 14);
            y += 20;
        }
}
static void boxfill(Draw *d, int x, int y, int X, int Y) {
    int l = bigger(d->left, smaller(x, X)), r = smaller(d->left + d->w, bigger(x, X));
    int t = bigger(d->top, smaller(y, Y)), b = smaller(d->top + d->h, bigger(y, Y));
    if (l > r || t > b)
        return;
    Req *q = d->q;
    if (q->surface) {
        if (q->surface->svg) {
            attr(q, "<rect x=\"", l);
            attr(q, " y=\"", t);
            attr(q, " width=\"", r - l + 1);
            attr(q, " height=\"", b - t + 1);
            shade(q, " fill=\"#", d->color);
            emit(q, "/>");
        } else
            fill_rgb(q->surface, l, t, r - l + 1, b - t + 1, d->color);
        return;
    }
    for (int i = l; i <= r && b >= t; i++)
        stroke(d, i, t, i, b);
}

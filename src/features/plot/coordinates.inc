static void pad(Axis *a);
static double sine(double a);
static double cosine(double a);
static double root(double x);
static double lg(double x) {
    double v;
    __asm__("fyl2x" : "=t"(v) : "0"(x), "u"(1.) : "st(1)");
    return v;
}
static double scale_value(double base, double x) { return base ? lg(x) / lg(base) : x; }
static double inverse_scale(double base, double x) {
    if (!base)
        return x;
    double t = x * lg(base), e = __builtin_floor(t), v;
    __asm__("f2xm1" : "=t"(v) : "0"(t - e));
    v += 1;
    __asm__("fscale" : "=t"(v) : "0"(v), "u"(e));
    return v;
}
static int scale_ok(Series *s, int vertical) {
    if (s->kind != BI_PLOT_LINE && s->kind != BI_PLOT_STEP && s->kind != BI_PLOT_ERRORBAR &&
        s->kind != BI_PLOT_SCATTER)
        return 0;
    for (int i = 0; i < s->n; i++) {
        Pt v = point(s, i);
        if (!pl_finite(v.x) || !pl_finite(v.y))
            continue;
        if ((vertical ? v.y - (s->aux ? s->aux[i] : 0) : v.x) <= 0)
            return 0;
    }
    return 1;
}
static void set_scale(Req *q, Panel *p) {
    int y = q->op == BI_PLOT_YSCALE;
    Axis *a = y ? &p->y : &p->x;
    int log = choice(q, 0, "linear log", 0);
    if (q->error)
        return;
    double base = opt(q, PA_BASE, 10);
    if (!log) {
        a->base = 0;
        return;
    }
    if (!(base > 1) || !pl_finite(base) || p->date || a->origin.tag || (a->set && a->min <= 0) ||
        (a->n && a->ticks[0] <= 0)) {
        bad(q);
        return;
    }
    for (Series *s = p->head; s; s = s->next)
        if (!scale_ok(s, y)) {
            bad(q);
            return;
        }
    a->base = base;
}
static int coordinates(Req *q, Panel *p, Series *s) {
    if ((p->x.base && !scale_ok(s, 0)) || (p->y.base && !scale_ok(s, 1)) ||
        (p->head && ((p->head->kind == BI_PLOT_POLAR) != (s->kind == BI_PLOT_POLAR)))) {
        bad(q);
        return 0;
    }
    if (s->kind == BI_PLOT_POLAR) {
        for (int i = 0; i < s->n; i++) {
            Pt *v = s->p + i;
            double a = v->x, r = v->y;
            if (absolute(a) > 9e18) {
                bad(q);
                return 0;
            }
            v->x = r * cosine(a);
            v->y = r * sine(a);
        }
    }
    if (s->kind == BI_PLOT_VECTOR) {
        double scale = opt(q, PA_SCALE, 1);
        if (!(scale > 0) || !pl_finite(scale)) {
            bad(q);
            return 0;
        }
        if (array(q, 2)->n != (W)s->n || array(q, 3)->n != (W)s->n) {
            shape(q);
            return 0;
        }
        s->ends = reserve(q, s->n * sizeof(Pt));
        for (int i = 0; i < s->n; i++) {
            Pt *v = s->p + i;
            double a = at(q, 2, i), b = at(q, 3, i);
            if (!check_point(q, a, b)) {
                v->x = a;
                v->y = b;
                continue;
            }
            if (q->a[PA_NORMALIZE] && (a || b)) {
                double m = bigger(absolute(a), absolute(b));
                a /= m;
                b /= m;
                double z = root(a * a + b * b);
                a /= z;
                b /= z;
            }
            Pt u = {v->x + scale * a, v->y + scale * b, i};
            check_point(q, u.x, u.y);
            s->ends[i] = u;
        }
    }
    return !q->error;
}
static void scale_layout(Axis *a, Axis spec) {
    a->base = spec.base;
    a->min = scale_value(a->base, a->min);
    a->max = scale_value(a->base, a->max);
    if (!spec.set)
        pad(a);
}

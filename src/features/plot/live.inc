static void change_series(Req *q, PlotFigure *f, Panel *p) {
    if (q->a[0] >= (W)p->count) {
        fail(q, ERROR_RUNTIME_INDEX, "Series index out of range", "系列の添字が範囲外です");
        return;
    }
    Series *s = p->head;
    for (W i = 0; i < q->a[0]; i++)
        s = s->next;
    if (p->date || (s->kind != BI_PLOT_LINE && s->kind != BI_PLOT_STEP && s->kind != BI_PLOT_SCATTER)) {
        bad(q);
        return;
    }
    p->data_x.set = 0;
    s->order = 0;
    s->reduced_count = 0;
    if (q->op == BI_PLOT_REPLACE) {
        PlotFigure tmp = {0};
        Panel panel = {.x = p->x, .y = p->y, .count = 1};
        q->op = s->kind;
        for (int i = 0; i < 2; i++) {
            q->a[i] = q->a[i + 1];
            q->tag[i] = q->tag[i + 1];
        }
        q->tag[2] = 0;
        add_series(q, &tmp, &panel);
        if (q->error)
            return;
        if (f->points - s->n + tmp.points > 2000000) {
            limit(q);
            return;
        }
        f->points = f->points - s->n + tmp.points;
        s->p = panel.head->p;
        s->n = tmp.points;
        s->start = s->cap = s->limit = s->serial = 0;
        return;
    }
    int bound = s->limit;
    if (q->tag[PA_LIMIT]) {
        int n = (int)q->a[PA_LIMIT];
        if (n < 1 || n > 1000000 || (bound && bound != n)) {
            bad(q);
            return;
        }
        bound = n;
    }
    double x = delta_value(q, p->x.origin, q->a[1], q->tag[1]),
           y = delta_value(q, p->y.origin, q->a[2], q->tag[2]);
    check_point(q, x, y);
    if (q->error)
        return;
    if ((p->x.base && x <= 0) || (p->y.base && y <= 0)) {
        bad(q);
        return;
    }
    if (s->kind == BI_PLOT_STEP && s->n >= 2) {
        double u = point(s, s->n - 2).x, v = point(s, s->n - 1).x;
        if ((v - u) * (x - v) < 0) {
            bad(q);
            return;
        }
    }
    int n = bound && s->n >= bound ? bound : s->n + 1;
    if (f->points - s->n + n > 2000000) {
        limit(q);
        return;
    }
    if (!s->serial)
        s->serial = s->n;
    if (!s->cap || s->limit != bound || s->cap < n) {
        int cap = bound ? bound : smaller(2000000, bigger(8, 2 * n));
        Pt *buf = reserve(q, cap * sizeof(Pt));
        for (int i = 0; i < n - 1; i++)
            buf[i] = point(s, s->n - n + 1 + i);
        s->p = buf;
        s->start = 0;
        s->cap = cap;
        s->limit = bound;
    } else if (n == s->n)
        s->start = (s->start + 1) % s->cap;
    s->p[(s->start + n - 1) % s->cap] = (Pt){x, y, s->serial++};
    f->points = f->points - s->n + n;
    s->n = n;
}

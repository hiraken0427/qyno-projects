static double opt(Req *q, int k, double def) { return q->tag[k] ? number(q, q->a[k], q->tag[k]) : def; }
static Str *strarg(Req *q, int k) { return (Str *)q->a[k]; }
static int equal(Str *s, const char *p) {
    if (!s)
        return 0;
    W i = 0;
    while (i < s->n && p[i] && s->s[i] == p[i])
        i++;
    return i == s->n && !p[i];
}
static int choice(Req *q, int k, const char *items, int def) {
    if (!q->tag[k])
        return def;
    Str *s = strarg(q, k);
    for (int j = 0; *items; j++) {
        W i = 0;
        while (items[i] && items[i] != ' ')
            i++;
        if (i == s->n) {
            W a = 0;
            while (a < i && items[a] == s->s[a])
                a++;
            if (a == i)
                return j;
        }
        items += i;
        if (*items)
            items++;
    }
    bad(q);
    return def;
}
static Str *label(Req *q, Str *s) {
    if (!s)
        return NULL;
    if (s->n > 4096) {
        limit(q);
        return NULL;
    }
    for (W i = 0; i < s->n; i++)
        if (s->s[i] < 32) {
            bad(q);
            return NULL;
        }
    Str *copy = reserve(q, 9 + s->n);
    memcpy(copy, s, 8 + s->n);
    return copy;
}
static int palette(int i) {
    const int colors[] = {0x2563eb, 0xdc2626, 0x059669, 0x9333ea, 0xd97706, 0x0891b2};
    return colors[i % 6];
}
static void style(Req *q, Panel *p, Series *s) {
    int c = q->tag[PA_COLOR] ? (int)q->a[PA_COLOR] : palette(p->count);
    double alpha = opt(q, PA_ALPHA, s->kind == BI_PLOT_AREA ? .35 : 1),
           width = s->kind == BI_PLOT_BAR ? 1 : opt(q, PA_WIDTH, 2);
    s->base = opt(q, PA_BASE, 0);
    s->width = opt(q, PA_WIDTH, .8);
    s->where = choice(q, PA_WHERE, "post pre mid", 0);
    if (!pl_finite(s->base) || !pl_finite(s->width) || s->width <= 0) {
        bad(q);
        return;
    }
    if (c < 0 || c > 0xffffff || !(alpha >= 0 && alpha <= 1 && width > 0 && width <= 64)) {
        bad(q);
        return;
    }
    for (int i = 0; i < 24; i += 8)
        s->color |= (int)(255.5 - (255 - ((c >> i) & 255)) * alpha) << i;
    s->weight = bigger(1, width + .5);
    s->size = 3;
    s->label = label(q, strarg(q, PA_LABEL));
    s->hidden = !alpha;
    s->style = choice(q, PA_STYLE, "solid dash dot dash_dot", 0);
    s->marker = choice(q, PA_MARKER, "none circle square triangle cross", 0);
    if (s->kind == BI_PLOT_SCATTER) {
        double size = opt(q, PA_SIZE, 6);
        if (!(size > 0 && size <= 128) || (!s->marker && q->tag[PA_MARKER])) {
            bad(q);
            return;
        }
        s->size = bigger(1, size * .5 + .5);
        if (!s->marker)
            s->marker = 1;
    }
}
static void configure(Req *q, Panel *p) {
    int op = q->op;
    int yes = !q->tag[PA_ENABLED] || q->a[PA_ENABLED];
    if (op == BI_PLOT_GRID) {
        p->grid = yes;
        return;
    }
    if (op == BI_PLOT_LEGEND) {
        int pos = choice(q, PA_POSITION, "top_right top_left bottom_left bottom_right right", 0);
        if (!q->error)
            p->legend = yes ? pos + 1 : 0;
        return;
    }
    if (op <= BI_PLOT_YLABEL) {
        Str *t = label(q, strarg(q, 0));
        if (!q->error)
            *(op == BI_PLOT_TITLE ? &p->title : op == BI_PLOT_XLABEL ? &p->xlabel : &p->ylabel) = t;
        return;
    }
    Axis *a = op == BI_PLOT_XLIM || op == BI_PLOT_XTICKS ? &p->x : &p->y;
    if (op <= BI_PLOT_YLIM) {
        if (!q->tag[0]) {
            a->set = 0;
            return;
        }
        double lo = delta_value(q, a->origin, q->a[0], q->tag[0]),
               hi = delta_value(q, a->origin, q->a[1], q->tag[1]);
        if (!pl_finite(lo) || !pl_finite(hi) || (a->base && lo <= 0) || lo >= hi) {
            bad(q);
            return;
        }
        a->min = lo;
        a->max = hi;
        a->set = 1;
        return;
    }
    if (a == &p->x && p->categories) {
        bad(q);
        return;
    }
    if (!q->tag[0]) {
        a->n = 0;
        a->labels = NULL;
        a->ticks = NULL;
        return;
    }
    W n = array(q, 0)->n;
    Arr *names = array(q, PA_LABELS);
    if (!n || n > 256 || (names && names->n != n)) {
        bad(q);
        return;
    }
    double *v = reserve(q, n * 8);
    Str **labels = names ? reserve(q, n * 8) : NULL;
    for (W i = 0; i < n; i++) {
        v[i] = delta_value(q, a->origin, array(q, 0)->v[i], q->tag[0]);
        if ((a->base && v[i] <= 0) || !pl_finite(v[i]) || (i && v[i] <= v[i - 1])) {
            bad(q);
            return;
        }
        if (names)
            labels[i] = label(q, (Str *)names->v[i]);
    }
    if (!q->error) {
        a->ticks = v;
        a->n = n;
        a->labels = labels;
    }
}

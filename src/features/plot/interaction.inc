static Arr *record(Req *q, int n) {
    Arr *a = reserve(q, sizeof(*a));
    a->n = a->capacity = n;
    a->v = reserve(q, n * 8);
    return a;
}
static int inside(Draw *d, int x, int y) {
    return x >= d->left && x <= d->left + d->w && y >= d->top && y <= d->top + d->h;
}
/* 0 unknown, +/-1 monotone, 2 unsorted or discontinuous. */
static int point_order(Series *s) {
    if (s->order)
        return s->order;
    int sign = 0;
    for (int i = 0; i < s->n; i++) {
        Pt v = point(s, i);
        if (!pl_finite(v.x) || !pl_finite(v.y))
            return s->order = 2;
        if (i) {
            double u = point(s, i - 1).x;
            if (u != v.x) {
                int cmp = u < v.x ? 1 : -1;
                if (sign && cmp != sign)
                    return s->order = 2;
                sign = cmp;
            }
        }
    }
    return s->order = sign ? sign : 1;
}
static int column_bound(Draw *d, Series *s, double x, int sign) {
    int l = 0, h = s->n;
    while (l < h) {
        int mid = l + (h - l) / 2;
        if (sign * px(d, point(s, mid).x) < x)
            l = mid + 1;
        else
            h = mid;
    }
    return l;
}

static void pick(Draw *d) {
    Req *q = d->q;
    int x = (int)q->a[0], y = (int)q->a[1];
    if (!inside(d, x, y))
        return;
    double radius = opt(q, PA_RADIUS, 6), best = radius * radius;
    int series = -1, k = 0;
    Pt hit = {0};
    for (Series *s = d->p->head; s; s = s->next, k++) {
        if (s->kind != BI_PLOT_LINE && s->kind != BI_PLOT_STEP && s->kind != BI_PLOT_SCATTER &&
            s->kind != BI_PLOT_ERRORBAR)
            continue;
        int sign = point_order(s), first = 0, last = s->n;
        if (sign != 2) {
            first = column_bound(d, s, sign * x - radius, sign);
            last = column_bound(d, s, sign * x + radius + 1, sign);
        }
        for (int i = first; i < last; i++) {
            Pt v = point(s, i);
            if (!pl_finite(v.x) || !pl_finite(v.y))
                continue;
            int X = px(d, v.x), Y = py(d, v.y);
            if (!inside(d, X, Y))
                continue;
            double a = X - x, b = Y - y, z = a * a + b * b;
            if (z < best || (z == best && series != k)) {
                best = z;
                series = k;
                hit = v;
            }
        }
    }
    if (series < 0)
        return;
    hit.x += d->p->x.origin.approx;
    hit.y += d->p->y.origin.approx;
    if (d->p->date)
        hit.x += number(q, (W)&d->p->epoch, W_QUAD);
    Arr *value = record(q, 6), *o = (Arr *)q->result;
    value->v[0] = d->row;
    value->v[1] = d->col;
    value->v[2] = series;
    value->v[3] = hit.index;
    value->v[4] = (Real){.d = hit.x}.bits;
    value->v[5] = (Real){.d = hit.y}.bits;
    o->v[0] = 1;
    o->v[1] = (W)value;
}
static int interact(Draw *d, int polar) {
    Req *q = d->q;
    Panel *p = d->p;
    PlotFigure *f = d->f;
    double initial = d->x.max - d->x.min;
    if (p->zoom) {
        d->x.min = p->xmin;
        d->x.max = p->xmax;
        d->y.min = p->ymin;
        d->y.max = p->ymax;
    }
    if (q->op == BI_PLOT_PICK) {
        pick(d);
        return 1;
    }
    if (q->op != BI_PLOT_UPDATE)
        return 0;
    if (polar || p->categories)
        return 1;
    GuiRuntime *g = q->window;
    GuiInput *in = &g->input;
    int live = q->a[2] && q->a[3], x = in->mouse_x, y = in->mouse_y, id = d->row * f->cols + d->col + 1;
    if (!in->buttons[GUI_BUTTON_left] || !in->focused)
        f->drag = 0;
    if (!inside(d, x, y) || !in->mouse_inside) {
        if (f->drag == id)
            f->drag = 0;
        return 1;
    }
    int down = live ? in->frame.mouse_pressed[GUI_BUTTON_left]
                    : (g->event.kind == GUI_EVENT_mouse_down && g->event.button == GUI_BUTTON_left);
    if (down && g->kernel && g->lookup) {
        W(__attribute__((ms_abi)) * lookup)(W, const char *) = (void *)g->lookup;
        W(__attribute__((ms_abi)) * clock)(void) = (void *)lookup(g->kernel, "GetTickCount64");
        unsigned(__attribute__((ms_abi)) * delay)(void) = (void *)lookup(g->user, "GetDoubleClickTime");
        if (clock && delay) {
            W now = clock();
            if (f->click_time && f->click_panel == id && now - f->click_time <= delay() &&
                absolute(x - f->click_x) <= 4 && absolute(y - f->click_y) <= 4) {
                p->zoom = f->drag = 0;
                f->click_time = 0;
                return 1;
            }
            f->click_time = now;
            f->click_panel = id;
            f->click_x = x;
            f->click_y = y;
        }
    }
    if (live ? in->frame.key_pressed[GUI_KEY_r]
             : g->event.kind == GUI_EVENT_key_down && g->event.key == GUI_KEY_r) {
        p->zoom = f->drag = 0;
        return 1;
    }
    int wheel = live ? in->frame.wheel_y : g->event.kind == GUI_EVENT_mouse_wheel ? (int)g->event.wheel_y : 0;
    double scale = 1, dx = 0, dy = 0;
    if (wheel) {
        int steps = smaller(64, bigger(1, absolute(wheel) / 120));
        while (steps--)
            scale *= wheel > 0 ? 1 / 1.2 : 1.2;
    }
    if (in->buttons[GUI_BUTTON_left] && in->focused) {
        if (f->drag == id) {
            dx = (double)(f->mouse_x - x) / d->w;
            dy = (double)(y - f->mouse_y) / d->h;
        }
        f->drag = id;
        f->mouse_x = x;
        f->mouse_y = y;
    }
    if (!wheel && !dx && !dy)
        return 1;
    double w = d->x.max - d->x.min, h = d->y.max - d->y.min;
    if (scale * w < initial * 1e-6 || scale * w > initial * 100)
        return 1;
    double a = d->x.min + ((x - d->left) * (1 - scale) / d->w + dx) * w;
    double b = d->y.min + ((d->top + d->h - y) * (1 - scale) / d->h + dy) * h;
    if (pl_finite(a) && pl_finite(b) && pl_finite(a + w * scale) && pl_finite(b + h * scale) &&
        a + w * scale > a && b + h * scale > b) {
        p->zoom = 1;
        p->xmin = a;
        p->xmax = a + w * scale;
        p->ymin = b;
        p->ymax = b + h * scale;
    }
    return 1;
}
/* Keep first, minimum, maximum and last in original order per screen column. */
static int reduce_line(Draw *d, Series *s) {
    if (s->kind != BI_PLOT_LINE || s->marker || s->n < 4 * d->w || (d->q->surface && d->q->surface->svg))
        return 0;
    int sign = point_order(s);
    if (sign == 2)
        return 0;
    if (!s->reduced_count || s->reduced_width != d->w || s->reduced_min != d->x.min ||
        s->reduced_max != d->x.max || s->reduced_base != d->x.base) {
        int first = column_bound(d, s, sign > 0 ? d->left : -(d->left + d->w), sign);
        int last = column_bound(d, s, (sign > 0 ? d->left + d->w : -d->left) + 1, sign);
        if (first)
            first--;
        if (last < s->n)
            last++;
        int cap = (d->w + 3) * 4;
        if (cap > s->reduced_capacity) {
            s->reduced_capacity = cap;
            s->reduced = reserve(d->q, cap * sizeof(int));
        }
        int n = 0;
        for (int i = first; i < last;) {
            int low = i, high = i, x = px(d, point(s, i).x), j = i + 1;
            while (j < last && px(d, point(s, j).x) == x) {
                double y = point(s, j).y;
                if (y < point(s, low).y)
                    low = j;
                if (y > point(s, high).y)
                    high = j;
                j++;
            }
            int idx[] = {i, low < high ? low : high, low < high ? high : low, j - 1};
            for (int k = 0; k < 4; k++)
                if (!n || idx[k] != s->reduced[n - 1]) {
                    if (n >= cap)
                        return 0;
                    s->reduced[n++] = idx[k];
                }
            i = j;
        }
        s->reduced_count = n;
        s->reduced_width = d->w;
        s->reduced_min = d->x.min;
        s->reduced_max = d->x.max;
        s->reduced_base = d->x.base;
    }
    int X = 0, Y = 0;
    for (int k = 0; k < s->reduced_count; k++) {
        Pt v = point(s, s->reduced[k]);
        int x = px(d, v.x), y = py(d, v.y);
        if (k)
            stroke(d, X, Y, x, y);
        X = x;
        Y = y;
    }
    return 1;
}

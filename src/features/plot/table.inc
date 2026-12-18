#include "../time/time_runtime.h"
static WideBits wide_op(Req *q, int op, int ty, int from, WideBits a, WideBits b) {
    WideRequest r = {.op = op, .ty = ty, .from = from, .a = a, .b = b};
    q->wide(&r);
    if (r.status)
        bad(q);
    return r.out;
}
static WideBits real_quad(Req *q, double v) {
    return wide_op(q, W_CONVERT, W_QUAD, W_DOUBLE, (WideBits){(Real){.d = v}.bits, 0}, (WideBits){0});
}
static int time_op(Req *q, TimeRequest *r) {
    WideRequest w = {.op = W_TIME, .input = (const char *)r};
    q->wide(&w);
    return !w.status;
}
static void date_label(Draw *d, double v, char *buf) {
    Req *q = d->q;
    Panel *p = d->p;
    const char *fmt = p->pattern                    ? (char *)p->pattern->s
                      : d->x.max - d->x.min < 86400 ? "%m-%d %H:%M:%S"
                                                    : "%Y-%m-%d";
    TimeRequest t = {
        .op = T_FORMAT, .pattern = fmt, .pattern_length = length(fmt), .buffer = buf, .capacity = 255};
    t.args[0] = wide_op(q, W_ADD, W_QUAD, W_QUAD, p->epoch, real_quad(q, v));
    t.args[2] = real_quad(q, p->offset);
    if (!time_op(q, &t) || t.used < 0 || t.used > 255) {
        bad(q);
        buf[0] = 0;
        return;
    }
    buf[t.used] = 0;
}
static int column_id(Req *q, Arr *h, int slot) {
    if (q->tag[slot] != PT_STRING)
        return (int)q->a[slot];
    Str *name = strarg(q, slot);
    int match = -1;
    for (W i = 0; i < h->n; i++)
        if (equal((Str *)h->v[i], (char *)name->s)) {
            if (match >= 0)
                return -1;
            match = i;
        }
    return match;
}
static int read_num(Req *q, Str *s, W *out) {
    WideRequest w = {.op = W_READ, .ty = W_DOUBLE, .input = (const char *)s->s, .length = s->n};
    q->wide(&w);
    if (w.status || (W)w.used != s->n)
        return 0;
    *out = w.out.lo;
    return 1;
}
static void cell_error(Req *q, int i, int j) {
    char a[40], b[40];
    format(a, i);
    format(b, j);
    char msg[150];
    int k = 0;
    const char *parts[] = {q->jp ? "表の値が不正です 行 " : "Invalid table value at row ", a,
                           q->jp ? " 列 " : ", column ", b};
    for (int m = 0; m < 4; m++)
        for (const char *p = parts[m]; *p; p++)
            msg[k++] = *p;
    msg[k] = 0;
    fail(q, ERROR_PLOT_ARGUMENT, msg, msg);
}
static void table_series(Req *q, PlotFigure *f, Panel *p) {
    int direct = q->tag[0] == PT_DATE, hist = q->op == BI_PLOT_HIST;
    Arr *src = array(q, 0), *rows = direct ? src : (Arr *)src->v[1],
        *header = direct ? NULL : (Arr *)src->v[0];
    int a = direct ? 0 : column_id(q, header, hist ? PA_COLUMN : PA_X),
        b = hist || direct ? 0 : column_id(q, header, PA_Y);
    int kind = direct ? 1 : choice(q, PA_X_TYPE, "number datetime category", 0);
    int missing = choice(q, PA_MISSING, "error skip gap", 0);
    if ((kind == 1 && (p->x.base || p->y.base)) || a < 0 || b < 0 || (!direct && !hist && a == b) ||
        (kind == 2 && q->op != BI_PLOT_BAR) || (kind == 1 && q->op == BI_PLOT_BAR) ||
        (missing == 2 && q->op != BI_PLOT_LINE) || (p->count && p->date != (kind == 1))) {
        bad(q);
        return;
    }
    if (direct && array(q, 1)->n != rows->n) {
        shape(q);
        return;
    }
    if (rows->n > 2000000) {
        limit(q);
        return;
    }
    Arr x = {.v = reserve(q, 8 * (rows->n + 1))}, y = {.v = reserve(q, 8 * (rows->n + 1))};
    W *ids = reserve(q, 8 * (rows->n + 1));
    int origin = p->date, offset = p->offset;
    WideBits epoch = p->epoch;
    for (W i = 0; i < rows->n; i++) {
        Arr *r = (Arr *)rows->v[i];
        if (!direct && (r->n <= (W)a || (!hist && r->n <= (W)b))) {
            shape(q);
            return;
        }
        Str *sx = direct ? NULL : (Str *)r->v[a], *sy = direct || hist ? NULL : (Str *)r->v[b];
        int gap = !direct && (!sx->n || (sy && !sy->n));
        if (gap && !missing) {
            cell_error(q, i, !sx->n ? a : b);
            return;
        }
        W u = 0, v = 0;
        if (sy && sy->n && !read_num(q, sy, &v)) {
            cell_error(q, i, b);
            return;
        }
        if (kind == 1 && (direct || sx->n)) {
            TimeRequest t = {0};
            if (direct) {
                W *z = r->v;
                t.op = T_TO_TIMESTAMP;
                t.date = (TimeDate){z[0], z[1], z[2], z[3], z[4], *(WideBits *)z[5], z[6]};
            } else {
                t.op = T_PARSE_DATETIME;
                t.text = (const char *)sx->s;
                t.length = sx->n;
            }
            if (!time_op(q, &t)) {
                cell_error(q, i, a);
                return;
            }
            if (!origin && !gap) {
                epoch = t.out;
                origin = 1;
                if (!p->zone)
                    offset = t.date.offset_minutes;
            }
            WideBits diff = wide_op(q, W_SUB, W_QUAD, W_QUAD, t.out, epoch);
            u = wide_op(q, W_CONVERT, W_DOUBLE, W_QUAD, diff, (WideBits){0}).lo;
        } else if (kind == 2)
            u = (W)sx;
        else if (sx->n && !read_num(q, sx, &u)) {
            cell_error(q, i, a);
            return;
        }
        if (gap && missing == 1)
            continue;
        if (gap)
            u = v = 0x7ff8000000000000ULL;
        ids[x.n] = i;
        x.v[x.n++] = u;
        y.v[y.n++] = v;
    }
    if (q->error)
        return;
    q->tag[0] = kind == 2 ? PT_STRING : W_DOUBLE;
    q->a[0] = (W)&x;
    if (!hist && !direct) {
        q->tag[1] = W_DOUBLE;
        q->a[1] = (W)&y;
    }
    add_series(q, f, p);
    if (q->error)
        return;
    if (!hist)
        for (W i = 0; i < x.n; i++)
            p->tail->p[i].index = ids[i];
    p->date = kind == 1;
    p->epoch = epoch;
    p->offset = offset;
}

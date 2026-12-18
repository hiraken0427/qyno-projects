/* Freestanding drawing engine. All persistent data is in managed blocks. */
#include <dlfcn.h>
#include "qyc.h"
#include "plot_runtime.h"
/* Read by build.py before the linker discards this section. */
const unsigned int plot_ids[] __attribute__((section(".plot_ids"))) = {
#define PLOT_API(id, name, lo, hi, opt) BI_PLOT_##id,
#include "plot_api.def"
#undef PLOT_API
};

typedef PlotRequest Req;
typedef PlotWord W;
typedef PlotString Str;
typedef PlotArray Arr;
typedef union {
    double d;
    W bits;
} Real;
typedef struct {
    double x, y;
    W index;
} Pt;
typedef struct {
    int tag;
    WideBits raw;
    double approx;
} Origin;
typedef struct Series {
    struct Series *next;
    Pt *p;
    int order, *reduced, reduced_capacity, reduced_count, reduced_width;
    double reduced_min, reduced_max, reduced_base;
    W serial;
    int start, cap, limit, hidden;
    int kind, n, color, weight, style, marker, size;
    Str *label;
    int where;
    double base, width;
    double *aux, q1, median, q3, lo, hi;
    Pt *ends;
    struct Grid *grid;
    int *colors;
    Str **labels;
} Series;
typedef struct {
    Origin origin;
    double min, max, base;
    int set, n;
    double *ticks;
    Str **labels;
} Axis;
typedef struct {
    Series *head, *tail;
    int count, grid, legend;
    struct Grid *scale;
    int bar;
    Str *bar_label;
    int zoom;
    double xmin, xmax, ymin, ymax;
    int categories, date, offset, zone;
    Str *pattern;
    WideBits epoch;
    Axis data_x, data_y;
    Axis x, y;
    Str *title, *xlabel, *ylabel;
} Panel;
struct PlotFigure {
    Panel *panel;
    int selected, rows, cols;
    W points, series, frame;
    W click_time;
    int click_x, click_y, click_panel;
    int disabled, drag, mouse_x, mouse_y;
};
typedef struct {
    Req *q;
    Panel *p;
    Axis x, y;
    PlotFigure *f;
    int row, col;
    int left, top, w, h;
    int color, weight, style, clip, small;
    double phase;
} Draw;
void *memset(void *p, int c, size_t n) {
    for (size_t i = 0; i < n; i++)
        ((unsigned char *)p)[i] = c;
    return p;
}
void *memcpy(void *p, const void *v, size_t n) {
    for (size_t i = 0; i < n; i++)
        ((unsigned char *)p)[i] = ((const unsigned char *)v)[i];
    return p;
}
static void *reserve(Req *q, W n) { return memset(q->net.allocate(&q->net, n), 0, n); }
static int length(const char *s) {
    int n = 0;
    while (s[n])
        n++;
    return n;
}
static Str *string(Req *q, const char *s) {
    int n = length(s);
    Str *p = reserve(q, 9 + n);
    p->n = n;
    memcpy(p->s, s, n);
    return p;
}
static void fail(Req *q, int code, const char *en, const char *jp) {
    if (!q->error) {
        q->error = code;
        q->message = string(q, q->jp ? jp : en);
    }
}
static void bad(Req *q) { fail(q, ERROR_PLOT_ARGUMENT, "Invalid plot argument", "グラフの引数が不正です"); }
static void empty(Req *q) {
    fail(q, ERROR_RUNTIME_EMPTY_COLLECTION, "No data to plot", "描画するデータがありません");
}
static void limit(Req *q) {
    fail(q, ERROR_PLOT_LIMIT, "Plot size limit exceeded", "グラフの上限を超えました");
}
static void shape(Req *q) {
    fail(q, ERROR_SHAPE_MISMATCH, "Plot dimensions do not match", "グラフの要素数が一致しません");
}
static int pl_finite(double x) { return __builtin_isfinite(x); }
static double absolute(double x) { return __builtin_fabs(x); }
static double smaller(double a, double b) { return a < b ? a : b; }
static double bigger(double a, double b) { return a > b ? a : b; }
static double number(Req *q, W raw, int t) {
    if (t == W_DOUBLE)
        return (Real){.bits = raw}.d;
    if (t == -32)
        return (int)raw;
    if (t == -64)
        return (int64_t)raw;
    WideRequest a = {.op = W_CONVERT, .ty = W_DOUBLE, .from = t};
    a.a = t == 128 || t == -128 || t == W_QUAD ? *(WideBits *)raw : (WideBits){raw, 0};
    q->wide(&a);
    return (Real){.bits = a.out.lo}.d;
}
static Arr *array(Req *q, int k) { return (Arr *)q->a[k]; }
static double at(Req *q, int k, int i) { return number(q, array(q, k)->v[i], q->tag[k]); }
static int check_point(Req *q, double x, double y) {
    if (__builtin_isinf(x) || __builtin_isinf(y))
        fail(q, ERROR_RUNTIME_NON_FINITE_VALUE, "Infinite plot value", "無限大は描画できません");
    return pl_finite(x) && pl_finite(y);
}
#include "precision.inc"
#include "style.inc"
#include "statistics.inc"
static Pt point(Series *s, int i);
#include "coordinates.inc"
static void add_series(Req *q, PlotFigure *f, Panel *p) {
    if (p->head && (p->head->kind == BI_PLOT_PIE || q->op == BI_PLOT_PIE)) {
        bad(q);
        return;
    }
    int pair = q->tag[1] != 0;
    Arr *a = array(q, 0);
    W n = a->n;
    if (pair && array(q, 1)->n != n) {
        shape(q);
        return;
    }
    if (!n) {
        empty(q);
        return;
    }
    if (n > 2000000 - f->points || f->series >= 256) {
        limit(q);
        return;
    }
    Series *s = reserve(q, sizeof(*s));
    s->kind = q->op;
    s->n = n;
    style(q, p, s);
    if (q->error)
        return;
    int cat = q->tag[0] == PT_STRING;
    if (cat && n > 256) {
        limit(q);
        return;
    }
    if (p->count && p->categories != cat) {
        shape(q);
        return;
    }
    if (cat && p->categories && p->x.n != (int)n) {
        shape(q);
        return;
    }
    Str **labels = cat ? reserve(q, n * 8) : NULL;
    double *loc = cat ? reserve(q, n * 8) : NULL;
    Origin ox = p->x.origin, oy = p->y.origin;
    int line = s->kind == BI_PLOT_LINE || s->kind == BI_PLOT_SCATTER || s->kind == BI_PLOT_STEP;
    if (!line && (ox.tag || oy.tag)) {
        bad(q);
        return;
    }
    if (!p->count && line) {
        if (pair && !p->x.base && !p->x.set && !p->x.n)
            choose_origin(q, &ox, 0);
        if (!p->y.base && !p->y.set && !p->y.n)
            choose_origin(q, &oy, pair);
    }
    int direction = 0;
    s->p = reserve(q, n * sizeof(Pt));
    int count = 0;
    for (int i = 0; i < s->n; i++) {
        if (cat) {
            loc[i] = i;
            labels[i] = label(q, (Str *)a->v[i]);
            if (q->error)
                return;
            if (p->categories && !equal(labels[i], (char *)p->x.labels[i]->s)) {
                shape(q);
                return;
            }
        }
        double x = pair && !cat ? delta_value(q, ox, a->v[i], q->tag[0]) : i - ox.approx;
        double y = delta_value(q, oy, array(q, pair)->v[i], q->tag[pair]);
        count += check_point(q, x, y);
        s->p[i] = (Pt){x, y, i};
        if (q->error)
            return;
        if (i && (s->kind == BI_PLOT_AREA || s->kind == BI_PLOT_STEP)) {
            Pt v = s->p[i - 1];
            if (!pl_finite(x) || !pl_finite(y) || !pl_finite(v.x) || !pl_finite(v.y))
                direction = 0;
            else if (x != v.x) {
                int dir = x > v.x ? 1 : -1;
                if (direction && dir != direction) {
                    bad(q);
                    return;
                }
                direction = dir;
            }
        }
    }
    if (!count) {
        empty(q);
        return;
    }
    if (s->kind >= BI_PLOT_HIST && s->kind <= BI_PLOT_PIE) {
        statistics(q, p, s);
        if (q->error)
            return;
        n = s->n;
        if (n > 2000000 - f->points) {
            limit(q);
            return;
        }
    }
    if (!coordinates(q, p, s))
        return;
    if (cat) {
        p->x.n = n;
        p->x.labels = labels;
        p->x.ticks = loc;
        p->categories = 1;
    }
    p->x.origin = ox;
    p->y.origin = oy;
    p->data_x.set = 0;
    if (p->tail)
        p->tail->next = s;
    else
        p->head = s;
    p->tail = s;
    p->count++;
    f->series++;
    f->points += n;
}
static Pt point(Series *s, int i) { return s->p[s->start ? (s->start + i) % s->cap : i]; }
#include "live.inc"
static void extend(Axis *a, double v) {
    if (!a->set || v < a->min)
        a->min = v;
    if (!a->set || v > a->max)
        a->max = v;
    a->set = 1;
}
static void pad(Axis *a) {
    double m = a->min == a->max ? bigger(1, absolute(a->min) * .05) : a->max * .05 - a->min * .05;
    if (pl_finite(a->min - m))
        a->min -= m;
    if (pl_finite(a->max + m))
        a->max += m;
}
static int pixel(double x) {
    return x > 10000000 ? 10000000 : x < -10000000 ? -10000000 : (int)(x + (x < 0 ? -.5 : .5));
}
static double ratio(Axis a, double v) {
    double z = a.max - a.min;
    return !pl_finite(z) ? (v * .5 - a.min * .5) / (a.max * .5 - a.min * .5) : (v - a.min) / z;
}
static int px(Draw *d, double x) { return d->left + pixel(d->w * ratio(d->x, scale_value(d->p->x.base, x))); }
static int py(Draw *d, double y) {
    return d->top + d->h - pixel(d->h * ratio(d->y, scale_value(d->p->y.base, y)));
}
#include "surface.inc"
static void gui_cmd(Draw *d, int op, W *a) {
    Req *q = d->q;
    if (!q->error && q->gui(q->window, op, a, 0, 0, 0))
        fail(q, ERROR_PLOT_RENDER, "Drawing failed", "グラフを描画できません");
}
static void raw_line(Draw *d, int x, int y, int X, int Y) {
    if (d->q->surface) {
        out_line(d, x, y, X, Y);
        return;
    }
    W a[] = {x, y, X, Y, d->color, d->weight};
    gui_cmd(d, GUI_LINE, a);
}

static void dot(Draw *d, int x, int y, int radius) {
    if (d->q->surface) {
        out_circle(d, x, y, radius);
        return;
    }
    W a[] = {x, y, radius, d->color, 1};
    gui_cmd(d, GUI_CIRCLE, a);
}
static void text(Draw *d, int x, int y, const char *s, int size) {
    const char *utf = s;
    uint16_t t[4097];
    int i = 0;
    while (*s && i < 4095) {
        unsigned u = (unsigned char)*s++;
        if (u >= 192) {
            int n = u < 224 ? 1 : u < 240 ? 2 : 3;
            u &= 127 >> (n + 1);
            while (n-- && *s)
                u = (u << 6) | (*s++ & 63);
        }
        if (u > 65535) {
            u -= 65536;
            t[i++] = 0xd800 + (u >> 10);
            u = 0xdc00 + (u & 1023);
        }
        t[i++] = u;
    }
    t[i] = 0;
    if (d->q->surface) {
        out_text(d, x, y, utf, t, i, size);
        return;
    }
    W a[] = {x, y, (W)t, d->color, size};
    gui_cmd(d, GUI_TEXT, a);
}
static void format(char *s, double v) {
    if (!pl_finite(v)) {
        *s = 0;
        return;
    }
    if (v < 0) {
        *s++ = '-';
        v = -v;
    }
    int exp = 0;
    if (v && (v < .001 || v >= 1e6)) {
        while (v >= 10) {
            v /= 10;
            exp++;
        }
        while (v < 1) {
            v *= 10;
            exp--;
        }
    }
    W u = (W)(v * 1000000 + .5);
    char b[32];
    int n = 0;
    do {
        b[n++] = '0' + u % 10;
        u /= 10;
    } while (u || n < 7);
    while (n) {
        *s++ = b[--n];
        if (n == 6)
            *s++ = '.';
    }
    while (s[-1] == '0')
        s--;
    if (s[-1] == '.')
        s--;
    if (exp) {
        *s++ = 'e';
        if (exp < 0) {
            *s++ = '-';
            exp = -exp;
        }
        while (exp) {
            b[n++] = '0' + exp % 10;
            exp /= 10;
        }
        while (n)
            *s++ = b[--n];
    }
    *s = 0;
}
#include "primitives.inc"
#include "stat_draw.inc"
#include "table.inc"
static void ticks(Draw *d, int vertical) {
    Axis a = vertical ? d->y : d->x;
    int n = smaller(10, bigger(2, (vertical ? d->h : d->w) / 90));
    double span = a.max / n - a.min / n;
    if (!(span > 0) || !pl_finite(span))
        return;
    double step = 1;
    while (step < span && step < 1e307)
        step *= 10;
    while (step * .1 >= span)
        step *= .1;
    if (step * .2 >= span)
        step *= .2;
    else if (step * .25 >= span)
        step *= .25;
    else if (step * .5 >= span)
        step *= .5;
    if (a.base && !a.n)
        step = bigger(1, __builtin_ceil(step));
    double first = __builtin_ceil(a.min / step);
    if (!pl_finite(first))
        return;
    for (int i = 0; i < (a.n ? a.n : 16); i++) {
        double v = a.n ? a.ticks[i] : (first + i) * step;
        if (a.base && a.n)
            v = scale_value(a.base, v);
        if (v < a.min)
            continue;
        if (!pl_finite(v) || v > a.max)
            break;
        if (a.base) {
            v = inverse_scale(a.base, v);
            if (!pl_finite(v) || !v)
                continue;
        }
        char buf[40];
        format(buf, v);
        const char *label = a.labels ? (char *)a.labels[i]->s : buf;
        char datebuf[256];
        if (!vertical && d->p->date && !a.labels) {
            date_label(d, v, datebuf);
            label = datebuf;
        }
        if (d->p->grid) {
            d->color = 0xe5e7eb;
            if (vertical)
                stroke(d, d->left, py(d, v), d->left + d->w, py(d, v));
            else
                stroke(d, px(d, v), d->top, px(d, v), d->top + d->h);
            d->color = 0x111827;
        }
        if (vertical) {
            int y = py(d, v);
            stroke(d, d->left - 4, y, d->left, y);
            text(d, d->left - 59, y - 7, label, 13);
        } else {
            int x = px(d, v);
            stroke(d, x, d->top + d->h, x, d->top + d->h + 4);
            text(d, x - 10, d->top + d->h + 6, label, 13);
        }
    }
}
#include "matrix.inc"
#include "axes.inc"
#include "interaction.inc"
static void render(Draw *d) {
    Panel *p = d->p;
    if (!p->head)
        return;
    if (p->head->kind == BI_PLOT_PIE) {
        if (d->q->op != BI_PLOT_UPDATE && d->q->op != BI_PLOT_PICK)
            draw_pie(d, p->head);
        return;
    }
    if (p->data_x.set) {
        d->x = p->data_x;
        d->y = p->data_y;
    } else {
        for (Series *s = p->head; s; s = s->next)
            for (int i = 0; i < s->n; i++) {
                if (s->grid) {
                    grid_bounds(d, s);
                    break;
                }
                Pt v = point(s, i);
                if (!pl_finite(v.x) || !pl_finite(v.y))
                    continue;
                extend(&d->x, v.x);
                extend(&d->y, v.y);
                if (s->ends) {
                    extend(&d->x, s->ends[i].x);
                    extend(&d->y, s->ends[i].y);
                }
                if (s->kind == BI_PLOT_HIST) {
                    extend(&d->x, s->aux[0]);
                    extend(&d->x, s->aux[s->n]);
                    extend(&d->y, 0);
                }
                if (s->kind == BI_PLOT_ERRORBAR) {
                    extend(&d->y, v.y - s->aux[i]);
                    extend(&d->y, v.y + s->aux[i]);
                }
                if (s->kind == BI_PLOT_BAR || s->kind == BI_PLOT_AREA)
                    extend(&d->y, s->base);
                if (s->kind == BI_PLOT_BAR) {
                    extend(&d->x, v.x - s->width * .5);
                    extend(&d->x, v.x + s->width * .5);
                }
            }

        p->data_x = d->x;
        p->data_y = d->y;
    }
    if (p->x.set)
        d->x = p->x;
    else {
        d->x.n = p->x.n;
        d->x.labels = p->x.labels;
        d->x.ticks = p->x.ticks;
    }
    if (p->y.set)
        d->y = p->y;
    else {
        d->y.n = p->y.n;
        d->y.labels = p->y.labels;
        d->y.ticks = p->y.ticks;
    }
    scale_layout(&d->x, p->x);
    scale_layout(&d->y, p->y);
    int polar = p->head->kind == BI_PLOT_POLAR;
    if (interact(d, polar))
        return;
    for (int vertical = 0; vertical < 2; vertical++) {
        Origin o = vertical ? p->y.origin : p->x.origin;
        if (o.tag) {
            char buf[256] = "offset ";
            WideRequest out = {.op = W_FORMAT, .ty = o.tag, .a = o.raw, .buffer = buf + 7, .length = 248};
            d->q->wide(&out);
            d->color = 0x111827;
            if (!out.status)
                text(d, d->left + 5, vertical ? d->top + 2 : d->top + d->h - 17, buf, 12);
        }
    }
    if (polar)
        polar_layout(d);
    d->color = 0x111827;
    caption(d, d->left + d->w / 2, d->top - 25, p->title, 18);
    caption(d, d->left + d->w / 2, d->top + d->h + 25, p->xlabel, 14);
    caption(d, d->left - 28, d->top - 21, p->ylabel, 14);
    if (!polar) {
        d->color = 0x111827;
        d->weight = 1;
        if (!d->small) {
            ticks(d, 0);
            ticks(d, 1);
        }
        stroke(d, d->left, d->top, d->left, d->top + d->h);
        stroke(d, d->left, d->top + d->h, d->left + d->w, d->top + d->h);
    }
    for (Series *s = p->head; s; s = s->next) {
        if (s->hidden)
            continue;
        d->color = s->color;
        d->weight = s->weight;
        d->style = s->style;
        d->phase = 0;
        d->clip = 1;
        int prev = 0, X = 0, Y = 0;
        if (s->grid) {
            grid_draw(d, s);
            continue;
        }
        if (s->kind >= BI_PLOT_HIST && s->kind <= BI_PLOT_ERRORBAR) {
            draw_stat(d, s);
            continue;
        }
        if (reduce_line(d, s))
            continue;
        for (int i = 0; i <= s->n; i++) {
            if (i == s->n || !pl_finite(point(s, i).x) || !pl_finite(point(s, i).y)) {
                if (prev == 1 && s->kind == BI_PLOT_LINE)
                    mark(d, &(Series){.marker = 1, .size = 2}, X, Y);
                prev = 0;
                d->phase = 0;
                continue;
            }
            int x = px(d, point(s, i).x), y = py(d, point(s, i).y);
            if (s->ends) {
                arrow(d, x, y, px(d, s->ends[i].x), py(d, s->ends[i].y));
                continue;
            }
            if (s->kind == BI_PLOT_BAR)
                boxfill(d, px(d, point(s, i).x - s->width * .5), y, px(d, point(s, i).x + s->width * .5),
                        py(d, s->base));
            else if (prev && s->kind == BI_PLOT_AREA) {
                int lo = bigger(d->left, smaller(X, x)), hi = smaller(d->left + d->w, bigger(X, x));
                int b = py(d, s->base);
                for (int k = lo; k <= hi; k++)
                    stroke(d, k, b, k, x == X ? y : pixel(Y + (double)(y - Y) * (k - X) / (x - X)));
            } else if (prev && s->kind == BI_PLOT_STEP) {
                int mid = s->where == 0 ? x : s->where == 1 ? X : (X + x) / 2;
                stroke(d, X, Y, mid, Y);
                stroke(d, mid, Y, mid, y);
                stroke(d, mid, y, x, y);
            } else if (prev && s->kind != BI_PLOT_SCATTER)
                stroke(d, X, Y, x, y);
            mark(d, s, x, y);
            X = x;
            Y = y;
            prev++;
        }
    }
    d->clip = d->style = 0;
    legend(d);
    if (p->scale && p->bar)
        draw_scale(d, p->scale);
}
static void paint(Req *q, PlotFigure *f, int left, int top, int w, int h) {
    if (w < 64 || h < 64) {
        bad(q);
        return;
    }
    int gutter = 16, margin = f->rows * f->cols > 1 ? 12 : 0;
    int width = w - 2 * margin - gutter * (f->cols - 1), height = h - 2 * margin - gutter * (f->rows - 1);
    for (int i = 0; i < f->rows * f->cols; i++) {
        Panel *p = f->panel + i;
        int row = i / f->cols, col = i % f->cols;
        int x = left + margin + col * (gutter + width / f->cols) + smaller(col, width % f->cols);
        int y = top + margin + row * (gutter + height / f->rows) + smaller(row, height % f->rows);
        Draw d = {.q = q,
                  .p = p,
                  .f = f,
                  .row = row,
                  .col = col,
                  .left = x + 68,
                  .top = y + 28,
                  .w = width / f->cols + (col < width % f->cols) - 98 - (p->bar ? 96 : 0) -
                       (p->legend == 5 ? 144 : 0),
                  .h = height / f->rows + (row < height % f->rows) - 76};
        if (d.w < 20 || d.h < 20) {
            if (f->rows * f->cols > 1 || p->legend || p->bar) {
                bad(q);
                return;
            }
            d.left = x + 12;
            d.top = y + 12;
            d.w = w - 24;
            d.h = h - 24;
            d.small = 1;
        }
        render(&d);
    }
}
#include "export.inc"
static void show(Req *q, PlotFigure *f) {
    if (!f->series) {
        empty(q);
        return;
    }
    GuiRuntime *g = q->window;
    if (!g || g->hwnd) {
        fail(q, ERROR_WINDOW_ACTIVE, "Window already open", "ウィンドウは既に開いています");
        return;
    }
    int w = q->tag[PA_WIDTH] ? q->a[PA_WIDTH] : 800, h = q->tag[PA_HEIGHT] ? q->a[PA_HEIGHT] : 600;
    if (w < 128 || h < 100 || w > 16384 || h > 16384 || (W)w * h > 16777216) {
        bad(q);
        return;
    }
    g->open_scale = GUI_SCALE_dynamic;
    g->open_fullscreen = 0;
    int rc = q->gui(g, GUI_OPEN, u"QYNO", w, h, 0);
    while (!rc && !q->error) {
        if (g->view.width >= 128 && g->view.height >= 100) {
            W bg = 0xffffff;
            if ((rc = q->gui(g, GUI_DRAW, &bg, 0, 0, 0)))
                break;
            paint(q, f, 0, 0, g->view.width, g->view.height);
            if ((rc = q->gui(g, GUI_PRESENT, 0, 0, 0, 0)))
                break;
        }
        do {
            rc = q->gui(g, GUI_NEXT, 0, 0, 0, 0);
        } while (!rc && g->event.kind == GUI_EVENT_opened);
        if (rc || g->event.kind == GUI_EVENT_close_requested || g->event.kind == UINT64_MAX)
            break;
        if (!f->disabled && g->view.width >= 128 && g->view.height >= 100) {
            q->op = BI_PLOT_UPDATE;
            paint(q, f, 0, 0, g->view.width, g->view.height);
            q->op = BI_PLOT_SHOW;
        }
    }
    if (g->hwnd)
        q->gui(g, GUI_CLOSE, 0, 0, 0, 0);
    if (rc)
        fail(q, ERROR_PLOT_RENDER, "Cannot display plot", "グラフの表示に失敗しました");
}
static void plot_command(Req *q) {
    if (q->op == BI_PLOT_FIGURE) {
        int rows = q->tag[PA_ROWS] ? (int)q->a[PA_ROWS] : 1, cols = q->tag[PA_COLS] ? (int)q->a[PA_COLS] : 1;
        if (rows < 1 || rows > 8 || cols < 1 || cols > 8) {
            bad(q);
            return;
        }
        PlotFigure *fig = reserve(q, sizeof(*fig));
        fig->rows = rows;
        fig->cols = cols;
        fig->panel = reserve(q, rows * cols * sizeof(Panel));
        q->result = (W)fig;
        return;
    }
    PlotFigure *f = *q->root;
    if (!f) {
        f = reserve(q, sizeof(*f));
        *q->root = f;
        f->cols = f->rows = 1;
        f->panel = reserve(q, sizeof(Panel));
    }
    Panel *p = f->panel + f->selected;
    if (q->op == BI_PLOT_INTERACTIVE) {
        f->disabled = q->tag[PA_ENABLED] && !q->a[PA_ENABLED];
        return;
    }
    if (q->op == BI_PLOT_RESET_VIEW) {
        p->zoom = f->drag = 0;
        return;
    }
    if (q->op == BI_PLOT_UPDATE || q->op == BI_PLOT_PICK) {
        int query = q->op == BI_PLOT_PICK;
        if (query) {
            double rad = opt(q, PA_RADIUS, 6);
            if (!(rad >= 0 && rad <= 16384)) {
                bad(q);
                return;
            }
            q->result = (W)record(q, 2);
        } else {
            if (!q->window || q->window->drawing.active) {
                bad(q);
                return;
            }
            if (f->disabled || f->frame == q->window->clock.next_index + 1)
                return;
            f->frame = q->window->clock.next_index + 1;
        }
        if (q->a[2] > 16384 || q->a[3] > 16384) {
            bad(q);
            return;
        }
        paint(q, f, query ? 0 : (int)q->a[0], query ? 0 : (int)q->a[1], q->a[2], q->a[3]);
        return;
    }
    if (q->op == BI_PLOT_CANVAS) {
        if (!q->window || !q->window->drawing.active || q->a[0] > 16384 || q->a[1] > 16384 ||
            q->a[2] > 16384 || q->a[3] > 16384) {
            bad(q);
            return;
        }
        if (!f->series) {
            empty(q);
            return;
        }
        paint(q, f, q->a[0], q->a[1], q->a[2], q->a[3]);
        return;
    }
    if (q->op == BI_PLOT_APPEND || q->op == BI_PLOT_REPLACE) {
        change_series(q, f, p);
        return;
    }
    if (q->op == BI_PLOT_SAVE) {
        save_plot(q, f);
        return;
    }
    if (q->op == BI_PLOT_SHOW) {
        show(q, f);
        return;
    }
    if (q->op == BI_PLOT_SELECT) {
        if (q->a[0] >= (W)f->rows || q->a[1] >= (W)f->cols) {
            fail(q, ERROR_RUNTIME_INDEX, "Panel index out of range", "パネルの添字が範囲外です");
            return;
        }
        f->selected = q->a[0] * f->cols + q->a[1];
        return;
    }
    if (q->op == BI_PLOT_RESET) {
        memset(f->panel, 0, f->rows * f->cols * sizeof(Panel));
        f->selected = f->points = f->series = 0;
        return;
    }
    if (q->op == BI_PLOT_CLEAR) {
        for (Series *s = p->head; s; s = s->next) {
            f->points -= s->n;
            f->series--;
        }
        p->head = p->tail = NULL;
        if (p->x.origin.tag)
            memset(&p->x, 0, sizeof(Axis));
        if (p->y.origin.tag)
            memset(&p->y, 0, sizeof(Axis));
        p->data_x.set = 0;
        p->count = 0;
        p->zoom = 0;
        p->scale = NULL;
        p->date = 0;
        if (p->categories) {
            p->categories = 0;
            p->x.n = 0;
            p->x.labels = NULL;
        }
        return;
    }
    if (q->op >= BI_PLOT_TITLE && q->op <= BI_PLOT_YTICKS) {
        configure(q, p);
        return;
    }
    if (q->op == BI_PLOT_XSCALE || q->op == BI_PLOT_YSCALE) {
        set_scale(q, p);
        return;
    }
    if (q->op == BI_PLOT_COLORBAR) {
        Str *name = label(q, strarg(q, PA_LABEL));
        if (!q->error) {
            p->bar_label = name;
            p->bar = !q->tag[PA_ENABLED] || q->a[PA_ENABLED];
        }
        return;
    }
    if (q->op == BI_PLOT_HEATMAP || q->op == BI_PLOT_CONTOUR) {
        grid_add(q, f, p);
        return;
    }
    if (q->op == BI_PLOT_XTIME) {
        Str *fmt = label(q, strarg(q, PA_FORMAT));
        int zone = (int)q->a[PA_OFFSET_MINUTES];
        if (zone < -1439 || zone > 1439 || (fmt && fmt->n > 120)) {
            bad(q);
            return;
        }
        if (!q->error) {
            p->zone = 1;
            p->offset = zone;
            p->pattern = fmt;
        }
        return;
    }
    if (q->tag[0] == PT_TABLE || q->tag[0] == PT_DATE) {
        table_series(q, f, p);
        return;
    }
    if (p->date) {
        bad(q);
        return;
    }
    if (q->sampling) {
        if (!q->xs) {
            int n = q->tag[PA_SAMPLES] ? (int)q->a[PA_SAMPLES] : 512;
            double a = opt(q, 1, 0), b = opt(q, 2, 0);
            if (!pl_finite(a) || !pl_finite(b) || ((q->sampling & 2) ? a <= b : a >= b) || n < 2 ||
                n > 1000000) {
                bad(q);
                return;
            }
            Series tmp = {0};
            tmp.kind = q->op;
            style(q, p, &tmp);
            if (q->error)
                return;
            q->count = n;
            q->xs = reserve(q, n * 8);
            q->ys = reserve(q, n * 8);
            double prev = a;
            for (int i = 0; i < n; i++) {
                double t = (double)i / ((q->sampling & 4) ? n : n - 1),
                       x = pl_finite(b - a) ? a + (b - a) * t : a * (1 - t) + b * t;
                if (t == 1)
                    x = b;
                if (!pl_finite(x) || (i && ((q->sampling & 2) ? prev <= x : prev >= x))) {
                    bad(q);
                    return;
                }
                q->xs[i] = (Real){.d = x}.bits;
                prev = x;
            }
            return;
        }
        Arr x = {.n = q->count, .v = q->xs}, y = {.n = q->count, .v = q->ys};
        q->a[0] = (W)&x;
        q->a[1] = (W)&y;
        q->tag[0] = q->tag[1] = W_DOUBLE;
        add_series(q, f, p);
        return;
    }
    add_series(q, f, p);
}

void qyno_plot(Req *q) {
    if (!q->view_id) { plot_command(q); return; }
    if (q->op==BI_PLOT_LINE) plot_command(q);
    if (q->error) return;
    PlotFigure *f=*q->root;
    if (!f || !f->series) { empty(q); return; }
    GuiRuntime *target=NULL;
    W bg=0xffffff;
    if (q->gui(q->window,GUI_PLOT_TARGET,&target,q->view_id,0,0) || !target ||
        target->width>16384 || target->height>16384 || target->width*target->height>16777216 ||
        q->gui(target,GUI_DRAW,&bg,0,0,0)) {
        fail(q,ERROR_PLOT_RENDER,"Cannot create plot surface","グラフの描画面を確保できません"); return;
    }
    q->window=target;
    q->op=BI_PLOT_CANVAS;
    paint(q,f,0,0,target->width,target->height);
    if (!q->error && q->gui(target,GUI_PRESENT,NULL,0,0,0))
        fail(q,ERROR_PLOT_RENDER,"Cannot update plot","グラフを表示できません");
    target->drawing.active=0;
}

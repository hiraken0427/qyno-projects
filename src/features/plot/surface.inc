/* A single set of logical drawing commands serves the window, SVG and RGB backends. */
#define MS __attribute__((ms_abi))
typedef struct Surface {
    int w, h, svg;
    W cap;
    Bytes *out;
    unsigned *pixels;
    void *lib, *context, *image, *old;
    void (*destroy)(void *), (*release_image)(void *), (*flush)(void *), (*dirty)(void *);
    void (*source)(void *, double, double, double), (*move)(void *, double, double);
    void *(*layout)(void *), *(*font)(const char *);
    void (*set_font)(void *, void *), (*size)(void *, double), (*set_text)(void *, const char *, int),
        (*draw)(void *, void *), (*unref)(void *), (*free_font)(void *);
    void *(MS *select)(void *, void *),
        *(MS *create)(int, int, int, int, int, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned,
                      unsigned, unsigned, const uint16_t *);
    int(MS *dispose)(void *), (MS * delete_dc)(void *), (MS * mode)(void *, int),
        (MS * color)(void *, unsigned), (MS * print)(void *, int, int, const uint16_t *, int),
        (MS * sync)(void);
} Surface;
static int open_rgb(Req *q, Surface *s) {
    NetRequest *n = &q->net;
    if (n->linux_call) {
        s->pixels = reserve(q, (W)s->w * s->h * 4);
        /* Pango registers GObject types and thread-local callbacks globally.
         * Balance dlopen/dlclose per image, but keep their code mapped. */
        s->lib = n->library("libpangocairo-1.0.so.0", RTLD_NOW | RTLD_NODELETE);
        if (!s->lib)
            return 0;
        void *(*image)(void *, int, int, int, int), *(*context)(void *);
#define LOAD(a, b)                                                                                           \
    if (!((a) = n->lookup(s->lib, #b)))                                                                      \
    return 0
        LOAD(image, cairo_image_surface_create_for_data);
        LOAD(context, cairo_create);
        LOAD(s->destroy, cairo_destroy);
        LOAD(s->release_image, cairo_surface_destroy);
        LOAD(s->flush, cairo_surface_flush);
        LOAD(s->dirty, cairo_surface_mark_dirty);
        LOAD(s->source, cairo_set_source_rgb);
        LOAD(s->move, cairo_move_to);
        LOAD(s->layout, pango_cairo_create_layout);
        LOAD(s->font, pango_font_description_from_string);
        LOAD(s->size, pango_font_description_set_absolute_size);
        LOAD(s->set_font, pango_layout_set_font_description);
        LOAD(s->set_text, pango_layout_set_text);
        LOAD(s->draw, pango_cairo_show_layout);
        LOAD(s->unref, g_object_unref);
        LOAD(s->free_font, pango_font_description_free);
#undef LOAD
        s->image = image(s->pixels, 1, s->w, s->h, 4 * s->w);
        if (!s->image)
            return 0;
        s->context = context(s->image);
        if (!s->context)
            return 0;
    } else {
        s->lib = n->load(u"gdi32.dll", 0, 2048);
        if (!s->lib)
            return 0;
        void *(MS * dc)(void *), *(MS * dib)(void *, void *, int, void **, void *, int);
#define LOAD(a, b)                                                                                           \
    if (!((a) = (void *)n->symbol(s->lib, #b)))                                                              \
    return 0
        LOAD(dc, CreateCompatibleDC);
        LOAD(dib, CreateDIBSection);
        LOAD(s->select, SelectObject);
        LOAD(s->create, CreateFontW);
        LOAD(s->dispose, DeleteObject);
        LOAD(s->delete_dc, DeleteDC);
        LOAD(s->mode, SetBkMode);
        LOAD(s->color, SetTextColor);
        LOAD(s->print, TextOutW);
        LOAD(s->sync, GdiFlush);
#undef LOAD
        int hdr[12] = {40, s->w, -s->h, 1 | (32 << 16)};
        s->context = dc(NULL);
        if (!s->context)
            return 0;
        s->image = dib(s->context, hdr, 0, (void **)&s->pixels, NULL, 0);
        if (!s->image || !s->pixels)
            return 0;
        s->old = s->select(s->context, s->image);
        s->mode(s->context, 1);
    }
    memset(s->pixels, 255, (W)s->w * s->h * 4);
    return 1;
}
static void close_rgb(Req *q, Surface *s) {
    if (!s->lib)
        return;
    if (q->net.linux_call) {
        if (s->context)
            s->destroy(s->context);
        if (s->image)
            s->release_image(s->image);
        q->net.unload_so(s->lib);
    } else {
        if (s->old)
            s->select(s->context, s->old);
        if (s->image)
            s->dispose(s->image);
        if (s->context)
            s->delete_dc(s->context);
        q->net.unload(s->lib);
    }
}
static void emit_bytes(Req *q, const void *ptr, W len) {
    if (q->error)
        return;
    Surface *s = q->surface;
    W n = s->out ? s->out->n : 0;
    if (n + len > 134217728) {
        limit(q);
        return;
    }
    if (n + len > s->cap) {
        s->cap = bigger(n + len, bigger(s->cap * 2, 4096));
        if (s->cap > 134217728)
            s->cap = 134217728;
        Bytes *b = reserve(q, s->cap + 9);
        if (n)
            memcpy(b->s, s->out->s, n);
        s->out = b;
    }
    if (len) {
        memcpy(s->out->s + n, ptr, len);
        s->out->n = n + len;
    }
}
static void emit(Req *q, const char *t) { emit_bytes(q, t, length(t)); }
static void integer(Req *q, int v) {
    char buf[16];
    int j = 16;
    if (v < 0) {
        emit(q, "-");
        v = -v;
    }
    do {
        buf[--j] = '0' + v % 10;
        v /= 10;
    } while (v);
    emit_bytes(q, buf + j, 16 - j);
}
static void attr(Req *q, const char *s, int v) {
    emit(q, s);
    integer(q, v);
    emit(q, "\"");
}
static void shade(Req *q, const char *k, int c) {
    emit(q, k);
    char hex[6];
    for (int i = 5; i >= 0; i--) {
        hex[i] = "0123456789abcdef"[c & 15];
        c >>= 4;
    }
    emit_bytes(q, hex, 6);
    emit(q, "\"");
}
static void fill_rgb(Surface *s, int x, int y, int w, int h, int c) {
    int a = bigger(0, x), b = smaller(s->w, x + w);
    for (int j = bigger(y, 0); j < y + h && j < s->h; j++)
        for (int i = a; i < b; i++)
            s->pixels[j * s->w + i] = c;
}
static void out_line(Draw *d, int x, int y, int X, int Y) {
    Req *q = d->q;
    Surface *s = q->surface;
    if (s->svg) {
        attr(q, "<line x1=\"", x);
        attr(q, " y1=\"", y);
        attr(q, " x2=\"", X);
        attr(q, " y2=\"", Y);
        shade(q, " stroke=\"#", d->color);
        attr(q, " stroke-width=\"", d->weight);
        emit(q, "/>\n");
        return;
    }
    int n = bigger(absolute(X - x), absolute(Y - y));
    int w = d->weight;
    if (!n)
        n = 1;
    for (int i = 0; i <= n; i++)
        fill_rgb(s, x + pixel((double)i * (X - x) / n) - w / 2, y + pixel((double)i * (Y - y) / n) - w / 2, w,
                 w, d->color);
}
static void out_circle(Draw *d, int x, int y, int radius) {
    Req *q = d->q;
    Surface *s = q->surface;
    if (s->svg) {
        attr(q, "<circle cx=\"", x);
        attr(q, " cy=\"", y);
        attr(q, " r=\"", radius);
        shade(q, " fill=\"#", d->color);
        emit(q, "/>\n");
        return;
    }
    for (int j = -radius; j <= radius; j++)
        for (int i = -radius; i <= radius; i++)
            if (i * i + j * j <= radius * radius)
                fill_rgb(s, x + i, y + j, 1, 1, d->color);
}
static void out_text(Draw *d, int x, int y, const char *t, uint16_t *u, int len, int size) {
    Req *q = d->q;
    Surface *s = q->surface;
    int c = d->color;
    if (s->svg) {
        attr(q, "<text x=\"", x);
        attr(q, " y=\"", y + size);
        attr(q, " font-size=\"", size);
        shade(q, " fill=\"#", c);
        emit(q, ">");
        for (; *t; t++)
            switch (*t) {
            case '&':
                emit(q, "&amp;");
                break;
            case '<':
                emit(q, "&lt;");
                break;
            case '>':
                emit(q, "&gt;");
                break;
            case '"':
                emit(q, "&quot;");
                break;
            case 39:
                emit(q, "&apos;");
                break;
            default:
                emit_bytes(q, t, 1);
            }
        emit(q, "</text>\n");
        return;
    }
    if (q->net.linux_call) {
        s->dirty(s->image);
        void *ctx = s->context, *layout = s->layout(ctx), *font = s->font("sans-serif");
        s->size(font, size * 1024);
        s->set_font(layout, font);
        s->set_text(layout, t, -1);
        s->source(ctx, (c >> 16) / 255., ((c >> 8) & 255) / 255., (c & 255) / 255.);
        s->move(ctx, x, y);
        s->draw(ctx, layout);
        s->free_font(font);
        s->unref(layout);
        s->flush(s->image);
    } else {
        void *font = s->create(-size, 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 4, 0, u"Segoe UI");
        void *prev = s->select(s->context, font);
        s->color(s->context, ((c & 255) << 16) | (c & 65280) | (c >> 16));
        s->print(s->context, x, y, u, len);
        s->sync();
        s->select(s->context, prev);
        s->dispose(font);
    }
}
#undef MS

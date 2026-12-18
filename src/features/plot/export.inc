static void be32(unsigned char *a, unsigned n) {
    for (int i = 3; i >= 0; i--) {
        a[i] = n;
        n >>= 8;
    }
}
static void chunk(Req *q, const char *name, unsigned char *p, int n, unsigned *table) {
    unsigned char b[4];
    be32(b, n);
    emit_bytes(q, b, 4);
    emit_bytes(q, name, 4);
    emit_bytes(q, p, n);
    unsigned crc = ~0u;
    for (int i = -4; i < n; i++)
        crc = (crc >> 8) ^ table[(crc ^ (i < 0 ? name[i + 4] : p[i])) & 255];
    be32(b, ~crc);
    emit_bytes(q, b, 4);
}
static void png(Req *q, Surface *s) {
    unsigned table[256];
    for (unsigned i = 0; i < 256; i++) {
        unsigned v = i;
        for (int j = 0; j < 8; j++)
            v = (v >> 1) ^ ((0u - (v & 1)) & 0xedb88320u);
        table[i] = v;
    }
    int stride = 3 * s->w + 1;
    s->cap = 64 + (stride + 18) * s->h;
    s->out = reserve(q, s->cap + 9);
    emit(q, "\211PNG\r\n\032\n");
    unsigned char hdr[13] = {0};
    be32(hdr, s->w);
    be32(hdr + 4, s->h);
    hdr[8] = 8;
    hdr[9] = 2;
    chunk(q, "IHDR", hdr, 13, table);
    unsigned char *row = reserve(q, stride + 12);
    unsigned a = 1, b = 0;
    for (int y = 0; y < s->h; y++) {
        int end = y == s->h - 1;
        int i = 0;
        if (!y) {
            row[i++] = 120;
            row[i++] = 1;
        }
        row[i++] = end;
        row[i++] = stride;
        row[i++] = stride >> 8;
        row[i++] = ~stride;
        row[i++] = (~stride) >> 8;
        int start = i;
        row[i++] = 0;
        for (int x = 0; x < s->w; x++) {
            unsigned c = s->pixels[y * s->w + x];
            row[i++] = c >> 16;
            row[i++] = c >> 8;
            row[i++] = c;
        }
        for (int j = start; j < i; j++) {
            a = (a + row[j]) % 65521;
            b = (b + a) % 65521;
        }
        if (end) {
            be32(row + i, b << 16 | a);
            i += 4;
        }
        chunk(q, "IDAT", row, i, table);
    }
    chunk(q, "IEND", NULL, 0, table);
}
static void save_plot(Req *q, PlotFigure *f) {
    if (!f->series) {
        empty(q);
        return;
    }
    int w = q->tag[PA_WIDTH] ? q->a[PA_WIDTH] : 800, h = q->tag[PA_HEIGHT] ? q->a[PA_HEIGHT] : 600;
    Str *path = strarg(q, 0);
    if (path->n < 5 || path->n > 131072 || w < 64 || h < 64 || w > 16384 || h > 16384 ||
        (W)w * h > 16777216) {
        bad(q);
        return;
    }
    for (W i = 0; i < path->n; i++)
        if (!path->s[i]) {
            bad(q);
            return;
        }
    unsigned char *ext = path->s + path->n - 4;
    int code = ((ext[1] | 32) << 16) | ((ext[2] | 32) << 8) | (ext[3] | 32);
    if (ext[0] != '.' || (code != 0x737667 && code != 0x706e67)) {
        bad(q);
        return;
    }
    Surface surface = {.w = w, .h = h, .svg = code == 0x737667};
    q->surface = &surface;
    if (surface.svg) {
        attr(q, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"", w);
        attr(q, " height=\"", h);
        emit(q, " viewBox=\"0 0 ");
        integer(q, w);
        attr(q, " ", h);
        emit(q, " font-family=\"sans-serif\">\n<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n");
        paint(q, f, 0, 0, w, h);
        emit(q, "</svg>\n");
    } else {
        if (!open_rgb(q, &surface))
            fail(q, ERROR_PLOT_RENDER, "PNG requires GDI or libpangocairo-1.0.so.0 and Cairo",
                 "PNGにはGDIまたはlibpangocairo-1.0.so.0とCairoが必要です");
        else {
            paint(q, f, 0, 0, w, h);
            if (!q->error)
                png(q, &surface);
        }
        close_rgb(q, &surface);
    }
    if (q->error)
        return;
    q->net.arg[0] = (W)path;
    q->net.arg[1] = !q->tag[PA_OVERWRITE] || q->a[PA_OVERWRITE];
    q->net.outgoing = surface.out;
}

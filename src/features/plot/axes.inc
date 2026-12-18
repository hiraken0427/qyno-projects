static void polar_layout(Draw *d) {
    double radius = 0;
    for (Series *s = d->p->head; s; s = s->next)
        for (int i = 0; i < s->n; i++) {
            Pt v = s->p[i];
            if (pl_finite(v.x) && pl_finite(v.y))
                radius = bigger(radius, root(v.x * v.x + v.y * v.y));
        }
    if (!radius)
        radius = 1;
    int side = smaller(d->w, d->h);
    d->left += (d->w - side) / 2;
    d->top += (d->h - side) / 2;
    d->w = d->h = side;
    d->x = d->y = (Axis){.min = -radius, .max = radius, .set = 1};
    d->color = 0xd1d5db;
    d->weight = 1;
    for (int j = 1; j <= 4; j++) {
        double a = radius * j * .25;
        for (int i = 0; i < 128; i++) {
            double t = 6.283185307179586 / 128;
            stroke(d, px(d, a * cosine(i * t)), py(d, a * sine(i * t)), px(d, a * cosine((i + 1) * t)),
                   py(d, a * sine((i + 1) * t)));
        }
        char buf[40];
        format(buf, a);
        d->color = 0x374151;
        text(d, px(d, a), py(d, 0), buf, 12);
        d->color = 0xd1d5db;
    }
    for (int i = 0; i < 8; i++) {
        double t = i * .7853981633974483;
        stroke(d, px(d, 0), py(d, 0), px(d, radius * cosine(t)), py(d, radius * sine(t)));
    }
}
static void arrow(Draw *d, int x, int y, int X, int Y) {
    double a = X - x, b = Y - y, l = root(a * a + b * b);
    if (!l)
        return;
    stroke(d, x, y, X, Y);
    double k = smaller(l / 3, 8) / l;
    for (int sign = -1; sign <= 1; sign += 2)
        stroke(d, X, Y, X - pixel(k * (.8660254 * a - sign * .5 * b)),
               Y - pixel(k * (.8660254 * b + sign * .5 * a)));
}

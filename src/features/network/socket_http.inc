static void put_text(Bytes *b, const char *s) {
    Word n = length(s);
    copy(b->s + b->n, s, n);
    b->n += n;
}
static int wire_head(Session *x, Word *end) {
    SocketState *s = x->s;
    Word i = s->begin;
    for (;;) {
        for (; i + 3 < s->end; i++)
            if (equal(s->buf + i, "\r\n\r\n", 4)) {
                *end = i + 4;
                return 1;
            }
        if (s->end >= 32768) {
            x->q->status = TOO_BIG;
            return 0;
        }
        if (fill_stream(x, 32768) <= 0) {
            if (!x->q->status)
                x->q->status = LOST;
            return 0;
        }
    }
}
static int take_wire(Session *x, U8 *out, Word n) {
    SocketState *s = x->s;
    Word buffered = s->end - s->begin;
    if (buffered > n)
        buffered = n;
    if (buffered) {
        copy(out, s->buf + s->begin, buffered);
        s->begin += buffered;
    }
    for (Word i = buffered; i < n;) {
        int got = stream_io(x, out + i, n - i, 0);
        if (got <= 0) {
            if (!x->q->status)
                x->q->status = LOST;
            return 0;
        }
        i += got;
    }
    return 1;
}
static int authority(Session *x, const U8 *a, Word n, int ipv6, unsigned port) {
    (void)x;
    Word end = 0;
    if (n && a[0] == '[') {
        while (end < n && a[end] != ']')
            end++;
        if (end == n)
            return 0;
        end++;
    } else
        while (end < n && a[end] != ':')
            end++;
    if (!match(a, end, "localhost") && !match(a, end, ipv6 ? "[::1]" : "127.0.0.1"))
        return 0;
    if (end == n)
        return port == 80;
    char tmp[10];
    Word len = decimal(tmp, port);
    return a[end] == ':' && n == end + 1 + len && equal(a + end + 1, tmp, len);
}
static void send_response(Session *x, Word code, Bytes *body, Transfer *t, int head) {
    Bytes *out = buffer(x->q, 67000);
    put_text(out, "HTTP/1.1 ");
    out->n += decimal((char *)out->s + out->n, code);
    put_text(out, code == 200 ? " OK\r\n" : " \r\n");
    put_text(out, "Connection: close\r\n");
    if (code != 204 && code != 304) {
        put_text(out, "Content-Length: ");
        out->n += decimal((char *)out->s + out->n, body->n);
        put_text(out, "\r\n");
    }
    if (t)
        for (int i = 0; i < t->count - 1; i++) {
            put_text(out, t->headers[i]);
            put_text(out, "\r\n");
        }
    put_text(out, "\r\n");
    if (send_all(x, out->s, out->n) && !head)
        send_all(x, body->s, body->n);
    socket_drop(x);
}
static int read_request(Session *x, Word max) {
    NetRequest *q = x->q;
    SocketState *s = x->s;
    Word end;
    if (sock_call(x, SC_LOCAL) < 0) {
        sock_fail(x);
        return 400;
    }
    unsigned port = 256 * x->io.sa[2] + x->io.sa[3];
    if (!wire_head(x, &end))
        return q->status == TOO_BIG ? 431 : 400;
    U8 *p = s->buf;
    Word pos = 0;
    while (pos < end && p[pos] != '\r')
        pos++;
    if (pos > 8192 || pos < 14 || pos + 1 >= end || p[pos + 1] != '\n' || !equal(p + pos - 9, " HTTP/1.1", 9))
        return 400;
    Word method = 0;
    while (method < pos && token_char(p[method]))
        method++;
    if (method + 1 >= pos - 9 || p[method] != ' ' || p[method + 1] != '/')
        return 400;
    int post = method == 4 && equal(p, "POST", 4);
    if (!post && !(method == 3 && equal(p, "GET", 3)) && !(method == 4 && equal(p, "HEAD", 4)))
        return 405;
    Word query = pos - 9;
    for (Word i = method + 1; i < pos - 9; i++) {
        if (p[i] < 33 || p[i] > 126 || p[i] == '#' || p[i] == '\\')
            return 400;
        if (p[i] == '?' && query == pos - 9)
            query = i;
    }
    Word start = pos + 2, off = start, size = 0;
    int has_size = 0, host = 0, origin = 0, count = 0, rc;
    Header h;
    const U8 *authority_name = 0, *origin_name = 0;
    Word hn = 0, on = 0;
    while ((rc = next_header(p, end, &off, &h)) > 0) {
        if (++count > 100)
            return 431;
        if (match(h.name, h.n, "host")) {
            if (host++ || !authority(x, h.val, h.m, s->family == 6, port))
                return 400;
            authority_name = h.val;
            hn = h.m;
        } else if (match(h.name, h.n, "origin")) {
            if (origin++ || h.m < 8 || !match(h.val, 7, "http://"))
                return 403;
            origin_name = h.val + 7;
            on = h.m - 7;
        } else if (match(h.name, h.n, "content-length")) {
            if (has_size++ || !h.m)
                return 400;
            for (Word j = 0; j < h.m; j++) {
                if (!digit(h.val[j]))
                    return 400;
                size = size * 10 + h.val[j] - '0';
                if (size > max)
                    return 413;
            }
        } else if (match(h.name, h.n, "transfer-encoding") || match(h.name, h.n, "upgrade"))
            return 400;
        else if (match(h.name, h.n, "expect"))
            return 417;
    }
    if (rc < 0 || off + 2 != end || !host || (!post && size))
        return 400;
    if (origin && !same_ci(authority_name, hn, origin_name, on))
        return 403;
    if (post && !has_size)
        return 411;
    if (s->end - end > size)
        return 400;
    Bytes *body = buffer(q, size);
    body->n = size;
    s->begin = end;
    if (!take_wire(x, body->s, size))
        return 400;
    Vector *v = vector(q, 5, 0);
    s->request = v;
    v->v[0] = (Word)bytes(q, p, method);
    v->v[1] = (Word)bytes(q, p + method + 1, query - method - 1);
    v->v[2] =
        query < pos - 9 ? option(q, 1, (Word)bytes(q, p + query + 1, pos - 10 - query)) : option(q, 0, 0);
    v->v[3] = (Word)body;
    v->v[4] = (Word)bytes(q, p + start, end - start);
    s->buf = 0;
    s->cap = s->end = s->begin = 0;
    return 0;
}
static void respond(Session *x) {
    NetRequest *q = x->q;
    Word code = q->arg[1];
    Bytes *b = (Bytes *)q->arg[5];
    if (code < 200 || code > 599) {
        q->status = BAD_ARG;
        return;
    }
    const char *content = b ? "Content-Type: text/plain; charset=utf-8" : 0;
    if (q->mask & 128) {
        b = packed(q, (Vector *)q->arg[7]);
        content = "Content-Type: application/octet-stream";
    }
    if (q->mask & 1024) {
        b = json_encode(q, q->arg[10], 0);
        content = "Content-Type: application/json";
        if (q->status)
            return;
    }
    if (!b)
        b = str(q, "");
    if (b->n > STREAM_LIMIT) {
        q->status = TOO_BIG;
        return;
    }
    if ((code == 204 || code == 205 || code == 304) && b->n) {
        q->status = BAD_ARG;
        return;
    }
    Transfer t = {.q = q};
    Vector *map = (Vector *)q->arg[9];
    q->status = headers(&t, map ? (MapData *)map->v[0] : 0, content);
    if (!q->status)
        send_response(x, code, b, &t, ((Bytes *)x->s->request->v[0])->s[0] == 'H');
}

/* RFC 6455 handshake: SHA-1 over exactly 24 bytes of base64 and the 36-byte GUID. */
static unsigned rol(unsigned x, int n) { return (x << n) | (x >> (32 - n)); }
static void ws_b64(char *p, U8 *s, int n) {
    const char *table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < n; i += 3) {
        unsigned v = s[i] << 16;
        if (i + 1 < n)
            v |= s[i + 1] << 8;
        if (i + 2 < n)
            v |= s[i + 2];
        *p++ = table[v >> 18];
        *p++ = table[(v >> 12) & 63];
        *p++ = i + 1 < n ? table[(v >> 6) & 63] : '=';
        *p++ = i + 2 < n ? table[v & 63] : '=';
    }
    *p = 0;
}
static void ws_accept_key(char *out, char *key) {
    U8 input[128] = {0}, digest[20];
    copy(input, key, 24);
    copy(input + 24, "258EAFA5-E914-47DA-95CA-C5AB0DC85B11", 36);
    input[60] = 128;
    input[126] = 1;
    input[127] = 224;
    unsigned h[5] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    for (int k = 0; k < 128; k += 64) {
        unsigned w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            if (i < 16) {
                U8 *p = input + k + 4 * i;
                w[i] = ((unsigned)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
            } else
                w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
            unsigned f = i < 20   ? ((b & c) | (~b & d)) + 0x5a827999
                         : i < 40 ? (b ^ c ^ d) + 0x6ed9eba1
                         : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8f1bbcdc
                                  : (b ^ c ^ d) + 0xca62c1d6;
            unsigned t = rol(a, 5) + f + e + w[i];
            e = d;
            d = c;
            c = rol(b, 30);
            b = a;
            a = t;
        }
        h[0] += a;
        h[1] += b;
        h[2] += c;
        h[3] += d;
        h[4] += e;
    }
    for (int i = 0; i < 20; i++)
        digest[i] = h[i / 4] >> (24 - 8 * (i % 4));
    ws_b64(out, digest, 20);
}
static int ws_random(Session *x, U8 *p, int n) {
    x->io.data = p;
    x->io.n = n;
    if (sock_call(x, SC_RANDOM) == n)
        return 1;
    x->q->status = UNAVAILABLE;
    return 0;
}
static int ws_token(Header *h, const char *s) {
    Word i = 0;
    while (i < h->m) {
        while (i < h->m && (h->val[i] == ',' || h->val[i] == ' ' || h->val[i] == 9))
            i++;
        Word start = i;
        while (i < h->m && token_char(h->val[i]))
            i++;
        if (match(h->val + start, i - start, s))
            return 1;
        if (i == start)
            return 0;
    }
    return 0;
}
static int ws_handshake(Session *x, Url *u, Transfer *t) {
    U8 nonce[16];
    char key[25], expected[29];
    if (!ws_random(x, nonce, 16))
        return 0;
    ws_b64(key, nonce, 16);
    ws_accept_key(expected, key);
    Bytes *b = buffer(x->q, 80000);
    put_text(b, "GET ");
    put_text(b, u->text + u->path);
    put_text(b, " HTTP/1.1\r\nHost: ");
    int start = u->secure ? 8 : 7;
    copy(b->s + b->n, u->text + start, u->path - start);
    b->n += u->path - start;
    put_text(
        b,
        "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Version: 13\r\nSec-WebSocket-Key: ");
    put_text(b, key);
    put_text(b, "\r\n");
    for (int i = 0; i < t->count - 1; i++) {
        put_text(b, t->headers[i]);
        put_text(b, "\r\n");
    }
    put_text(b, "\r\n");
    Word end;
    if (!send_all(x, b->s, b->n) || !wire_head(x, &end))
        return 0;
    U8 *p = x->s->buf;
    if (end < 16 || !equal(p, "HTTP/1.1 101 ", 13))
        return 0;
    Word off = 13;
    while (off < end && p[off] >= 32)
        off++;
    if (off + 2 > end || !equal(p + off, "\r\n", 2))
        return 0;
    off += 2;
    Header h;
    int accept = 0, upgrade = 0, connection = 0, rc;
    while ((rc = next_header(p, end, &off, &h)) > 0) {
        if (match(h.name, h.n, "upgrade"))
            upgrade |= ws_token(&h, "websocket");
        if (match(h.name, h.n, "connection"))
            connection |= ws_token(&h, "upgrade");
        if (match(h.name, h.n, "sec-websocket-accept") &&
            (accept++ || h.m != 28 || !equal(h.val, expected, 28)))
            return 0;
        if (match(h.name, h.n, "sec-websocket-extensions") || match(h.name, h.n, "sec-websocket-protocol"))
            return 0;
    }
    x->s->begin = end;
    return rc == 0 && off + 2 == end && accept && connection && upgrade;
}
static void ws_result(Session *x, int type, U8 *data, Word n) {
    NetRequest *q = x->q;
    if (type == 1 && !valid_utf8(data, n)) {
        position_error(q, 0, 17, 0);
        return;
    }
    Vector *m = vector(q, 2, 0);
    m->v[0] = type - 1;
    m->v[1] = (Word)unpack(q, data, n);
    q->result = option(q, 1, (Word)m);
}
#include "windows_ws.inc"
static void ws_open(Session *x) {
    NetRequest *q = x->q;
    SocketState *s = x->s;
    Bytes *url = (Bytes *)q->arg[0];
    s->limit = q->mask & 64 ? q->arg[6] : 1048576;
    if (!s->limit || s->limit > STREAM_LIMIT) {
        q->status = BAD_ARG;
        return;
    }
    if (url->n < 5 || url->n > 8190 ||
        !(match(url->s, 5, "ws://") || (url->n >= 6 && match(url->s, 6, "wss://")))) {
        q->status = BAD_URL;
        return;
    }
    Bytes *b = buffer(q, url->n + 2);
    put_text(b, "http");
    copy(b->s + 4, url->s + 2, url->n - 2);
    Url u;
    if (parse_url(&u, b->s, url->n + 2) || u.fragment >= 0) {
        q->status = BAD_URL;
        return;
    }
    Transfer t = {.q = q, .secure = u.secure};
    Vector *map = (Vector *)q->arg[9];
    q->status = headers(&t, map ? (MapData *)map->v[0] : 0, 0);
    if (q->status)
        return;
    for (int i = 0; i < t.count; i++)
        if (length(t.headers[i]) >= 14 && match((U8 *)t.headers[i], 14, "sec-websocket-")) {
            q->status = BAD_HEADER;
            return;
        }
    q->host = str(q, u.host);
    if (u.secure) {
        if (!q->linux_call) {
            win_ws(x, &u, &t, 0);
            return;
        }
        x->io.data = (U8 *)u.text;
        x->io.n = time_left(x);
        if (!x->io.n)
            return;
        if (sock_call(x, SC_TLS) < 0) {
            int e = x->io.error;
            q->os = e;
            q->status = e == 60 ? BAD_CERT : e == 28 ? TIMEOUT : e == 38 ? UNAVAILABLE : TLS_FAILURE;
            return;
        }
        s->live = 1;
        s->tls = x->io.tls;
        s->fd = x->io.handle;
    } else {
        q->arg[0] = (Word)q->host;
        q->arg[1] = u.port;
        socket_open(x);
        if (!s->live)
            return;
    }
    if (!ws_handshake(x, &u, &t)) {
        if (!q->status)
            q->status = PROTOCOL;
        socket_drop(x);
        return;
    }
    s->ws = 1;
    q->result = (Word)s;
}
static int ws_frame(Session *x, int type, U8 *p, Word n) {
    U8 mask[4];
    if (!ws_random(x, mask, 4))
        return 0;
    U8 *out = alloc(x->q, n + 14);
    int count = n < 126 ? 0 : n <= 65535 ? 2 : 8;
    out[0] = 128 | type;
    out[1] = 128 | (count == 0 ? n : count == 2 ? 126 : 127);
    for (int i = 0; i < count; i++)
        out[2 + i] = n >> (8 * (count - i - 1));
    copy(out + 2 + count, mask, 4);
    for (Word i = 0; i < n; i++)
        out[i + count + 6] = p[i] ^ mask[i % 4];
    return send_all(x, out, n + count + 6);
}
static void ws_close(Session *x, int code) {
    if (!x->s->web && x->s->live) {
        U8 pair[2] = {code >> 8, code};
        ws_frame(x, 8, pair, 2);
    }
    socket_drop(x);
}
static void ws_read(Session *x) {
    NetRequest *q = x->q;
    SocketState *s = x->s;
    Word len = 0, capacity = 0;
    U8 *data = 0;
    int type = 0;
    for (;;) {
        U8 head[8], body[125];
        if (!take_wire(x, head, 2))
            return;
        int fin = head[0] & 128, op = head[0] & 15;
        if ((head[0] & 112) || (head[1] & 128))
            break;
        Word n = head[1];
        if (n >= 126) {
            int count = n == 126 ? 2 : 8;
            if (!take_wire(x, head, count))
                return;
            if (count == 8 && (head[0] & 128))
                break;
            n = 0;
            for (int i = 0; i < count; i++)
                n = n * 256 + head[i];
            if (n < 126 || (n <= 65535 && count == 8))
                break;
        }
        if (op >= 8) {
            if (!fin || n > 125 || op > 10 || (op == 8 && n == 1))
                break;
            if (!take_wire(x, body, n))
                return;
            if (op == 9 && !ws_frame(x, 10, body, n))
                return;
            if (op != 8)
                continue;
            if (n) {
                int code = body[0] * 256 + body[1];
                if (code < 1000 || code >= 5000 || (code >= 1015 && code < 3000) || code == 1004 ||
                    code == 1005 || code == 1006)
                    break;
                if (!valid_utf8(body + 2, n - 2)) {
                    position_error(q, 0, 17, 0);
                    return;
                }
                s->code = code;
                s->reason = bytes(q, body + 2, n - 2);
            }
            ws_frame(x, 8, body, n);
            socket_drop(x);
            q->status = s->code && s->code != 1000 && s->code != 1001 ? LOST : 0;
            q->result = option(q, 0, 0);
            return;
        }
        if (op > 2 || (!type && !op) || (type && op))
            break;
        if (op)
            type = op;
        if (n > s->limit - len) {
            q->status = TOO_BIG;
            return;
        }
        if (len + n > capacity) {
            capacity = 2 * (len + n);
            if (capacity > s->limit)
                capacity = s->limit;
            U8 *buf = alloc(q, capacity);
            if (len)
                copy(buf, data, len);
            data = buf;
        }
        if (n && !take_wire(x, data + len, n))
            return;
        len += n;
        if (fin) {
            ws_result(x, type, data, len);
            return;
        }
    }
    q->status = PROTOCOL;
}
static void ws_messages(Session *x) {
    NetRequest *q = x->q;
    SocketState *s = x->s;
    Bytes *b = 0;
    if (q->method == SO_WS_SEND) {
        Vector *v = (Vector *)q->arg[7];
        if (v && v->n > s->limit) {
            q->status = TOO_BIG;
            return;
        }
        b = v ? packed(q, v) : (Bytes *)q->arg[5];
        if (b->n > s->limit) {
            q->status = TOO_BIG;
            return;
        }
    }
    if (s->web)
        win_ws(x, 0, 0, b);
    else if (b) {
        if (ws_frame(x, q->arg[7] ? 2 : 1, b->s, b->n))
            q->result = b->n;
    } else
        ws_read(x);
    if (q->status && s->live) {
        Word code = q->status;
        ws_close(x, code == TOO_BIG ? 1009 : q->domain == 0 ? 1007 : 1002);
        q->status = code;
    }
}

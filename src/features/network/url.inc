/* Canonical wire form. Offsets point into text, never into the source. */
typedef struct {
    char text[8193], host[256];
    int size, secure, port, explicit_port, path, query, fragment;
} Url;
static int unreserved(int c) { return alpha(c) || digit(c) || c == '-' || c == '.' || c == '_' || c == '~'; }
static U8 hex_digit(int d) { return "0123456789ABCDEF"[d & 15]; }
static int escape(char *s, int c)
{
    s[0] = '%';
    s[1] = hex_digit(c >> 4);
    s[2] = hex_digit(c);
    return 3;
}
static int percent(const U8 *s, int n)
{
    if (n < 3 || hex(s[1]) < 0 || hex(s[2]) < 0)
        return -1;
    return hex(s[1]) * 16 + hex(s[2]);
}
static int scheme(const U8 *s, int n)
{
    if (n >= 8 && match(s, 8, "https://"))
        return 8;
    if (n >= 7 && match(s, 7, "http://"))
        return 7;
    return 0;
}
static int parse_url(Url *u, const U8 *s, int n)
{
    if (n > 8192)
        return TOO_BIG;
    int i = scheme(s, n);
    if (!i)
        return BAD_URL;
    u->secure = i == 8;
    u->port = u->secure ? 443 : 80;
    u->explicit_port = 0;
    char *p = u->text;
    copy(p, u->secure ? "https://" : "http://", i);
    p += i;
    int bracket = i < n && s[i] == '[', k = 0;
    if (bracket) {
        i++;
        *p++ = '[';
    }
    while (i < n && (bracket ? s[i] != ']' : s[i] != ':' && s[i] != '/' && s[i] != '?' && s[i] != '#')) {
        if (!s[i] || k >= 254)
            return BAD_URL;
        u->host[k++] = lower(s[i++]);
    }
    u->host[k] = 0;
    U8 ip[16];
    int fam = host_kind(u->host, ip);
    if (fam < 0 || bracket != (fam == 6))
        return BAD_URL;
    if (fam)
        k = format_ip(u->host, fam, ip);
    copy(p, u->host, k);
    p += k;
    if (bracket) {
        if (i == n)
            return BAD_URL;
        i++;
        *p++ = ']';
    }
    if (i < n && s[i] == ':') {
        int port = 0;
        i++;
        while (i < n && digit(s[i])) {
            port = port * 10 + s[i++] - '0';
            if (port > 65535)
                return BAD_URL;
        }
        if (!port)
            return BAD_URL;
        u->explicit_port = 1;
        u->port = port;
        *p++ = ':';
        p += decimal(p, port);
    }
    if (i < n && s[i] != '/' && s[i] != '?' && s[i] != '#')
        return BAD_URL;
    u->path = p - u->text;
    u->query = u->fragment = -1;
    if (i == n || s[i] != '/')
        *p++ = '/';
    for (; i < n; i++) {
        int c = s[i];
        if (c <= 32 || c == 127 || c == '\\')
            return BAD_URL;
        if (c == '?' && u->query < 0 && u->fragment < 0)
            u->query = p - u->text;
        if (c == '#' && u->fragment < 0)
            u->fragment = p - u->text;
        if (c == '%' || c >= 128) {
            if (p - u->text > 8189)
                return TOO_BIG;
            if (c == '%') {
                c = percent(s + i, n - i);
                if (c <= 0 || c == 10 || c == 13)
                    return BAD_URL;
                i += 2;
            }
            p += escape(p, c);
        } else {
            if (p - u->text >= 8192)
                return TOO_BIG;
            *p++ = c;
        }
    }
    *p = 0;
    u->size = p - u->text;
    return 0;
}
static int target_end(const Url *u) { return u->fragment < 0 ? u->size : u->fragment; }
static int path_end(const Url *u) { return u->query < 0 ? target_end(u) : u->query; }
static void normalize_path(Url *u)
{
    int end = path_end(u), j = u->path;
    char *s = u->text;
    for (int i = u->path; i < end;) {
        int a = i++;
        while (i < end && s[i] != '/')
            i++;
        if ((i - a == 2 && s[a + 1] == '.') || (i - a == 3 && s[a + 1] == '.' && s[a + 2] == '.')) {
            if (i - a == 3)
                while (j > u->path && s[--j] != '/') {
                }
            if (i == end)
                s[j++] = '/';
        } else
            while (a < i)
                s[j++] = s[a++];
    }
    int delta = end - j;
    for (int i = end; i <= u->size; i++)
        s[i - delta] = s[i];
    u->size -= delta;
    if (u->query >= 0)
        u->query -= delta;
    if (u->fragment >= 0)
        u->fragment -= delta;
}
static int join_url(Url *u, const Url *base, const U8 *s, int n)
{
    if (n > 8192)
        return TOO_BIG;
    int prefix = 0;
    if (!scheme(s, n)) {
        if (!n || *s == '#')
            prefix = target_end(base);
        else if (*s == '?')
            prefix = path_end(base);
        else if (*s == '/')
            prefix = n > 1 && s[1] == '/' ? (base->secure ? 6 : 5) : base->path;
        else {
            for (int i = 0; i < n && s[i] != '/' && s[i] != '?' && s[i] != '#'; i++)
                if (s[i] == ':')
                    return BAD_URL;
            prefix = path_end(base);
            while (prefix > base->path && base->text[prefix - 1] != '/')
                prefix--;
        }
    }
    if (n + prefix > 8192)
        return TOO_BIG;
    U8 buf[8192];
    copy(buf, base->text, prefix);
    copy(buf + prefix, s, n);
    int code = parse_url(u, buf, prefix + n);
    if (!code && n && *s != '#' && *s != '?')
        normalize_path(u);
    return code;
}
static Word option(NetRequest *q, int has, Word payload)
{
    Vector *o = vector(q, 2, 0);
    o->v[0] = has;
    o->v[1] = payload;
    return (Word)o;
}
static void url_operation(NetRequest *q)
{
    Bytes *a = (Bytes *)q->arg[0];
    if (a->n > 8192) {
        q->status = TOO_BIG;
        return;
    }
    if (q->op == NET_URL_ENCODE || q->op == NET_URL_DECODE) {
        Bytes *o = buffer(q, a->n * 3);
        for (Word i = 0; i < a->n; i++) {
            int c = a->s[i];
            if (q->op == NET_URL_ENCODE && !unreserved(c))
                o->n += escape((char *)o->s + o->n, c);
            else {
                if (q->op == NET_URL_DECODE && c == '%') {
                    c = percent(a->s + i, a->n - i);
                    if (c < 0) {
                        position_error(q, 3, BAD_URL, i);
                        return;
                    }
                    i += 2;
                }
                o->s[o->n++] = c;
            }
        }
        if (o->n > 8192) {
            q->status = TOO_BIG;
            return;
        }
        if (!valid_utf8(o->s, o->n)) {
            q->status = BAD_URL;
            return;
        }
        q->result = (Word)o;
        return;
    }
    Url u;
    q->status = parse_url(&u, a->s, a->n);
    if (q->status)
        return;
    if (q->op == NET_URL_JOIN) {
        Bytes *ref = (Bytes *)q->arg[1];
        Url dest;
        q->status = join_url(&dest, &u, ref->s, ref->n);
        if (!q->status)
            q->result = (Word)str(q, dest.text);
        return;
    }
    Vector *v = vector(q, 8, 0);
    q->result = (Word)v;
    v->v[0] = (Word)str(q, u.secure ? "https" : "http");
    v->v[1] = (Word)str(q, u.host);
    v->v[2] = u.port;
    v->v[3] = u.explicit_port;
    v->v[4] = (Word)bytes(q, u.text + u.path, path_end(&u) - u.path);
    v->v[5] = option(
        q, u.query >= 0,
        (Word)(u.query < 0 ? str(q, "") : bytes(q, u.text + u.query + 1, target_end(&u) - u.query - 1)));
    v->v[6] = option(q, u.fragment >= 0, (Word)str(q, u.fragment < 0 ? "" : u.text + u.fragment + 1));
    v->v[7] = (Word)str(q, u.text);
}

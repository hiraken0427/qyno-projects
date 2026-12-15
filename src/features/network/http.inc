static Word millis(double d);
static int same_ci(const U8 *a, Word n, const U8 *b, Word m)
{
    if (n != m)
        return 0;
    for (Word i = 0; i < n; i++)
        if (lower(a[i]) != lower(b[i]))
            return 0;
    return 1;
}
static int token_char(int c)
{
    const char *allowed = "!#$%&'*+-.^_";
    if (alpha(c) || digit(c))
        return 1;
    for (; *allowed; allowed++)
        if (c == *allowed)
            return 1;
    return c == 96 || c == '|' || c == '~';
}
static int headers(Transfer *t, MapData *map, const char *type)
{
    NetRequest *q = t->q;
    int total = 0;
    if (map && map->length > 128)
        return TOO_BIG;
    t->headers = alloc(q, 132 * sizeof(char *));
    if (map)
        for (Word i = 0; i < map->used; i++) {
            if (!map->entries[i].hash)
                continue;
            Bytes *name = (Bytes *)map->entries[i].key, *v = (Bytes *)map->entries[i].value;
            if (name->n + v->n + 4 > 65536u - total)
                return TOO_BIG;
            total += name->n + v->n + 4;
            if (!name->n)
                return BAD_HEADER;
            for (Word k = 0; k < name->n; k++)
                if (!token_char(name->s[k]))
                    return BAD_HEADER;
            for (Word k = 0; k < v->n; k++)
                if (v->s[k] != 9 && (v->s[k] < 32 || v->s[k] > 126))
                    return BAD_HEADER;
#define FIELD(key) match(name->s, name->n, key)
            if (FIELD("host") || FIELD("content-length") || FIELD("transfer-encoding") ||
                FIELD("connection") || FIELD("upgrade") || FIELD("proxy-authorization") || FIELD("expect") ||
                FIELD("accept-encoding") || (!t->secure && (FIELD("authorization") || FIELD("cookie"))))
                return BAD_HEADER;
            if (FIELD("content-type"))
                type = NULL;
#undef FIELD
            for (int k = 0; k < t->count; k++) {
                const U8 *line = (const U8 *)t->headers[k];
                Word z = 0;
                while (line[z] != ':')
                    z++;
                if (same_ci(line, z, name->s, name->n))
                    return BAD_HEADER;
            }
            char *s = alloc(q, name->n + v->n + 3);
            copy(s, name->s, name->n);
            s[name->n] = ':';
            s[name->n + 1] = ' ';
            copy(s + name->n + 2, v->s, v->n);
            s[name->n + 2 + v->n] = 0;
            t->headers[t->count++] = s;
        }
    if (type)
        t->headers[t->count++] = (char *)type;
    t->headers[t->count++] = "Accept-Encoding: identity";
    return 0;
}
typedef struct {
    const U8 *name, *val;
    Word n, m;
} Header;
static int next_header(const U8 *s, Word len, Word *offset, Header *h)
{
    Word i = *offset, start = i;
    if (i == len || s[i] == '\r')
        return 0;
    while (i < len && token_char(s[i]))
        i++;
    if (i == start || i == len || s[i] != ':')
        return -1;
    h->name = s + start;
    h->n = i - start;
    i++;
    while (i < len && (s[i] == ' ' || s[i] == 9))
        i++;
    start = i;
    while (i < len && s[i] != '\r') {
        if ((s[i] < 32 && s[i] != 9) || s[i] == 127)
            return -1;
        i++;
    }
    if (i + 1 >= len || s[i + 1] != '\n')
        return -1;
    *offset = i + 2;
    while (i > start && (s[i - 1] == 32 || s[i - 1] == 9))
        i--;
    h->val = s + start;
    h->m = i - start;
    return 1;
}
static int inspect(Transfer *t)
{
    Word off = 0;
    int count = 0, chunked = 0;
    Header h;
    NetRequest *q = t->q;
    t->expected = UINT64_MAX;
    t->discard = 0;
    if (t->code < 200 || t->code > 599)
        goto bad;
    while (1) {
        int rc = next_header((U8 *)t->raw, t->raw_len, &off, &h);
        if (rc < 0)
            goto bad;
        if (!rc)
            break;
        if (++count > 128) {
            q->status = TOO_BIG;
            return 0;
        }
        if (match(h.name, h.n, "content-length")) {
            if (t->expected != UINT64_MAX || !h.m)
                goto bad;
            Word len = 0;
            for (Word i = 0; i < h.m; i++) {
                if (!digit(h.val[i]) || len > (INT64_MAX - 9) / 10)
                    goto bad;
                len = len * 10 + h.val[i] - 48;
            }
            t->expected = len;
        } else if (match(h.name, h.n, "transfer-encoding")) {
            if (chunked || !match(h.val, h.m, "chunked"))
                goto bad;
            chunked = 1;
        } else if (match(h.name, h.n, "content-encoding") && !match(h.val, h.m, "identity"))
            goto bad;
        else if (match(h.name, h.n, "location") && t->follow) {
            if (t->location || !h.m)
                goto bad;
            t->location = h.val;
            t->location_size = h.m;
        }
    }
    if (chunked && t->expected != UINT64_MAX)
        goto bad;
    if (!(t->code == 301 || t->code == 302 || t->code == 303 || t->code == 307 || t->code == 308))
        t->location = NULL;
    if (t->location || q->op == NET_HEAD || t->code == 204 || t->code == 205 || t->code == 304)
        t->discard = 1;
    if (q->op == NET_DOWNLOAD && t->code != 200)
        t->discard = 1;
    if (!t->discard && t->expected != UINT64_MAX && t->expected > t->limit) {
        q->status = TOO_BIG;
        return 0;
    }
    return 1;
bad:
    q->status = BAD_REPLY;
    return 0;
}
static void response_field(NetRequest *q)
{
    Vector *v = (Vector *)q->arg[0];
    if(q->method==HR_TEXT){
        if(v->v[0])q->status=BAD_ARG;
        else q->result=(Word)packed(q,(Vector*)v->v[1]);
        return;
    }
    Bytes *b = (Bytes *)v->v[3];
    if (q->method == HR_LENGTH) {
        q->result = b->n;
        return;
    }
    if (q->method == HR_BYTES) {
        q->result = (Word)unpack(q, b->s, b->n);
        return;
    }
    if (q->method == HR_BODY) {
        for (Word i = 0; i < b->n;) {
            Word pos = i;
            if (utf8(b->s, b->n, &i) < 0) {
                position_error(q, 0, 17, pos);
                return;
            }
        }
        q->result =
            b->n >= 3 && equal(b->s, "\xef\xbb\xbf", 3) ? (Word)bytes(q, b->s + 3, b->n - 3) : (Word)b;
        return;
    }
    Bytes *fields = (Bytes *)v->v[4], *key = (Bytes *)q->arg[1];
    Word off = 0;
    Header h;
    Vector *values = vector(q, 0, q->shape);
    while (next_header(fields->s, fields->n, &off, &h) > 0) {
        if (!same_ci(h.name, h.n, key->s, key->n))
            continue;
        Bytes *item = buffer(q, h.m * 2);
        for (Word i = 0; i < h.m; i++)
            item->n += put_utf8(item->s + item->n, h.val[i]);
        append(q, values, (Word)item);
    }
    q->result =
        q->method == HR_HEADER ? option(q, values->n != 0, values->n ? values->v[0] : 0) : (Word)values;
}
#include "windows_http.inc"
static void http_operation(NetRequest *q)
{
    Bytes *in = (Bytes *)q->arg[0];
    if (in->n > 8192) {
        q->status = TOO_BIG;
        return;
    }
    Url u;
    q->status = parse_url(&u, in->s, in->n);
    if (q->status)
        return;
    q->host = str(q, u.host);
    int download = q->op == NET_DOWNLOAD, upload = q->op == NET_UPLOAD;
    Word limit = q->mask & 8 ? q->arg[3] : download ? 1073741824 : 16777216;
    Word redirects = q->arg[4];
    q->ms = millis(q->mask & 4 ? (Real){.u = q->arg[2]}.d : download || upload ? 300 : 30);
    if(q->budget)q->ms=q->budget;
    if (!q->ms || limit > (download ? 2147483647 : JSON_MAX) || redirects > 10) {
        q->status = BAD_ARG;
        return;
    }
    Transfer t = {.q = q, .agent = q->agent, .secure = u.secure, .limit = limit, .inspect = inspect};
    q->transfer = &t;
    t.method = q->op == NET_GET     ? "GET"
               : q->op == NET_HEAD  ? "HEAD"
               : q->op == NET_POST  ? "POST"
               : q->op == NET_PUT   ? "PUT"
               : q->op == NET_PATCH ? "PATCH"
                                    : "DELETE";
    t.follow = redirects && (q->op == NET_GET || q->op == NET_HEAD);
    const char *content = NULL;
    if (download || upload) {
        Bytes *path = (Bytes *)q->arg[8];
        if (!path->n || path->n > 131071) {
            q->domain = 0;
            q->status = 4;
        }
        for (Word i = 0; i < path->n; i++)
            if (!path->s[i]) {
                q->domain = 0;
                q->status = 4;
            }
        if (q->status) {
            q->host = path;
            q->message = str(q, q->jp ? "パスが不正です" : "Invalid file path");
            return;
        }
        if (download) {
            t.method = "GET";
            t.follow = redirects != 0;
            t.absolute = alloc(q, 131072);
        } else {
            Bytes *method = (Bytes *)q->arg[11];
            t.method = !method || match(method->s, method->n, "post") ? "POST"
                       : match(method->s, method->n, "put")           ? "PUT"
                                                                      : NULL;
            t.upload_limit = q->mask & 1024 ? q->arg[10] : 1073741824;
            if (!t.method || t.upload_limit > 2147483647) {
                q->status = BAD_ARG;
                return;
            }
            content = "Content-Type: application/octet-stream";
        }
    }
    if (q->arg[5]) {
        content = "Content-Type: text/plain; charset=utf-8";
        t.send = (Bytes *)q->arg[5];
    } else if (q->arg[6]) {
        content = "Content-Type: application/octet-stream";
        t.send = packed(q, (Vector *)q->arg[6]);
    } else if (q->mask & 128) {
        content = "Content-Type: application/json";
        t.send = json_encode(q, q->arg[7], 0);
        if (q->status)
            return;
    } else if (q->op == NET_POST || q->op == NET_PUT || q->op == NET_PATCH)
        t.send = str(q, "");
    if (t.send && t.send->n > JSON_MAX) {
        q->status = TOO_BIG;
        return;
    }
    Vector *map = (Vector *)q->arg[1];
    q->status = headers(&t, map ? (MapData *)map->v[0] : NULL, content);
    if (q->status)
        return;
    t.raw = alloc(q, 65538);
    Bytes *visited[11];
    for (Word step = 0;; step++) {
        u.text[target_end(&u)] = 0;
        u.size = target_end(&u);
        u.fragment = -1;
        for (Word i = 0; i < step; i++)
            if (visited[i]->n == (Word)u.size && equal(visited[i]->s, u.text, u.size)) {
                q->status = LOOP;
                return;
            }
        visited[step] = str(q, u.text);
        t.url = u.text;
        t.host = u.host;
        t.port = u.port;
        t.target = u.text + u.path;
        t.raw_len = t.size = t.capacity = t.discard = t.checked = t.code = 0;
        t.location = NULL;
        t.received = NULL;
        t.release = NULL;
        if (q->linux_call)
            q->linux_call(q);
        else
            win_http(&t);
        if (!q->status && !t.discard && t.expected != UINT64_MAX && t.size != t.expected)
            q->status = LOST;
        if (q->status && !q->domain) {
            q->host = (Bytes *)q->arg[8];
            q->message = str(q, q->jp ? "ファイルの処理に失敗しました" : "File operation failed");
        }
        if (!q->status && !t.location && download) {
            Vector *v = vector(q, 5, 0);
            q->result = (Word)v;
            v->v[0] = t.code;
            v->v[1] = (Word)visited[step];
            v->v[2] = (Word)str(q, t.absolute);
            v->v[3] = t.code == 200;
            v->v[4] = t.code == 200 ? t.size : 0;
        } else if (!q->status && !t.location) {
            Vector *v = vector(q, 5, 0);
            q->result = (Word)v;
            v->v[0] = t.code;
            v->v[1] = t.code >= 200 && t.code < 300;
            v->v[2] = (Word)visited[step];
            v->v[3] = (Word)bytes(q, t.received, t.size);
            v->v[4] = (Word)bytes(q, t.raw, t.raw_len);
        }
        if (t.release)
            t.release(&t);
        if (q->status || !t.location)
            return;
        if (step >= redirects) {
            q->status = LOOP;
            return;
        }
        Url dest;
        if (join_url(&dest, &u, t.location, t.location_size)) {
            q->status = BAD_REPLY;
            return;
        }
        if (dest.secure != u.secure || dest.port != u.port || length(dest.host) != length(u.host) ||
            !equal(dest.host, u.host, length(u.host))) {
            q->status = DENIED;
            return;
        }
        copy(&u, &dest, sizeof(u));
    }
}

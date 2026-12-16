#include "net_runtime.h"
typedef unsigned char U8;
typedef union {
    Word u;
    double d;
} Real;
static Word length(const char *s)
{
    Word n = 0;
    while (s[n])
        n++;
    return n;
}
static void copy(void *to, const void *from, Word n)
{
    U8 *d = to;
    const U8 *s = from;
    for (Word i = 0; i < n; i++)
        d[i] = s[i];
}
static int equal(const void *x, const void *y, Word n)
{
    const U8 *a = x, *b = y;
    for (Word i = 0; i < n; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}
static void *alloc(NetRequest *q, Word n) { return q->allocate(q, n); }
static Bytes *buffer(NetRequest *q, Word capacity)
{
    Bytes *b = alloc(q, capacity + 9);
    b->n = 0;
    b->s[0] = 0;
    return b;
}
static Bytes *bytes(NetRequest *q, const void *p, Word n)
{
    Bytes *b = buffer(q, n);
    copy(b->s, p, n);
    b->n = n;
    b->s[n] = 0;
    return b;
}
static Bytes *str(NetRequest *q, const char *s) { return bytes(q, s, length(s)); }
static Vector *vector(NetRequest *q, Word n, Word shape)
{
    Vector *v = alloc(q, sizeof(*v));
    v->n = v->capacity = n;
    v->shape = shape;
    v->refs = 0;
    v->v = n ? alloc(q, 8 * n) : 0;
    return v;
}
static void append(NetRequest *q, Vector *v, Word item)
{
    if (v->n == v->capacity) {
        Word cap = v->n ? v->n * 2 : 4;
        Word *p = alloc(q, cap * 8);
        copy(p, v->v, 8 * v->n);
        v->v = p;
        v->capacity = cap;
    }
    v->v[v->n++] = item;
}
static int digit(int c) { return c >= '0' && c <= '9'; }
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int alpha(int c) { return lower(c) >= 'a' && lower(c) <= 'z'; }
static int hex(int c)
{
    return digit(c) ? c - '0' : lower(c) >= 'a' && lower(c) <= 'f' ? lower(c) - 'a' + 10 : -1;
}
static int ipv4(const char *s, U8 *a)
{
    for (int i = 0; i < 4; i++) {
        if (!digit(*s) || (*s == '0' && digit(s[1])))
            return 0;
        int x = 0;
        while (digit(*s)) {
            x = x * 10 + *s++ - '0';
            if (x > 255)
                return 0;
        }
        a[i] = x;
        if (i != 3 && *s++ != '.')
            return 0;
    }
    return !*s;
}
static int ipv6(const char *s, U8 *a)
{
    int i = 0, gap = -1;
    if (*s == ':') {
        if (s[1] != ':')
            return 0;
        gap = 0;
        s += 2;
    }
    while (*s) {
        if (i >= 16)
            return 0;
        const char *start = s;
        int x = 0;
        while (hex(*s) >= 0) {
            if (s - start == 4)
                return 0;
            x = x * 16 + hex(*s++);
        }
        if (s == start)
            return 0;
        if (*s == '.') {
            if (i > 12 || !ipv4(start, a + i))
                return 0;
            i += 4;
            break;
        }
        a[i++] = x >> 8;
        a[i++] = x;
        if (!*s)
            break;
        if (*s++ != ':' || !*s)
            return 0;
        if (*s == ':') {
            if (gap >= 0)
                return 0;
            gap = i;
            s++;
        }
    }
    if (gap < 0)
        return i == 16;
    if (i == 16)
        return 0;
    for (int j = 15; j >= gap; j--)
        a[j] = j >= gap + 16 - i ? a[j - 16 + i] : 0;
    return 1;
}
static int host_kind(const char *s, U8 *a)
{
    if (ipv4(s, a))
        return 4;
    if (ipv6(s, a))
        return 6;
    int n = length(s), numeric = 1;
    if (n && s[n - 1] == '.')
        n--;
    if (!n || n > 253 || s[n - 1] == '.')
        return -1;
    for (int i = 0; i < n;) {
        int j = i;
        while (i < n && s[i] != '.') {
            if (!digit(s[i]) && !alpha(s[i]) && s[i] != '-')
                return -1;
            i++;
        }
        if (i == j || i - j > 63 || s[j] == '-' || s[i - 1] == '-')
            return -1;
        int h = i - j > 2 && s[j] == '0' && lower(s[j + 1]) == 'x';
        for (int k = j + (h ? 2 : 0); k < i; k++)
            if (h ? hex(s[k]) < 0 : !digit(s[k]))
                numeric = 0;
        i++;
    }
    return numeric ? -1 : 0;
}
static int decimal(char *s, unsigned x)
{
    int i = x >= 10 ? decimal(s, x / 10) : 0;
    s[i] = '0' + x % 10;
    return i + 1;
}
static int format_ip(char *s, int family, const U8 *a)
{
    int n = 0;
    if (family == 4) {
        for (int i = 0; i < 4; i++) {
            if (i)
                s[n++] = '.';
            n += decimal(s + n, a[i]);
        }
    } else {
        int start = -1, best = 1;
        for (int i = 0, count = 0; i < 8; i++) {
            count = (a[2 * i] | a[2 * i + 1]) ? 0 : count + 1;
            if (count > best) {
                best = count;
                start = i - best + 1;
            }
        }
        for (int i = 0; i < 8;) {
            if (i == start) {
                s[n++] = ':';
                s[n++] = ':';
                i += best;
                continue;
            }
            if (n && s[n - 1] != ':')
                s[n++] = ':';
            int x = a[2 * i] * 256 + a[2 * i + 1];
            i++;
            for (int j = 12; j >= 0; j -= 4)
                if (!j || (x >> j))
                    s[n++] = "0123456789abcdef"[(x >> j) & 15];
        }
    }
    s[n] = 0;
    return n;
}
static void address(NetRequest *q, int family, const U8 *a)
{
    if (q->family && family != (q->family == 1 ? 4 : 6))
        return;
    if (q->op == NET_ADDRESSES) {
        if (family == 6 && ((a[0] == 254 && (a[1] & 192) == 128) || a[0] == 255))
            return;
        if (family == 4 && a[0] >= 224)
            return;
        int i = 0, n = family == 6 ? 16 : 4;
        while (i < n && !a[i])
            i++;
        if (i == n || (!q->loopback && (family == 4 ? a[0] == 127 : i == 15 && a[15] == 1)))
            return;
    }
    char tmp[48];
    Word n = format_ip(tmp, family, a);
    Vector *v = (Vector *)q->result;
    for (Word i = 0; i < v->n; i++) {
        Bytes *b = (Bytes *)v->v[i];
        if (b->n == n && equal(b->s, tmp, n))
            return;
    }
    append(q, v, (Word)bytes(q, tmp, n));
}
#include "../text/codec_runtime.inc"
#include "url.inc"
#include "../json/runtime.inc"
#include "windows.inc"
#include "http.inc"
static Word millis(double d)
{
    if (!(d > 0 && d <= 86400))
        return 0;
    d *= 1000;
    return (Word)d + (d > (Word)d);
}
static void names(NetRequest *q)
{
    q->address = address;
    if (q->op != NET_HOSTNAME)
        q->result = (Word)vector(q, 0, q->shape);
    if (q->op == NET_RESOLVE) {
        Bytes *b = (Bytes *)q->arg[0];
        U8 ip[16];
        q->family = q->arg[1];
        q->ms = millis(q->mask & 4 ? (Real){.u = q->arg[2]}.d : 10);
    if(q->budget)q->ms=q->budget;
        if (!q->ms || b->n > 254) {
            q->status = BAD_ARG;
            return;
        }
        for (Word i = 0; i < b->n; i++) {
            if (!b->s[i]) {
                q->status = BAD_ARG;
                return;
            }
            q->name[i] = lower(b->s[i]);
        }
        int kind = host_kind(q->name, ip);
        if (kind < 0) {
            q->status = BAD_ARG;
            return;
        }
        if (kind)
            format_ip(q->name, kind, ip);
        q->host = str(q, q->name);
        if (kind) {
            address(q, kind, ip);
            goto done;
        }
    } else {
        q->family = q->arg[0];
        q->loopback = q->arg[1];
    }
    if (q->linux_call)
        q->linux_call(q);
    else
        win_names(q);
done:
    if (q->status)
        return;
    if (q->op == NET_HOSTNAME)
        q->result = (Word)str(q, q->name);
    if (q->op == NET_RESOLVE && !((Vector *)q->result)->n)
        q->status = NO_HOST;
}
#include "socket.inc"
static const char *error_message(Word status, int jp)
{
#define MSG(id, en, ja)                                                                                      \
    case id:                                                                                                 \
        return jp ? ja : en
    switch (status) {
        MSG(ADDRESS_USED, "Address already in use", "アドレスは使用中です");
        MSG(ADDRESS_MISSING, "Address unavailable", "アドレスを使用できません");
        MSG(CLOSED, "Resource closed", "通信資源は閉じられています");
        MSG(EARLY_EOF, "Unexpected end of stream", "受信の途中で切断されました");
        MSG(PROTOCOL,"Protocol error","通信プロトコルが不正です");
        MSG(DATAGRAM_LIMIT,"Datagram too large","データグラムが大きすぎます");
        MSG(RESOURCE_LIMIT, "Network resource limit reached", "通信資源の上限に達しました");
        MSG(BAD_HEADER, "Invalid HTTP header", "HTTP ヘッダーが不正です");
        MSG(BAD_REPLY, "Invalid HTTP response", "HTTP 応答が不正です");
        MSG(REFUSED, "Connection refused", "接続が拒否されました");
        MSG(LOST, "Connection lost", "接続が切断されました");
        MSG(UNREACHABLE, "Host unreachable", "接続先に到達できません");
        MSG(TLS_FAILURE, "TLS negotiation failed", "TLS 接続に失敗しました");
        MSG(BAD_CERT, "Certificate verification failed", "証明書を検証できません");
        MSG(LOOP, "Redirect limit exceeded", "リダイレクトの上限を超えました");
        MSG(DENIED, "Redirect denied", "リダイレクト先が許可されていません");
        MSG(BAD_URL, "Invalid URL", "URL が不正です");
        MSG(TOO_BIG, "Size limit exceeded", "サイズの上限を超えました");
        MSG(BAD_ARG, "Invalid network argument", "通信の引数が不正です");
        MSG(NO_HOST, "Host not found", "ホストが見つかりません");
        MSG(DNS_FAILED, "Name resolution failed", "名前解決に失敗しました");
        MSG(TIMEOUT, "Operation timed out", "制限時間を超えました");
        MSG(UNAVAILABLE, "Network service unavailable", "通信機能を利用できません");
    default:
        return jp ? "通信処理に失敗しました" : "Network operation failed";
    }
#undef MSG
}
#include "../sqlite/runtime.inc"
#include "../binary/runtime.inc"
static void net_run(NetRequest *q)
{
    q->domain = 3;
    if(q->op==NET_PLOT_FILE){
        q->domain=0;
        if(q->linux_call){q->method=100;q->linux_call(q);q->method=0;}
        q->dispatch(q);
        if(q->outgoing)binary_file(q,q->outgoing,128*1024*1024);
        if(q->status)q->message=str(q,q->jp?"グラフを保存できません":"Cannot save plot");
        return;
    }
    if(q->op>=NET_BIN_ENCODE){binary_run(q);return;}
    if(q->method>=DB_OPEN){db_run(q);return;}
    if(q->method >= SO_CONNECT) socket_execute(q);
    else if (q->method >= HR_BODY)
        response_field(q);
    else if (q->op >= NET_GET && q->op <= NET_UPLOAD)
        http_operation(q);
    else if (q->op >= NET_ENCODE && q->op <= NET_B64_DECODE)
        codec(q);
    else if (q->op >= NET_JSON_PARSE && q->op <= NET_JSON_WRITE)
        json_operation(q);
    else if (q->op >= NET_URL_PARSE && q->op <= NET_URL_JOIN)
        url_operation(q);
    else
        names(q);
    if (q->status && !q->message)
        q->message = str(q, error_message(q->status, q->jp));
}
#include "socket_job.inc"

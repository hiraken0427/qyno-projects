#include "socket_ops.h"
#include "windows_socket.inc"
#define STREAM_LIMIT 16777216u
typedef struct {
    Word fd, live, counted, family, cap, begin, end;
    U8 *buf;
    Vector *request;
    Word limit, ws, tls, code;
    Bytes *reason;
    void *winlib, *session, *conn, *web;
} SocketState;
typedef struct {
    NetRequest *q;
    SocketState *s;
    Word until;
    SockIO io;
} Session;

static int sock_call(Session *x, int op) {
    SockIO *io = &x->io;
    NetRequest *q = x->q;
    io->op = op;
    if (x->s) {
        io->fd = x->s->fd;
        io->tls = x->s->tls;
        io->family = x->s->family;
    }
    io->error = 0;
    io->result = 0;
    if (q->linux_call) {
        q->socket_io = io;
        q->linux_call(q);
        q->socket_io = 0;
    } else
        win_socket(q, io);
    return io->result;
}
static Word tick_ms(Session *x) {
    SockIO save = x->io;
    sock_call(x, SC_TIME);
    Word now = x->io.handle;
    x->io = save;
    return now;
}
static Word time_left(Session *x) {
    Word now = tick_ms(x);
    if (net_cancelled(x->q) || now >= x->until) {
        x->q->status = TIMEOUT;
        return 0;
    }
    return x->until - now;
}
static int sock_fail(Session *x) {
    NetRequest *q = x->q;
    int e = x->io.error;
    q->os = e;
    switch (e) {
    case 90:
    case 10040:
        q->status = DATAGRAM_LIMIT;
        break;
    case 98:
    case 10048:
        q->status = ADDRESS_USED;
        break;
    case 99:
    case 97:
    case 10049:
    case 10047:
        q->status = ADDRESS_MISSING;
        break;
    case 111:
    case 10061:
        q->status = REFUSED;
        break;
    case 110:
    case 10060:
        q->status = TIMEOUT;
        break;
    case 104:
    case 32:
    case 103:
    case 107:
    case 10054:
    case 10053:
    case 10057:
        q->status = LOST;
        break;
    case 101:
    case 113:
    case 10051:
    case 10065:
        q->status = UNREACHABLE;
        break;
    case 24:
    case 23:
    case 10024:
        q->status = RESOURCE_LIMIT;
        break;
    default:
        q->status = OS_ERROR;
    }
    return -1;
}
static int pending_io(int e) {
    return e == 11 || e == 115 || e == 10035 || e == 10036 || e == 4 || e == 10004;
}
static int wait_socket(Session *x, int writing) {
    for (;;) {
        x->io.writing = writing;
        x->io.n = time_left(x);
        if (!x->io.n)
            return 0;
        if(x->q->cooperative){
            x->io.n=0;
            int ready=sock_call(x,SC_WAIT);
            if(ready>0)return 1;
            if(ready<0&&!pending_io(x->io.error))sock_fail(x);
            else x->q->suspended=1;
            return 0;
        }
        int sliced = x->q->job && x->io.n > 20;
        if (sliced)
            x->io.n = 20;
        int r = sock_call(x, SC_WAIT);
        if (!r && sliced)
            continue;
        if (r > 0)
            return 1;
        if (!r) {
            x->q->status = TIMEOUT;
            return 0;
        }
        if (!pending_io(x->io.error)) {
            sock_fail(x);
            return 0;
        }
    }
}
static void win_ws_drop(SocketState *s, NetRequest *q);
static void socket_drop(Session *x) {
    if (x->s->live) {
        if (x->s->winlib)
            win_ws_drop(x->s, x->q);
        else
            sock_call(x, SC_CLOSE);
        if (x->s->counted) {
            __atomic_fetch_sub(x->q->owners, 1, __ATOMIC_RELAXED);
            x->s->counted = 0;
        }
        x->s->live = 0;
        x->s->buf = 0;
    }
}
static int set_addr(Session *x, Bytes *b, Word port) {
    NetRequest *q = x->q;
    if (!b || !b->n || b->n > 254 || port > 65535) {
        q->status = BAD_ARG;
        return 0;
    }
    char host[256];
    U8 ip[16] = {0};
    for (Word i = 0; i < b->n; i++) {
        if (!b->s[i]) {
            q->status = BAD_ARG;
            return 0;
        }
        host[i] = lower(b->s[i]);
    }
    host[b->n] = 0;
    int family = host_kind(host, ip);
    if (family != 4 && family != 6) {
        q->status = BAD_ARG;
        return 0;
    }
    if (x->s->family && x->s->family != (Word)family) {
        q->status = ADDRESS_MISSING;
        return 0;
    }
    x->s->family = family;
    U8 *sa = x->io.sa;
    for (int i = 0; i < 32; i++)
        sa[i] = 0;
    sa[0] = family == 4 ? 2 : q->linux_call ? 10 : 23;
    sa[2] = port >> 8;
    sa[3] = port;
    copy(sa + (family == 4 ? 4 : 8), ip, family == 4 ? 4 : 16);
    return 1;
}
static Word endpoint(Session *x) {
    U8 *sa = x->io.sa;
    int four = sa[0] == 2;
    char tmp[48];
    int n = format_ip(tmp, four ? 4 : 6, sa + (four ? 4 : 8));
    Vector *v = vector(x->q, 3, 0);
    v->v[0] = (Word)bytes(x->q, tmp, n);
    v->v[1] = sa[2] * 256 + sa[3];
    v->v[2] = four ? 1 : 2;
    return (Word)v;
}
static Vector *lookup_host(Session *x, Bytes *host, Word family) {
    NetRequest *q = x->q;
    Word args[4] = {q->arg[0], q->arg[1], q->arg[2], q->mask}, op = q->op;
    Word left = time_left(x);
    if (!left)
        return 0;
    q->arg[0] = (Word)host;
    q->arg[1] = family;
    q->arg[2] = (Real){.d = left / 1000.0}.u;
    q->mask = 4;
    q->op = NET_RESOLVE;
    names(q);
    q->op = op;
    q->mask = args[3];
    for (int i = 0; i < 3; i++)
        q->arg[i] = args[i];
    Vector *v = (Vector *)q->result;
    q->result = 0;
    return q->status ? 0 : v;
}
static int new_fd(Session *x, int op) {
    if (sock_call(x, op) < 0) {
        sock_fail(x);
        return 0;
    }
    x->s->fd = x->io.handle;
    x->s->live = 1;
    return 1;
}
static void socket_open(Session *x) {
    NetRequest *q = x->q;
    Word port = q->arg[1];
    int dial = q->method == SO_CONNECT || q->method == SO_WS;
    if (port > 65535 || (!port && dial)) {
        q->status = BAD_ARG;
        return;
    }
    Bytes *host = q->arg[0] ? (Bytes *)q->arg[0] : str(q, "127.0.0.1");
    q->host = host;
    if (!dial) {
        if (q->method == SO_SERVER && !match(host->s, host->n, "127.0.0.1") &&
            !match(host->s, host->n, "::1")) {
            q->status = BAD_ARG;
            return;
        }
        Word backlog = q->mask & 16 ? q->arg[4] : q->method == SO_SERVER ? 16 : 64;
        if (!backlog || backlog > 1024) {
            q->status = BAD_ARG;
            return;
        }
        x->io.udp = q->method == SO_BIND;
        if (!set_addr(x, host, port) || !new_fd(x, SC_OPEN))
            return;
        x->io.n = backlog;
        if (sock_call(x, SC_BIND) < 0 || (!x->io.udp && sock_call(x, SC_LISTEN) < 0)) {
            sock_fail(x);
            socket_drop(x);
            return;
        }
        q->result = (Word)x->s;
        return;
    }
    Vector *list = lookup_host(x, host, q->arg[3]);
    if (!list)
        return;
    for (Word i = 0; i < list->n; i++) {
        q->status = q->os = 0;
        x->s->family = 0;
        if (!time_left(x))
            break;
        if (!set_addr(x, (Bytes *)list->v[i], port) || !new_fd(x, SC_OPEN))
            continue;
        int r = sock_call(x, SC_CONNECT);
        if (r < 0 && pending_io(x->io.error)) {
            if (!wait_socket(x, 1)) {
                socket_drop(x);
                break;
            }
            r = sock_call(x, SC_ERROR);
        }
        if (r >= 0) {
            q->result = (Word)x->s;
            return;
        }
        sock_fail(x);
        socket_drop(x);
    }
}
static int stream_io(Session *x, U8 *data, int n, int writing) {
    while (time_left(x)) {
        x->io.data = data;
        x->io.n = n;
        int rc = sock_call(x, writing ? SC_WRITE : SC_READ);
        if (rc >= 0)
            return rc;
        if (!pending_io(x->io.error))
            return sock_fail(x);
        if (!wait_socket(x, writing))
            break;
    }
    return -1;
}
static int send_all(Session *x, U8 *data, Word size) {
    for (Word i = 0; i < size;) {
        int n = stream_io(x, data + i, size - i, 1);
        if (n <= 0) {
            if (!x->q->status)
                x->q->status = LOST;
            socket_drop(x);
            return 0;
        }
        i += n;
    }
    return 1;
}
static void stream_write(Session *x) {
    NetRequest *q = x->q;
    int line = q->method == SO_WRITE_LINE;
    Bytes *b = (Bytes *)q->arg[5];
    if(q->outgoing)b=q->outgoing;
    else if (q->mask & 128) {
        Vector *v = (Vector *)q->arg[7];
        if (v->n > STREAM_LIMIT) {
            q->status = TOO_BIG;
            return;
        }
        b = packed(q, v);
    }
    if (b->n + line > STREAM_LIMIT) {
        q->status = TOO_BIG;
        return;
    }
    if (line && !q->outgoing)
        for (Word i = 0; i < b->n; i++)
            if (b->s[i] == 10 || b->s[i] == 13) {
                q->status = BAD_ARG;
                return;
            }
    U8 lf = 10;
    if(q->cooperative){
        q->outgoing=b;
        Word pos=q->progress,total=b->n+line;
        if(pos<total){
            Word remaining=pos<b->n?b->n-pos:1;
            int n=stream_io(x,pos<b->n?b->s+pos:&lf,remaining>65536?65536:remaining,1);
            if(q->suspended)return;
            if(n<=0){
                if(!q->status)q->status=LOST;
                socket_drop(x);
                return;
            }
            q->progress+=n;
            if(q->progress<total){q->suspended=1;return;}
        }
        q->result=total;
        return;
    }
    if (send_all(x, b->s, b->n) && (!line || send_all(x, &lf, 1)))
        q->result = b->n + line;
}
static int fill_stream(Session *x, Word limit) {
    SocketState *s = x->s;
    Word have = s->end - s->begin;
    if (s->end == s->cap) {
        Word cap = s->cap ? s->cap : 4096;
        if (have == cap)
            cap *= 2;
        if (cap > STREAM_LIMIT + 2)
            cap = STREAM_LIMIT + 2;
        U8 *next = cap == s->cap ? s->buf : alloc(x->q, cap);
        if (have)
            copy(next, s->buf + s->begin, have);
        s->buf = next;
        s->cap = cap;
        s->begin = 0;
        s->end = have;
    }
    Word count = s->cap - s->end;
    if (count > limit - have)
        count = limit - have;
    int n = stream_io(x, s->buf + s->end, count, 0);
    if (n > 0)
        s->end += n;
    return n;
}
static void stream_read(Session *x) {
    NetRequest *q = x->q;
    SocketState *s = x->s;
    Word limit = q->mask & 64 ? q->arg[6] : 65536;
    int line = q->method == SO_LINE, exact = q->method == SO_EXACT;
    if (limit > STREAM_LIMIT || (!limit && !exact)) {
        q->status = BAD_ARG;
        return;
    }
    Word scan = q->scan;
    for (;;) {
        Word have = s->end - s->begin;
        if (line) {
            while (scan < have && s->buf[s->begin + scan] != 10)
                scan++;
            Word len = scan;
            if (len && s->buf[s->begin + len - 1] == 13)
                len--;
            if (len > limit) {
                q->status = TOO_BIG;
                socket_drop(x);
                return;
            }
            if (scan < have) {
                U8 *at = s->buf + s->begin;
                s->begin += scan + 1;
                if (!valid_utf8(at, len)) {
                    q->status = 17;
                    q->domain = 0;
                    q->message = str(q, "Invalid UTF-8");
                    return;
                }
                q->result = option(q, 1, (Word)bytes(q, at, len));
                return;
            }
        } else if (have >= limit || (!exact && have)) {
            Word n = have < limit ? have : limit;
            q->result = (Word)unpack(q, n ? s->buf + s->begin : 0, n);
            s->begin += n;
            return;
        }
        q->scan=scan;
        int n = fill_stream(x, limit + (line ? 2 : 0));
        if (n < 0)
            return;
        if (!n) {
            if (have || exact) {
                s->begin = s->end;
                q->status = EARLY_EOF;
            } else
                q->result = line ? option(q, 0, 0) : (Word)unpack(q, 0, 0);
            return;
        }
    }
}
static SocketState *new_state(NetRequest *q) {
    SocketState *s = alloc(q, sizeof(*s));
    *s = (SocketState){0};
    return s;
}
static void datagram(Session *x) {
    NetRequest *q = x->q;
    int sending = q->method == SO_SEND;
    Word limit = q->mask & 64 ? q->arg[6] : 65507;
    U8 *data;
    if (sending) {
        Bytes *text = (Bytes *)q->arg[5], *host = (Bytes *)q->arg[0];
        Vector *raw = (Vector *)q->arg[7], *dest = (Vector *)q->arg[8];
        limit = raw ? raw->n : text->n;
        if (limit > 65507) {
            q->status = DATAGRAM_LIMIT;
            return;
        }
        data = (raw ? packed(q, raw) : text)->s;
        Word port = dest ? dest->v[1] : q->arg[1];
        if (!port || port > 65535) {
            q->status = BAD_ARG;
            return;
        }
        if (dest)
            host = (Bytes *)dest->v[0];
        q->host = host;
        if (!set_addr(x, host, port)) {
            if (dest || q->status != BAD_ARG)
                return;
            q->status = 0;
            Vector *v = lookup_host(x, host, x->s->family == 4 ? 1 : 2);
            if (!v)
                return;
            if (!v->n) {
                q->status = ADDRESS_MISSING;
                return;
            }
            if (!set_addr(x, (Bytes *)v->v[0], port))
                return;
        }
        if (x->s->family == 6 && x->io.sa[8] == 254 && (x->io.sa[9] & 192) == 128) {
            q->status = ADDRESS_MISSING;
            return;
        }
    } else {
        if (!limit || limit > 65507) {
            q->status = BAD_ARG;
            return;
        }
        data = 0;
    }
    while (wait_socket(x, sending)) {
        if(!data)data=alloc(q,65536);
        x->io.data = data;
        x->io.n = sending ? limit : 65536;
        int n = sock_call(x, sending ? SC_SENDTO : SC_RECVFROM);
        if (n < 0) {
            if (pending_io(x->io.error))
                continue;
            sock_fail(x);
            return;
        }
        if ((Word)n > limit) {
            q->status = DATAGRAM_LIMIT;
            return;
        }
        if (sending) {
            if ((Word)n != limit)
                q->status = OS_ERROR;
            else
                q->result = n;
            return;
        }
        Vector *v = vector(q, 2, 0);
        v->v[0] = endpoint(x);
        v->v[1] = (Word)unpack(q, data, n);
        q->result = (Word)v;
        return;
    }
}
#include "socket_http.inc"
#include "socket_ws.inc"
static void socket_dispatch(NetRequest *q) {
    Session a = {.q = q, .s = (SocketState *)q->arg[15]}, *x = &a;
    int method = q->method;
    if (method == SO_REASON) {
        q->result = (Word)(x->s->reason ? x->s->reason : str(q, ""));
        return;
    }
    if (method == SO_CODE) {
        q->result = option(q, x->s->code != 0, x->s->code);
        return;
    }
    if (method == SO_CLOSE) {
        if (x->s && x->s->live && x->s->ws) {
            x->until = tick_ms(x) + 200;
            ws_close(x, 1000);
            q->status = 0;
        }
        if (x->s)
            socket_drop(x);
        return;
    }
    Word ms = millis(q->mask & 4                                 ? (Real){.u = q->arg[2]}.d
                     : (method == SO_CONNECT || method == SO_WS) ? 10
                     : method == SO_SEND                         ? 5
                                                                 : 30);
    if (!ms) {
        q->status = BAD_ARG;
        return;
    }
    x->until = tick_ms(x) + (q->budget?q->budget:ms);
    if (method == SO_WS) {
        x->s = new_state(q);
        ws_open(x);
        return;
    }
    if (method == SO_SERVER || method == SO_CONNECT || method == SO_LISTEN || method == SO_BIND) {
        x->s = new_state(q);
        socket_open(x);
        return;
    }
    if (!x->s || !x->s->live) {
        q->status = CLOSED;
        return;
    }
    switch (method) {
    case SO_SEND:
    case SO_RECEIVE:
        datagram(x);
        break;
    case SO_LOCAL:
    case SO_PEER:
        if (sock_call(x, method == SO_LOCAL ? SC_LOCAL : SC_PEER) < 0)
            sock_fail(x);
        else
            q->result = endpoint(x);
        break;
    case SO_WS_SEND:
    case SO_WS_RECV:
        ws_messages(x);
        break;
    case SO_REQUEST:
        q->result = (Word)x->s->request;
        break;
    case SO_RESPOND:
        respond(x);
        break;
    case SO_EXCHANGE:
        if ((q->mask & 64) && q->arg[6] > STREAM_LIMIT) {
            q->status = BAD_ARG;
            break;
        }
    /* fall through */
    case SO_ACCEPT:
        while (wait_socket(x, 0)) {
            if (sock_call(x, SC_ACCEPT) >= 0) {
                SocketState *s = new_state(q);
                s->fd = x->io.handle;
                s->live = 1;
                s->family = x->s->family;
                if (method == SO_EXCHANGE) {
                    x->s = s;
                    int failure = read_request(x, q->mask & 64 ? q->arg[6] : 1048576);
                    if (failure) {
                        Word saved = q->status;
                        send_response(x, failure, str(q, ""), 0, 0);
                        q->status = saved ? saved : (failure == 413 || failure == 431 ? TOO_BIG : PROTOCOL);
                        break;
                    }
                }
                q->result = (Word)s;
                break;
            }
            if (!pending_io(x->io.error)) {
                sock_fail(x);
                break;
            }
        }
        break;
    case SO_WRITE:
    case SO_WRITE_LINE:
        stream_write(x);
        break;
    case SO_READ:
    case SO_EXACT:
    case SO_LINE:
        stream_read(x);
        break;
    default:
        q->status = BAD_ARG;
    }
}

/* A handle has one stable owner object. Its identity is never reused while
   a task or scope can still reach it, even after the OS recycles the fd. */
static void socket_execute(NetRequest *q) {
    int op = q->method;
    int opening = op == SO_CONNECT || op == SO_LISTEN || op == SO_BIND || op == SO_ACCEPT || op == SO_WS ||
                  op == SO_SERVER || op == SO_EXCHANGE;
    if (opening && __atomic_fetch_add(q->owners, 1, __ATOMIC_RELAXED) >= 1024) {
        __atomic_fetch_sub(q->owners, 1, __ATOMIC_RELAXED);
        q->status = RESOURCE_LIMIT;
        return;
    }
    socket_dispatch(q);
    if (opening) {
        if (q->status || !q->result)
            __atomic_fetch_sub(q->owners, 1, __ATOMIC_RELAXED);
        else
            ((SocketState *)q->result)->counted = 1;
    }
}

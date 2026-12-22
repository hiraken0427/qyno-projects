#include "socket_ops.h"
static int net_owned(Type t) { return t >= TY_STREAM && t <= TY_DB_TX; }
typedef struct {
    const char *name;
    Type type;
    int slot;
} SocketArg;

static void socket_args(Node *n, int op, Type result, Node *self) {
    SocketArg a[12] = {0};
    int required = 0, pos = 0;
    SocketArg host = {"host", TY_STR, 0}, port = {"port", TY_INT, 1}, timeout = {"timeout", TY_DOUBLE, 2};
    switch (op) {
    case SO_SERVER:
        a[0] = port;
        a[1] = host;
        a[2] = (SocketArg){"backlog", TY_INT, 4};
        pos = 1;
        break;
    case SO_EXCHANGE:
        a[0] = timeout;
        a[1] = (SocketArg){"max_bytes", TY_I64, 6};
        break;
    case SO_RESPOND:
        a[0] = (SocketArg){"status", TY_INT, 1};
        a[1] = (SocketArg){"body", TY_STR, 5};
        a[2] = (SocketArg){"bytes", array_type(TY_U8), 7};
        a[3] = (SocketArg){"json", TY_NONE, 10};
        a[4] = (SocketArg){"headers", TY_NONE, 9};
        a[5] = timeout;
        required = pos = 1;
        break;
    case SO_WS:
        a[0] = (SocketArg){"url", TY_STR, 0};
        a[1] = (SocketArg){"headers", TY_NONE, 9};
        a[2] = timeout;
        a[3] = (SocketArg){"max_bytes", TY_I64, 6};
        required = pos = 1;
        break;
    case SO_WS_SEND:
        a[0] = (SocketArg){"data", TY_NONE, 5};
        a[1] = timeout;
        required = pos = 1;
        break;
    case SO_WS_RECV:
        a[0] = timeout;
        break;
    case SO_CONNECT:
        a[0] = host;
        a[1] = port;
        a[2] = (SocketArg){"family", standard_type(cur_ast, "net", "Family"), 3};
        a[3] = timeout;
        required = pos = 2;
        break;
    case SO_BIND:
        a[0] = port;
        a[1] = host;
        pos = 1;
        break;
    case SO_SEND:
        a[0] = (SocketArg){"data", TY_NONE, 5};
        a[1] = (SocketArg){"peer", standard_type(cur_ast, "net", "Endpoint"), 8};
        if (n->rhs && n->rhs->next && !n->rhs->next->arg_name) {
            Node *dest = n->rhs->next;
            check_expr(dest);
            if (dest->ty != a[1].type)
                a[1] = host;
        } else
            for (Node *d = n->rhs; d; d = d->next)
                if (d->arg_name && same_name(d->arg_name->loc, d->arg_name->len, "host", 4))
                    a[1] = host;
        if (!a[1].slot) {
            a[2] = port;
            required = pos = 3;
        } else
            required = pos = 2;
        a[pos] = timeout;
        break;
    case SO_LISTEN:
        a[0] = port;
        a[1] = host;
        a[2] = (SocketArg){"backlog", TY_INT, 4};
        required = pos = 1;
        break;
    case SO_ACCEPT:
        a[0] = timeout;
        break;
    case SO_RECEIVE:
    case SO_READ:
    case SO_LINE:
    case SO_EXACT:
        a[0] = (SocketArg){op == SO_EXACT ? "count" : "max_bytes", TY_I64, 6};
        pos = 1;
        required = op == SO_EXACT;
        a[1] = timeout;
        break;
    case SO_WRITE:
    case SO_WRITE_LINE:
        a[0] = (SocketArg){op == SO_WRITE ? "data" : "text", op == SO_WRITE ? TY_NONE : TY_STR, 5};
        required = pos = 1;
        a[1] = timeout;
        break;
    default:
        break;
    }
    if (net_owned(result) && !n->net_bind)
        error_tok(n->tok, QMSG_1122);
    int named = 0, k = 0, seen = 0;
    Node **link = self ? &n->rhs : &n->lhs;
    n->net_mask = 0;
    if (self) {
        self->ty = self->var->ty;
        n->net_slots[k++] = 15;
    }
    for (; *link; k++) {
        Node *p = *link, *next = p->next;
        Token *key = p->arg_name;
        int j = k - !!self;
        if (key) {
            named = 1;
            for (j = 0; j < 12 && a[j].name; j++)
                if (same_name(key->loc, key->len, a[j].name, strlen(a[j].name)))
                    break;
        } else if (named || j >= pos)
            j = 12;
        if (j >= 12 || !a[j].name || (seen & (1 << j)))
            error_tok(p->tok, QMSG_1117, "net", n->name ? n->name : "socket");
        seen |= 1 << j;
        p->next = NULL;
        Type ty = a[j].type;
        int slot = a[j].slot;
        if (ty == TY_NONE) {
            check_expr(p);
            if (slot == 10) {
                json_metadata(n, p->ty, 0);
                ty = p->ty;
            } else if (slot == 9) {
                if (!type_is_hash_collection(p->ty) || type_model(p->ty)->map_key != TY_STR ||
                    type_model(p->ty)->map_value != TY_STR)
                    error_tok(p->tok, QMSG_1117, "net", "headers");
                ty = p->ty;
            } else if (p->ty == array_type(TY_U8)) {
                ty = p->ty;
                slot = 7;
            } else
                ty = TY_STR;
        } else
            check_expected(p, ty);
        *link = coerce(p, ty, p->tok, a[j].name);
        (*link)->next = next;
        link = &(*link)->next;
        n->net_slots[k] = slot;
        n->net_mask |= 1u << slot;
    }
    for (int j = 0; j < required; j++)
        if (!(seen & (1 << j)))
            error_tok(n->tok, QMSG_1118, a[j].name, "net", n->name ? n->name : "socket");
    if (self) {
        self->next = n->rhs;
        n->rhs = NULL;
        n->val = BI_NET_TCP_CONNECT;
    }
    if (op == SO_RESPOND && ((seen & 14) & ((seen & 14) - 1)))
        error_tok(n->tok, QMSG_1117, "net.http", "respond");
    n->nargs = k;
    n->net_method = op;
    n->kind = ND_BUILTIN;
    n->ty = result;
}
static void socket_factory(Node *n) {
    if (n->val == BI_NET_HTTP_LISTEN)
        socket_args(n, SO_SERVER, TY_SERVER, NULL);
    else if (n->val == BI_NET_WS_CONNECT || n->val == BI_NET_WS_CONNECT_ASYNC) {
        int async = n->val == BI_NET_WS_CONNECT_ASYNC;
        if (async && !n->net_direct)
            error_tok(n->tok, Q37("DIRECT", "Use await net.ws.connect_async(...) to acquire net.ws.Connection", "net.ws.Connection は await net.ws.connect_async(...) で取得してください"));
        socket_args(n, SO_WS, TY_WS, NULL);
        if (async) {
            n->net_async = 1;
            n->ty = task_type(TY_WS);
        }
    } else if (n->val == BI_NET_UDP_BIND)
        socket_args(n, SO_BIND, TY_UDP, NULL);
    else if (n->val == BI_NET_TCP_LISTEN)
        socket_args(n, SO_LISTEN, TY_LISTENER, NULL);
    else
        socket_args(n, SO_CONNECT, TY_STREAM, NULL);
}
static int socket_member(Node *n) {
    Node *self = n->lhs;
    if (!self || self->kind != ND_VAR || !self->var || !net_owned(self->var->ty))
        return 0;
    if(self->var->ty==TY_DB||self->var->ty==TY_DB_TX)return db_member(n);
    Type t = self->var->ty, out = TY_NONE;
    int op = 0;
    const char *s = n->name;
    char base[48];
    size_t len = strlen(s);
    if (len > 6 && len < sizeof(base) && !strcmp(s + len - 6, "_async")) {
        if (!n->net_direct)
            error_tok(n->tok, Q37("DIRECT", "Borrowed connection: use await %.*s.%s(...) directly",
                "接続を借用する操作には直接 await %.*s.%s(...) を使用してください"),
                self->var->name_len, self->var->name, s);
        memcpy(base, s, len - 6);
        base[len - 6] = 0;
        s = base;
        n->net_async = 1;
    }
    if (n->kind == ND_FIELD) {
        if ((t == TY_STREAM || t == TY_LISTENER || t == TY_UDP || t == TY_SERVER) && !strcmp(s, "local"))
            op = SO_LOCAL;
        if (t == TY_STREAM && !strcmp(s, "peer"))
            op = SO_PEER;
        out = standard_type(cur_ast, "net", "Endpoint");
        if (t == TY_EXCHANGE && !strcmp(s, "request")) {
            op = SO_REQUEST;
            out = standard_type(cur_ast, "net.http", "Request");
        }
        if (t == TY_WS && !strcmp(s, "close_code")) {
            op = SO_CODE;
            out = checked_option_type(n->tok, TY_INT);
        }
        if (t == TY_WS && !strcmp(s, "close_reason")) {
            op = SO_REASON;
            out = TY_STR;
        }
    } else if (!strcmp(s, "close")) {
        op = SO_CLOSE;
        out = TY_VOID;
    } else if (t == TY_WS) {
        if (!strcmp(s, "send")) {
            op = SO_WS_SEND;
            out = TY_I64;
        }
        if (!strcmp(s, "receive")) {
            op = SO_WS_RECV;
            out = checked_option_type(n->tok, standard_type(cur_ast, "net.ws", "Message"));
        }
    } else if (t == TY_SERVER && !strcmp(s, "accept")) {
        op = SO_EXCHANGE;
        out = TY_EXCHANGE;
    } else if (t == TY_EXCHANGE && !strcmp(s, "respond")) {
        op = SO_RESPOND;
        out = TY_VOID;
    } else if (t == TY_LISTENER && !strcmp(s, "accept")) {
        op = SO_ACCEPT;
        out = TY_STREAM;
    } else if (t == TY_UDP) {
        if (!strcmp(s, "send_to")) {
            op = SO_SEND;
            out = TY_I64;
        }
        if (!strcmp(s, "receive")) {
            op = SO_RECEIVE;
            out = standard_type(cur_ast, "net.udp", "Datagram");
        }
    } else if (t == TY_STREAM) {
        if (!strcmp(s, "read")) {
            op = SO_READ;
            out = array_type(TY_U8);
        }
        if (!strcmp(s, "read_exact")) {
            op = SO_EXACT;
            out = array_type(TY_U8);
        }
        if (!strcmp(s, "read_line")) {
            op = SO_LINE;
            out = checked_option_type(n->tok, TY_STR);
        }
        if (!strcmp(s, "write")) {
            op = SO_WRITE;
            out = TY_I64;
        }
        if (!strcmp(s, "write_line")) {
            op = SO_WRITE_LINE;
            out = TY_I64;
        }
    }
    if (!op || (n->net_async && (n->kind == ND_FIELD || op == SO_CLOSE)))
        error_tok(n->tok, QMSG_0445, type_name(t), s);
    socket_args(n, op, out, self);
    if (n->net_async)
        n->ty = task_type(out);
    return 1;
}
static Node *socket_node(int kind, Token *tok) {
    Node *n = calloc(1, sizeof(*n));
    if (!n)
        fatal(QMSG_0437);
    n->kind = kind;
    n->tok = tok;
    return n;
}
/* Enter the guard only after a successful declaration. Ordinary try cleanup
   handles return, loop exits and errors without fabricating an open handle. */
static Node *resource_guard(Node *decl) {
    Token *tok = decl->tok;
    Node *scope = socket_node(ND_TRY, tok), *self = socket_node(ND_VAR, tok),
         *close = socket_node(ND_MODEL_METHOD, tok);
    self->var = decl->var;
    close->lhs = self;
    if (decl->var->ty==TY_FILE) {
        close->kind=ND_BUILTIN;
        close->val=BI_FILE_CLOSE;
        close->nargs=1;
    } else close->name = "close";
    close->net_cleanup = 1;
    scope->var = hidden_local(standard_type(cur_ast, "lib", "Error"), NULL, 0, tok);
    scope->ref_temp = hidden_local(TY_ADDR, NULL, 0, tok);
    scope->then = decl->next;
    scope->rhs = socket_node(ND_EXPR_STMT, tok);
    scope->rhs->lhs = close;
    return scope;
}
static void socket_after_close(Node *list, Var *v) {
    for (Node *n = list; n; n = n->next) {
        if (n->kind == ND_MODEL_METHOD && n->lhs && n->lhs->var == v && !strcmp(n->name, "close"))
            continue;
        if (n->kind == ND_VAR && n->var == v)
            error_tok(n->tok, QMSG_1123);
        socket_after_close(n->lhs, v);
        socket_after_close(n->rhs, v);
        socket_after_close(n->cond, v);
    }
}

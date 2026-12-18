#include "../binary/type.inc"
typedef struct {
    const char *name;
    Type type;
} NetParam;
static void check_network(Node *n)
{
    Builtin b = n->val;
    if(b>=BI_NET_BIN_ENCODE){binary_check(n);return;}
    if(b==BI_NET_DB_OPEN||b==BI_NET_DB_MEMORY){db_factory(n);return;}
    if(b>=BI_NET_RESOLVE_ASYNC && b<=BI_NET_TCP_CONNECT_ASYNC){
        if(!cur_func || !cur_func->is_async)error_tok(n->tok,QMSG_0861);
        if(b==BI_NET_TCP_CONNECT_ASYNC && !n->net_direct)error_tok(n->tok, Q37("DIRECT", "Use await net.tcp.connect_async(...) to acquire net.tcp.Stream", "net.tcp.Stream は await net.tcp.connect_async(...) で取得してください"));
        n->val=b==BI_NET_RESOLVE_ASYNC?BI_NET_RESOLVE:BI_NET_GET+(b-BI_NET_GET_ASYNC);
        check_network(n);
        n->net_async=1;n->ty=task_type(n->ty);return;
    }
    if(b>=BI_NET_TCP_CONNECT){socket_factory(n);return;}
    NetParam args[16] = {0};
    int required = 0, positional = 0;
    Type family = standard_type(cur_ast, "net", "Family");
    n->ty = array_type(TY_STR);
    switch (b) {
    case BI_NET_HOSTNAME:
        n->ty = TY_STR;
        break;
    case BI_NET_ADDRESSES:
        args[0] = (NetParam){"family", family};
        args[1] = (NetParam){"loopback", TY_BOOL};
        break;
    case BI_NET_RESOLVE:
        required = positional = 1;
        args[0] = (NetParam){"host", TY_STR};
        args[1] = (NetParam){"family", family};
        args[2] = (NetParam){"timeout", TY_DOUBLE};
        break;
    case BI_NET_ENCODE:
    case BI_NET_DECODE:
    case BI_NET_B64_ENCODE:
    case BI_NET_B64_DECODE: {
        int text = b == BI_NET_ENCODE || b == BI_NET_B64_DECODE;
        n->ty = text ? array_type(TY_U8) : TY_STR;
        required = positional = 1;
        args[0] = text ? (NetParam){"text", TY_STR} : (NetParam){"data", array_type(TY_U8)};
        if (b == BI_NET_ENCODE || b == BI_NET_DECODE) {
            positional = 2;
            args[1] = (NetParam){"encoding", TY_STR};
            args[2] = (NetParam){"bom", TY_BOOL};
        }
        break;
    }
    case BI_NET_URL_JOIN:
        required = positional = 2;
        args[0] = (NetParam){"base", TY_STR};
        args[1] = (NetParam){"reference", TY_STR};
        n->ty = TY_STR;
        break;
    case BI_NET_URL_PARSE:
    case BI_NET_URL_ENCODE:
    case BI_NET_URL_DECODE:
        required = positional = 1;
        args[0] = (NetParam){"text", TY_STR};
        n->ty = b == BI_NET_URL_PARSE ? standard_type(cur_ast, "net.url", "Url") : TY_STR;
        break;
    case BI_NET_JSON_PARSE:
    case BI_NET_JSON_READ:
        required = positional = 1;
        args[0] = (NetParam){b == BI_NET_JSON_PARSE ? "text" : "path", TY_STR};
        args[1] = (NetParam){"type", TY_NONE};
        if (b == BI_NET_JSON_READ)
            args[2] = (NetParam){"max_bytes", TY_I64};
        n->ty = standard_type(cur_ast, "io.json", "Value");
        break;
    case BI_NET_JSON_FORMAT:
    case BI_NET_JSON_WRITE: {
        int slot = b == BI_NET_JSON_WRITE;
        required = positional = 1 + slot;
        if (slot)
            args[0] = (NetParam){"path", TY_STR};
        args[slot] = (NetParam){"value", TY_NONE};
        args[slot + 1] = (NetParam){"indent", TY_INT};
        n->ty = slot ? TY_I64 : TY_STR;
        break;
    }
    case BI_NET_GET:
    case BI_NET_HEAD:
    case BI_NET_POST:
    case BI_NET_PUT:
    case BI_NET_PATCH:
    case BI_NET_DELETE:
    case BI_NET_DOWNLOAD:
    case BI_NET_UPLOAD:
        required = positional = 1;
        args[0] = (NetParam){"url", TY_STR};
        args[1] = (NetParam){"headers", TY_NONE};
        args[2] = (NetParam){"timeout", TY_DOUBLE};
        args[3] = (NetParam){"max_bytes", TY_I64};
        args[4] = (NetParam){"redirects", TY_INT};
        if (b == BI_NET_POST || b == BI_NET_PUT || b == BI_NET_PATCH) {
            args[5] = (NetParam){"body", TY_STR};
            args[6] = (NetParam){"bytes", array_type(TY_U8)};
            args[7] = (NetParam){"json", TY_NONE};
        }
        if (b == BI_NET_DOWNLOAD || b == BI_NET_UPLOAD) {
            positional = 2;
            args[8] = (NetParam){"path", TY_STR};
            if (b == BI_NET_DOWNLOAD)
                args[9] = (NetParam){"overwrite", TY_BOOL};
            else {
                args[4] = (NetParam){0};
                args[10] = (NetParam){"max_upload_bytes", TY_I64};
                args[11] = (NetParam){"method", TY_STR};
            }
        }
        n->ty = standard_type(cur_ast, "net.http", b == BI_NET_DOWNLOAD ? "Download" : "Response");
        break;
    default:
        break;
    }
    int named = 0, k = 0;
    n->net_mask = 0;
    for (Node **link = &n->lhs; *link; link = &(*link)->next, k++) {
        Node *p = *link, *next = p->next;
        Token *name = p->arg_name;
        int j = k;
        if (name) {
            named = 1;
            for (j = 0; j < 16; j++)
                if (args[j].name && same_name(name->loc, name->len, args[j].name, strlen(args[j].name)))
                    break;
        } else if (named || j >= positional)
            j = 16;
        if (!name && positional == 2 && j == 1 && (b == BI_NET_DOWNLOAD || b == BI_NET_UPLOAD))
            j = 8;
        if (j >= 16 || !args[j].name || (n->net_mask & (1u << j)))
            error_tok(name ? name : p->tok, QMSG_1117, builtin_namespace(b), builtin_name(b));
        n->net_slots[k] = j;
        n->net_mask |= 1u << j;
        p->next = NULL;
        if (b >= BI_NET_GET && b <= BI_NET_UPLOAD && j == 1) {
            check_expr(p);
            if (!type_is_hash_collection(p->ty) || type_model(p->ty)->map_key != TY_STR ||
                type_model(p->ty)->map_value != TY_STR)
                error_tok(p->tok, QMSG_1117, builtin_namespace(b), builtin_name(b));
            p->next = next;
            continue;
        }
        if (!args[j].type) {
            if (b == BI_NET_JSON_PARSE || b == BI_NET_JSON_READ)
                n->ty = json_target(p);
            else {
                check_expr(p);
                json_metadata(n, p->ty, 0);
            }
            p->next = next;
            continue;
        }
        check_expected(p, args[j].type);
        *link = coerce(p, args[j].type, p->tok, args[j].name);
        (*link)->next = next;
    }
    if (b >= BI_NET_GET && b <= BI_NET_UPLOAD) {
        unsigned bodies = n->net_mask & 224;
        if (bodies & (bodies - 1))
            error_tok(n->tok, QMSG_1117, builtin_namespace(b), builtin_name(b));
    }
    if (b == BI_NET_ENCODE || b == BI_NET_DECODE) {
        int ascii = 0, bom = 0, i = 0;
        for (Node *p = n->lhs; p; p = p->next, i++)
            if (n->net_slots[i] && is_const_expr(p)) {
                Value val = eval_const(p);
                if (n->net_slots[i] == 2) {
                    bom = val.i;
                    continue;
                }
                char s[12] = {0};
                if (val.len < 1 || val.len > 10)
                    error_tok(p->tok, QMSG_1119);
                for (int j = 0; j < val.len; j++) {
                    int ch = val.s[j];
                    if (!ch)
                        error_tok(p->tok, QMSG_1119);
                    s[j] = ch >= 'A' && ch <= 'Z' ? ch + 32 : ch;
                }
                ascii = !strcmp(s, "ascii");
                if (!ascii && strcmp(s, "utf-8") && strcmp(s, "utf8") && strcmp(s, "utf-16le") &&
                    strcmp(s, "utf16le") && strcmp(s, "utf-16be") && strcmp(s, "utf16be"))
                    error_tok(p->tok, QMSG_1119);
            }
        if (ascii && bom)
            error_tok(n->tok, QMSG_1119);
    }
    if (b == BI_NET_JSON_PARSE || b == BI_NET_JSON_READ)
        json_metadata(n, n->ty, 1);
    if ((b == BI_NET_DOWNLOAD || b == BI_NET_UPLOAD) && !(n->net_mask & 256))
        error_tok(n->tok, QMSG_1118, "path", builtin_namespace(b), builtin_name(b));
    for (int j = 0; j < required; j++)
        if (!(n->net_mask & (1u << j)))
            error_tok(n->tok, QMSG_1118, args[j].name, builtin_namespace(b), builtin_name(b));
}

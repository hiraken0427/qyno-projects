typedef struct {
    const char *name;
    Type type;
} NetParam;
static void check_network(Node *n)
{
    Builtin b = n->val;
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
            for (j = 0; j < 16 && args[j].name; j++)
                if (same_name(name->loc, name->len, args[j].name, strlen(args[j].name)))
                    break;
        } else if (named || j >= positional)
            j = 16;
        if (j >= 16 || !args[j].name || (n->net_mask & (1u << j)))
            error_tok(name ? name : p->tok, QMSG_1117, builtin_namespace(b), builtin_name(b));
        n->net_slots[k] = j;
        n->net_mask |= 1u << j;
        p->next = NULL;
        check_expected(p, args[j].type);
        *link = coerce(p, args[j].type, p->tok, args[j].name);
        (*link)->next = next;
    }
    for (int j = 0; j < required; j++)
        if (!(n->net_mask & (1u << j)))
            error_tok(n->tok, QMSG_1118, args[j].name, builtin_namespace(b), builtin_name(b));
}

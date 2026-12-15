static void binary_invalid(Node *n) {
    error_tok(n->tok, "%s",
              diagnostic_japanese ? "バイナリ操作の引数または型が正しくありません"
                                  : "Invalid binary operation argument or type");
}
static void binary_check(Node *n) {
    int b = n->val;
    if (b >= BI_NET_GZ_COMPRESS) {
        int write = b == BI_NET_GZ_WRITE, read = b == BI_NET_GZ_READ;
        Type bytes = array_type(TY_U8);
        n->nargs = 0;
        for (Node **it = &n->lhs; *it; it = &(*it)->next) {
            Node *p = *it;
            if (!n->nargs && !p->arg_name)
                db_arg(n, it, 0, read || write ? TY_STR : bytes);
            else if (write && n->nargs == 1 && !p->arg_name)
                db_arg(n, it, 1, bytes);
            else if (db_key(p, "max_bytes"))
                db_arg(n, it, 2, TY_I64);
            else if ((write || b == BI_NET_GZ_COMPRESS) && db_key(p, "level"))
                db_arg(n, it, 3, TY_INT);
            else
                binary_invalid(p);
        }
        if (!(n->net_mask & 1) || (write && !(n->net_mask & 2)))
            binary_invalid(n);
        n->ty = write ? TY_I64 : bytes;
        return;
    }
    int read = b == BI_NET_BIN_READ, write = b == BI_NET_BIN_WRITE, decode = b == BI_NET_BIN_DECODE || read;
    Type t = TY_NONE;
    n->nargs = 0;
    for (Node **it = &n->lhs; *it; it = &(*it)->next) {
        Node *p = *it;
        if (!n->nargs) {
            if (p->arg_name)
                binary_invalid(p);
            db_arg(n, it, 0, read || write ? TY_STR : decode ? array_type(TY_U8) : TY_NONE);
            if (!read && !write && !decode)
                t = p->ty;
        } else if (write && n->nargs == 1 && !p->arg_name) {
            db_arg(n, it, 1, TY_NONE);
            t = p->ty;
        } else if (decode && db_key(p, "type") && t == TY_NONE) {
            t = json_target(p);
            n->net_slots[n->nargs++] = 3;
        } else if (db_key(p, "max_bytes"))
            db_arg(n, it, 2, TY_I64);
        else
            binary_invalid(p);
    }
    if (!t || !n->nargs)
        binary_invalid(n);
    json_metadata(n, t, 2);
    n->ty = write ? TY_I64 : decode ? t : array_type(TY_U8);
}

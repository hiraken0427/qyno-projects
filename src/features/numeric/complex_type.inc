/* Complex constructors retain argument source order, including named slots. */
static void check_complex_constructor(Node *node)
{
    Node *arg; int next = 0, named = 0, used[2] = {0};
    node->ty = node->cmp_ty;
    for (arg=node->lhs;arg;arg=arg->next) wide_literal_context(arg,complex_component(node->ty));
    if (node->nargs > 2) error_tok(node->tok, QMSG_0120);
    if (node->nargs == 1 && !node->lhs->arg_name) {
        check_expr(node->lhs);
        if (type_is_complex(node->lhs->ty)) { node->kind = ND_CAST; return; }
    }
    for (arg = node->lhs; arg; arg = arg->next) {
        int slot;
        if (arg->arg_name) { slot = arg->option_index; named = 1; }
        else { if (named) error_tok(arg->tok, QMSG_0509); slot = next++; }
        if (slot > 1 || used[slot]) error_tok(arg->tok, QMSG_0119);
        used[slot] = 1; arg->option_index = slot;
        check_expr(arg);
        if (!is_numeric(arg->ty)) error_tok(arg->tok, QMSG_0117);
    }
}
static Value pair_const(Node *node, int op, Value a, Value b, Type to)
{
    Value out = {.ty=to};
    WideBits raw = value_bits(b);
    WideRequest w = {.op=W_PAIR,.aux=op,.buffer=(char *)&out.pair[1]};
    w.ty = type_is_complex(to) ? complex_tag(to) : to==TY_BOOL ? 1 : wide_tag(to);
    w.from = type_is_complex(a.ty) ? complex_tag(a.ty) : wide_tag(a.ty);
    if (type_is_complex(a.ty)) w.a.lo = (uintptr_t)a.pair;
    else w.a = value_bits(a);
    w.b.lo = type_is_complex(b.ty) ? (uintptr_t)b.pair : b.ty==TY_QUAD ? (uintptr_t)&raw : raw.lo;
    wide_execute(&w);
    if (w.status) const_error(node,w.status==3?QMSG_0077:QMSG_0648);
    if (!type_is_complex(to)) return bits_value(w.out,to);
    out.pair[0] = w.out;
    return out;
}

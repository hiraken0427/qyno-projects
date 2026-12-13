static Type analysis_real(Type a, Type b)
{
    return a == TY_QUAD || b == TY_QUAD || (type_is_integer(a) && integer_width(a) >= 64) ||
                   (type_is_integer(b) && integer_width(b) >= 64)
               ? TY_QUAD
               : TY_DOUBLE;
}
static void check_math_range(Node *node, int op)
{
    int linear = op == NM_LINSPACE;
    Node *chain = node->lhs;
    if (node->nargs != 1 + linear || chain->kind != ND_CHAIN || chain->arg_name)
        math_bad(node);
    Node *a = chain->lhs, *b = a->next;
    if (!b || b->next || a->rhs->kind != ND_VAR)
        math_bad(node);
    int down = a->val == CMP_GT || a->val == CMP_GE;
    if ((!down && a->val != CMP_LT && a->val != CMP_LE) ||
        (down ? (b->val != CMP_GT && b->val != CMP_GE) : (b->val != CMP_LT && b->val != CMP_LE)))
        math_bad(node);
    int open = a->val == CMP_GT || a->val == CMP_LT;
    if ((linear && open) || (node->inc && node->inc_sign != (down ? -1 : 1)))
        math_bad(node);
    node->numeric_flags = down + 2 * open + 4 * (b->val == CMP_LT || b->val == CMP_GT);
    Node *x = a->lhs, *y = b->rhs, *z = linear ? chain->next : node->inc;
    node->inc = NULL;
    node->lhs = x;
    x->next = y;
    y->next = z;
    node->nargs = z ? 3 : 2;
    node->numeric_slots[1] = 1;
    node->numeric_slots[2] = 2;
    check_expr(x);
    check_expr(y);
    if (!is_numeric(x->ty) || !is_numeric(y->ty))
        math_bad(node);
    Type base = analysis_real(x->ty, y->ty);
    if (!linear) {
        if (!type_is_integer(x->ty) || !type_is_integer(y->ty))
            math_bad(node);
        base = integer_common(x->ty, y->ty);
        if (base == TY_NONE)
            math_bad(node);
    }
    if (z) {
        check_expr(z);
        if (z->arg_name || (linear ? z->ty != TY_INT : !type_is_integer(z->ty)))
            math_bad(node);
        if (is_const_expr(z) &&
            compare_values(eval_const(z), (Value){.ty = z->ty}, linear ? CMP_LT : CMP_LE))
            error_tok(z->tok, QMSG_1106);
    }
    node->ty = array_type(base);
}

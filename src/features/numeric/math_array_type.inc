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
static Type nm_rank_type(Type base, int rank)
{
    while (rank--)
        base = array_type(base);
    return base;
}
static int check_elementwise(Node *node, int op)
{
    Node *a = node->lhs, *b = node->rhs;
    int left = array_rank(a->ty), right = b ? array_rank(b->ty) : 0;
    if (!left && !right)
        return 0;
    if (left && right && left != right)
        error_tok(node->tok, QMSG_1112);
    Type x = array_base(a->ty), y = b ? array_base(b->ty) : TY_NONE, base = x;
    if (!is_number(x) || (b && !is_number(y)))
        error_tok(node->tok, QMSG_0019, type_name(x), type_name(y));
    if (op == NM_EPOW) {
        if (type_is_real(y) && is_numeric(x)) {
            op = NM_POW_REAL;
            base = math_precision(math_precision(TY_HALF, x), y);
        } else if (!type_is_integer(y))
            error_tok(node->tok, QMSG_0092, type_name(y));
    } else if (b) {
        Node l = {.kind = ND_VAR, .ty = x, .tok = a->tok}, r = {.kind = ND_VAR, .ty = y, .tok = b->tok};
        base = binary_type(left ? &l : a, right ? &r : b);
    } else if (op == NM_EABS && type_is_complex(x))
        base = complex_component(x);
    else if (op == NM_ESQRT && type_is_integer(x))
        base = type_is_wide(x) ? TY_QUAD : TY_DOUBLE;
    node->kind = ND_BUILTIN;
    node->val = BI_MATH_SIGN;
    node->numeric_operation = op;
    node->ty = nm_rank_type(base, left ? left : right);
    if (b) {
        a->next = b;
        node->rhs = NULL;
        node->numeric_slots[1] = 1;
    }
    node->nargs = b ? 2 : 1;
    return 1;
}

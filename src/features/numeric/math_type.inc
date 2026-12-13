/* Argument slots follow the written order; the engine receives canonical positions. */
static int math_tag(Type ty) { return ty == TY_BOOL ? 1 : wide_tag(ty); }
static Type math_precision(Type p, Type ty)
{
    if (type_is_integer(ty))
        ty = integer_width(ty) == 128 ? TY_QUAD : TY_DOUBLE;
    return real_common(p, ty);
}

static Value eval_numeric(Node *node)
{
    MathRequest q = {0};
    WideBits raw[6];
    int k = 0;
    q.op = node->val - BI_MATH_SIGN;
    q.to = math_tag(node->ty);
    for (Node *p = node->lhs; p; p = p->next) {
        int j = node->numeric_slots[k++];
        raw[j] = value_bits(eval_const(p));
        q.tag[j] = math_tag(p->ty);
        q.arg[j] = type_is_wide(p->ty) && p->ty != TY_HALF ? (uintptr_t)&raw[j] : raw[j].lo;
    }
    WideRequest r = {0};
    r.op = W_MATH;
    r.input = (const char *)&q;
    wide_execute(&r);
    if (q.status)
        const_error(node, q.status == NM_ZERO       ? QMSG_1110
                          : q.status == NM_FINITE   ? QMSG_1111
                          : q.status == NM_OVERFLOW ? QMSG_1109
                                                    : QMSG_1106);
    return bits_value(q.result, node->ty);
}

static void math_bad(Node *node) { error_tok(node->tok, QMSG_1107, builtin_name((Builtin)node->val)); }

static void check_numeric(Node *node)
{
    static const int arity[] = {
#define MATH_API(id, ns, name, n) n,
#include "math_api.def"
#undef MATH_API
    };
    int op = node->val - BI_MATH_SIGN;
    int reverse = 0, range = 0;
    if (op == NM_REMAP && node->nargs == 3) {
        Node *chain = node->lhs;
        if (chain->kind != ND_CHAIN || chain->arg_name)
            error_tok(node->tok, QMSG_1108);
        Node *a = chain->lhs, *b = a->next;
        if (!b || b->next || b->val != a->val || (a->val != CMP_LE && a->val != CMP_GE))
            error_tok(node->tok, QMSG_1108);
        reverse = a->val == CMP_GE;
        range = 1;
        node->lhs = a->lhs;
        a->lhs->next = a->rhs;
        a->rhs->next = b->rhs;
        b->rhs->next = chain->next;
        node->nargs = 5;
    }
    int need = arity[op], k = 0, used = 0;
    if (node->nargs < need || node->nargs > (op == NM_ISCLOSE ? 4 : need))
        math_bad(node);
    Type precision = TY_HALF;
    for (Node *p = node->lhs; p; p = p->next, k++) {
        int j = k;
        if (range && k < 3)
            j = k == 1 ? 0 : (k == 0) ^ reverse ? 1 : 2;
        if (p->arg_name) {
            if (op != NM_ISCLOSE || k < 2)
                math_bad(node);
            Token *name = p->arg_name;
            j = same_name(name->loc, name->len, "rtol", 4)   ? 2
                : same_name(name->loc, name->len, "atol", 4) ? 3
                                                             : -1;
            if (j < 0)
                error_tok(name, QMSG_0934, name->len, name->loc);
            if (used & (1 << j))
                error_tok(name, QMSG_0935, name->len, name->loc);
        } else if (k >= need)
            math_bad(node);
        used |= 1 << j;
        node->numeric_slots[k] = j;
        check_expr(p);
        if (!is_numeric(p->ty))
            math_bad(node);
        if (k < need)
            precision = math_precision(precision, p->ty);
        if (k >= need && is_const_expr(p) && compare_values(eval_const(p), (Value){.ty = p->ty}, CMP_LT))
            error_tok(p->tok, QMSG_1106);
    }
    Node *x = node->lhs;
    node->ty = precision;
    switch (op) {
    case NM_SIGN:
        node->ty = TY_INT;
        break;
    case NM_ISFINITE:
    case NM_ISINF:
    case NM_ISNAN:
    case NM_ISCLOSE:
        node->ty = TY_BOOL;
        break;
    case NM_GCD:
    case NM_LCM:
        if (!type_is_integer(x->ty) || x->ty != x->next->ty)
            math_bad(node);
        node->ty = x->ty;
        break;
    case NM_COPYSIGN:
        if (!type_is_real(x->ty) || !type_is_real(x->next->ty))
            math_bad(node);
        node->ty = x->ty;
        break;
    case NM_TRUNC:
    case NM_ROUNDEVEN:
        node->ty = x->ty;
        break;
    }
    if (is_const_expr(node))
        (void)eval_numeric(node);
}

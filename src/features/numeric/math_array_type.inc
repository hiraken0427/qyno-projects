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
    if (!chain || chain->kind != ND_CHAIN) math_bad(node);
    RangeSpec spec = range_spec(chain);
    if (!linear && node->nargs == 2 && chain->next->arg_name) {
        Node *update = chain->next;
        Token *name = spec.middle->tok;
        if ((update->kind != ND_ADD && update->kind != ND_SUB) || update->lhs->kind != ND_VAR ||
            update->arg_name->len != name->len || update->lhs->tok->len != name->len ||
            memcmp(update->arg_name->loc, name->loc, name->len) ||
            memcmp(update->lhs->tok->loc, name->loc, name->len))
            math_bad(node);
        node->inc = update->rhs;
        node->inc_sign = update->kind == ND_ADD ? 1 : -1;
        chain->next = NULL;
        node->nargs = 1;
    }
    if (node->nargs != 1 + linear || (linear && spec.start_open) ||
        (node->inc && node->inc_sign != (spec.descending ? -1 : 1)))
        math_bad(node);
    node->numeric_flags = spec.descending + 2 * spec.start_open + 4 * spec.stop_open;
    Node *x = spec.start, *y = spec.stop, *z = linear ? chain->next : node->inc;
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
/* Resolve required and named parameters without changing evaluation order. */
static void nm_args(Node *node, int required, const char *const options[], int count, Node **args)
{
    if (node->nargs < required || node->nargs > required + count)
        math_bad(node);
    int k = 0;
    for (Node *p = node->lhs; p; p = p->next, k++) {
        int j = k;
        Token *name = p->arg_name;
        if (k < required) {
            if (name)
                math_bad(node);
        } else {
            if (!name)
                math_bad(node);
            for (j = required; j < required + count; j++)
                if (same_name(name->loc, name->len, options[j - required], strlen(options[j - required])))
                    break;
            if (j == required + count)
                error_tok(name, QMSG_0934, name->len, name->loc);
            if (args[j])
                error_tok(name, QMSG_0935, name->len, name->loc);
        }
        args[j] = p;
        node->numeric_slots[k] = j;
        check_expr(p);
    }
}
static Type nm_input(Node *p, int rank, int complex_ok)
{
    Type t = array_base(p->ty);
    if (array_rank(p->ty) != rank || !(complex_ok ? is_number(t) : is_numeric(t)))
        error_tok(p->tok, QMSG_1113);
    return t;
}
static Type nm_sum_type(Type t)
{
    if (type_is_real(t))
        return t == TY_QUAD ? TY_QUAD : TY_DOUBLE;
    int wide = integer_width(t) >= 64;
    return integer_unsigned(t) ? (wide ? TY_U128 : TY_U64) : (wide ? TY_I128 : TY_I64);
}
static void check_stats(Node *node, int op)
{
    Node *p[2] = {0};
    const char *options[] = {"ddof"};
    nm_args(node, op >= NM_QUANTILE ? 2 : 1, options, op == NM_VAR || op == NM_STD, p);
    Type t = nm_input(p[0], 1, 0);
    if (p[1]) {
        nm_input(p[1], 0, 0);
        if (op < NM_QUANTILE && p[1]->ty != TY_INT)
            math_bad(node);
        if (is_const_expr(p[1])) {
            Value v = eval_const(p[1]);
            if (compare_values(v, (Value){.ty = v.ty}, CMP_LT))
                error_tok(p[1]->tok, QMSG_1106);
            if (op >= NM_QUANTILE) {
                int lim = op == NM_QUANTILE ? 1 : 100;
                if (compare_values(v,
                                   wide_calculate(node, W_CONVERT, (Value){.ty = TY_INT, .i = lim},
                                                  (Value){0}, v.ty, 0),
                                   CMP_GT))
                    error_tok(p[1]->tok, QMSG_1106);
            }
        }
    }
    node->ty = (op == NM_ARGMIN || op == NM_ARGMAX) ? TY_INT
               : op >= NM_MEDIAN                    ? analysis_real(t, t)
                                                    : nm_sum_type(t);
    if (op == NM_CUMSUM || op == NM_CUMPROD)
        node->ty = array_type(node->ty);
}
static void check_calculus(Node *node, int op)
{
    Node *p[3] = {0};
    int n = op == NM_DIFF ? 1 : op == NM_INTERP ? 3 : 2;
    nm_args(node, n, NULL, 0, p);
    Type out = TY_DOUBLE;
    for (int j = 0; j < n; j++) {
        int rank = j == 0 && op == NM_INTERP && !type_is_array(p[j]->ty) ? 0 : 1;
        out = analysis_real(out, nm_input(p[j], rank, 0));
    }
    node->ty = op == NM_TRAPEZOID || (op == NM_INTERP && !array_rank(p[0]->ty)) ? out : array_type(out);
}
static void check_matrix(Node *node, int op)
{
    Node *p[2] = {0};
    nm_args(node, op == NM_NORM || op == NM_TRANSPOSE ? 1 : 2, NULL, 0, p);
    int first = array_rank(p[0]->ty), second = p[1] ? array_rank(p[1]->ty) : 0;
    if (op == NM_MATMUL && first == 1 && second == 1)
        error_tok(node->tok, QMSG_1114);
    if (op == NM_NORM        ? (first < 1 || first > 2)
        : op == NM_TRANSPOSE ? first != 2
        : op == NM_MATMUL    ? (first != 2 || second < 1 || second > 2)
                             : (first != 1 || second != 1))
        math_bad(node);
    Type a = nm_input(p[0], first, 1), b = p[1] ? nm_input(p[1], second, 1) : a;
    if (type_is_complex(a) != type_is_complex(b))
        math_bad(node);
    Type base = type_is_complex(a) ? (op == NM_NORM ? TY_DOUBLE : TY_C128) : analysis_real(a, b);
    node->ty = op == NM_TRANSPOSE ? p[0]->ty : op == NM_MATMUL ? nm_rank_type(base, second) : base;
}
static void check_solver(Node *node, int op)
{
    Node *p[3] = {0};
    nm_args(node, op == NM_POLYFIT ? 3 : 2, NULL, 0, p);
    int rank = op == NM_POLYVAL && !type_is_array(p[1]->ty) ? 0 : 1;
    Type a = nm_input(p[0], op == NM_SOLVE || op == NM_LSTSQ ? 2 : 1, 0), b = nm_input(p[1], rank, 0);
    if (p[2]) {
        if (p[2]->ty != TY_INT)
            math_bad(node);
        if (is_const_expr(p[2]) && eval_const(p[2]).i < 0)
            error_tok(p[2]->tok, QMSG_1106);
    }
    node->ty = nm_rank_type(analysis_real(a, b), rank);
}
static void check_fourier(Node *node, int op)
{
    int freq = op == NM_FFTFREQ || op == NM_RFFTFREQ;
    Node *p[2] = {0};
    const char *option[] = {freq ? "d" : "n"};
    int positional = freq && node->nargs == 2 && !node->lhs->next->arg_name;
    nm_args(node, 1 + positional, option, !positional && (freq || op == NM_IRFFT), p);
    if (freq) {
        if (p[0]->ty != TY_INT)
            math_bad(node);
        if (is_const_expr(p[0]) && eval_const(p[0]).i <= 0)
            error_tok(p[0]->tok, QMSG_1106);
        if (p[1]) {
            if (!is_numeric(p[1]->ty))
                math_bad(node);
            p[0]->next = coerce(p[1], TY_DOUBLE, node->tok, "d");
            if (is_const_expr(p[0]->next) && eval_const(p[0]->next).d <= 0)
                error_tok(p[1]->tok, QMSG_1106);
        }
    } else {
        Type t = nm_input(p[0], 1, 1);
        int complex = type_is_complex(t);
        if ((op == NM_RFFT && complex) || ((op == NM_IFFT || op == NM_IRFFT) && !complex) ||
            t == TY_QUAD || (type_is_integer(t) && integer_width(t) > 32))
            math_bad(node);
        if (p[1]) {
            if (p[1]->ty != TY_INT)
                math_bad(node);
            if (is_const_expr(p[1]) && eval_const(p[1]).i <= 0)
                error_tok(p[1]->tok, QMSG_1106);
        }
    }
    node->ty = array_type(freq || op == NM_IRFFT ? TY_DOUBLE : TY_C128);
}

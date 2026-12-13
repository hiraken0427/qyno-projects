/* Argument slots follow the written order; the engine receives canonical positions. */
static int math_tag(Type ty)
{
    return ty == TY_C64 ? NM_C64 : ty == TY_C128 ? NM_C128 : ty == TY_BOOL ? 1 : wide_tag(ty);
}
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
    q.op = node->numeric_operation ? node->numeric_operation : node->val - BI_MATH_SIGN;
    q.to = math_tag(node->ty);
    for (Node *p = node->lhs; p; p = p->next) {
        int j = node->numeric_slots[k++];
        Value val = eval_const(p);
        raw[j] = value_bits(val);
        if (type_is_complex(val.ty))
            memcpy(&raw[j].hi, &val.imag, 8);
        q.tag[j] = math_tag(p->ty);
        q.arg[j] = type_is_complex(p->ty) || (type_is_wide(p->ty) && p->ty != TY_HALF)
                       ? (uintptr_t)&raw[j]
                       : raw[j].lo;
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
    Value ret = bits_value(q.result, node->ty);
    if (type_is_complex(node->ty))
        memcpy(&ret.imag, &q.result.hi, 8);
    return ret;
}

static void math_bad(Node *node) { error_tok(node->tok, QMSG_1107, builtin_name((Builtin)node->val)); }

#include "math_array_type.inc"
static void check_numeric(Node *node)
{
    static const int arity[] = {
#define MATH_API(id, ns, name, n) n,
#include "math_api.def"
#undef MATH_API
    };
    int op = node->numeric_operation ? node->numeric_operation : node->val - BI_MATH_SIGN;
    if (op >= NM_PROD && op <= NM_PERCENTILE) {
        check_stats(node, op);
        return;
    }
    if (op >= NM_DIFF && op <= NM_INTERP) {
        check_calculus(node, op);
        return;
    }
    if (op >= NM_DOT && op <= NM_TRANSPOSE) {
        check_matrix(node, op);
        return;
    }
    if (op >= NM_SOLVE && op <= NM_POLYVAL) {
        check_solver(node, op);
        return;
    }
    if (op >= NM_FFT && op <= NM_RFFTFREQ) {
        check_fourier(node, op);
        return;
    }
    if (op == NM_ARANGE || op == NM_LINSPACE) {
        check_math_range(node, op);
        return;
    }
    if (op >= NM_PI && op <= NM_LN10) {
        node->ty = type_is_real(node->numeric_hint) ? node->numeric_hint : TY_DOUBLE;
        return;
    }
    if (op == NM_FINFO || op == NM_IINFO)
        math_bad(node);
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
    if (node->nargs < need || node->nargs > ((op == NM_ISCLOSE || op == NM_ALLCLOSE) ? 4 : need))
        math_bad(node);
    int rank = 0;
    Type precision = TY_HALF;
    for (Node *p = node->lhs; p; p = p->next, k++) {
        int j = k;
        if (range && k < 3)
            j = k == 1 ? 0 : (k == 0) ^ reverse ? 1 : 2;
        if (p->arg_name) {
            if ((op != NM_ISCLOSE && op != NM_ALLCLOSE) || k < 2)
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
        Type elem = array_base(p->ty);
        int dims = array_rank(p->ty);
        if (op == NM_ALLCLOSE && k < 2) {
            if (!dims || (rank && rank != dims))
                math_bad(node);
        } else if (dims && need != 1 && !(op == NM_REMAP && j == 0))
            math_bad(node);
        if (dims)
            rank = dims;
        if (type_is_complex(elem) && (op == NM_CONJ || op == NM_ARG || op == NM_EXP || op == NM_LOG ||
                                      op == NM_SIN || op == NM_COS || op == NM_TAN)) {
            precision = op == NM_ARG ? (elem == TY_C64 ? TY_FLOAT : TY_DOUBLE) : elem;
            continue;
        }
        if (op == NM_CONJ || op == NM_ARG || !is_numeric(elem))
            math_bad(node);
        if (k < need)
            precision = math_precision(precision, elem);
        if (k >= need && is_const_expr(p) && compare_values(eval_const(p), (Value){.ty = elem}, CMP_LT))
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
    case NM_ALLCLOSE:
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
        node->ty = array_base(x->ty);
        break;
    }
    if (rank) {
        if (op != NM_ALLCLOSE)
            node->ty = nm_rank_type(node->ty, rank);
        return;
    }
    if (is_const_expr(node))
        (void)eval_numeric(node);
}

static int math_type_info(Node *field)
{
    Node *call = field->lhs;
    if (call->kind == ND_CALL && !call->func && !call->var && call->lhs && call->lhs->kind == ND_VAR &&
        call->lhs->numeric_hint)
        resolve_module_name(call);
    if (call->kind != ND_BUILTIN || (call->val != BI_MATH_FINFO && call->val != BI_MATH_IINFO))
        return 0;
    if (call->nargs != 1 || call->lhs->arg_name || call->lhs->kind != ND_VAR)
        math_bad(call);
    Type ty = call->lhs->numeric_hint;
    int low = !strcmp(field->name, "min"), high = !strcmp(field->name, "max");
    __extension__ typedef unsigned __int128 Bits;
    Bits word;
    if (call->val == BI_MATH_IINFO) {
        if (!type_is_integer(ty) || (!low && !high))
            math_bad(call);
        int n = integer_width(ty);
        Bits mask = ~(Bits)0 >> (128 - n);
        word = integer_unsigned(ty) ? (low ? 0 : mask) : (low ? ~(mask >> 1) : mask >> 1);
    } else {
        if (!type_is_real(ty))
            math_bad(call);
        int size = value_bit_width(ty), f = ty == TY_HALF     ? 10
                                            : ty == TY_FLOAT  ? 23
                                            : ty == TY_DOUBLE ? 52
                                                              : 112;
        int bias = (1 << (size - f - 2)) - 1;
        if (low || high)
            word = ((Bits)2 * bias << f) + (((Bits)1 << f) - 1) + ((Bits)low << (size - 1));
        else if (!strcmp(field->name, "tiny"))
            word = (Bits)1 << f;
        else if (!strcmp(field->name, "epsilon"))
            word = (Bits)(bias - f) << f;
        else {
            math_bad(call);
            return 0;
        }
    }
    Node *result =
        value_node(bits_value((WideBits){(uint64_t)word, (uint64_t)(word >> 64)}, ty), field->tok);
    result->next = field->next;
    result->arg_name = field->arg_name;
    *field = *result;
    return 1;
}

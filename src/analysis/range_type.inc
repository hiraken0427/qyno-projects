/* Unpack only after overload resolution has selected a range parameter.
 * The middle operand is a binding, so never type-check it as a read. */
typedef struct {
    Node *start, *middle, *stop;
    int descending, start_open, stop_open;
} RangeSpec;

static RangeSpec range_spec(Node *chain)
{
    Node *a = chain->lhs, *b = a ? a->next : NULL;
    if (chain->kind != ND_CHAIN || chain->arg_name || !b || b->next ||
        a->rhs != b->lhs || a->rhs->kind != ND_VAR ||
        (a->rhs->name && strchr(a->rhs->name, '.')))
        error_tok(chain->tok, Q37("RANGE", "Use a range such as low <= _ < high", "範囲には下限 <= _ < 上限などの不等式を指定してください"));
    int down = a->val == CMP_GT || a->val == CMP_GE;
    if ((!down && a->val != CMP_LT && a->val != CMP_LE) ||
        (down ? (b->val != CMP_GT && b->val != CMP_GE) : (b->val != CMP_LT && b->val != CMP_LE)))
        error_tok(b->tok, QMSG_0724);
    check_range_binding(a->rhs->tok, a->rhs->var, a->rhs->usings);
    return (RangeSpec){a->lhs, a->rhs, b->rhs, down,
                       a->val == CMP_GT || a->val == CMP_LT,
                       b->val == CMP_GT || b->val == CMP_LT};
}

static void reject_range_update(Node *node)
{
    if (node->range_update)
        error_tok(node->range_update, Q37("RANGE-POS", "This argument does not accept a range update", "この引数に範囲の更新式は指定できません"));
}

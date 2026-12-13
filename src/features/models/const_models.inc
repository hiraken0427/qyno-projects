/* Canonical aggregate values retain nominal types and field metadata. They may
 * share immutable compiler nodes; runtime construction still allocates values. */
static int const_eval_depth;
static long long const_model_budget;
static Value eval_const_inner(Node *node);

static Value eval_const(Node *node)
{
    Value v;
    if (const_eval_depth++ == 0) const_model_budget = 1000000;
    v = eval_const_inner(node);
    if (type_is_integer(v.ty) && !type_is_wide(v.ty)) v.i = integer_normalize(v.i, v.ty);
    const_eval_depth--;
    return v;
}

static Value constant_model(Node *node)
{
    Model *m = type_model(node->ty);
    if (contains_initializer(node->ty)) const_error(node, QMSG_0232);
    ModelField *f; Node *item, **values; Node head = {0}, *tail = &head;
    Value v = {0};
    v.ty = node->ty;
    v.len = m->field_count;
    if (m->result_error) v.len = 2;  /* Tag plus the active payload. */
    else if (m->tagged_value && node->kind != ND_MODEL_NEW && !node->lhs) v.len = 0;
    if (node->constant_value) { v.items = node->lhs; return v; }
    if (node->kind == ND_MODEL_NEW) {
        Node initial = {0};
        if (m->constant_default) return eval_const(m->constant_default);
        check_model_definition(m);
        initial.kind = ND_MODEL_INIT; initial.tok = node->tok;
        check_model_init(&initial, m->ty);
        v = constant_model(&initial);
        m->constant_default = value_node(v, node->tok);
        return v;
    }
    if (m->tagged_value && !node->lhs) return v;
    if ((const_model_budget -= m->field_count) < 0)
        const_error(node, QMSG_0134);
    values = calloc((size_t)m->field_count + 1, sizeof(*values));
    if (!values) fatal(QMSG_0465);
    /* Evaluate in source order, then store the canonical fields in layout order. */
    for (item = node->lhs; item; item = item->next)
        values[item->field->index] = value_node(eval_const(item->lhs), item->tok);
    for (f = m->fields; f; f = f->next) {
        if (m->result_error && !values[f->index]) continue;
        item = calloc(1, sizeof(*item));
        if (!item) fatal(QMSG_0464);
        item->kind = ND_FIELD; item->field = f; item->name = f->name; item->tok = f->tok;
        item->lhs = values[f->index]; tail = tail->next = item;
    }
    free(values); v.items = head.next;
    return v;
}

static void constant_size(Node *where, Node *value, long long *budget)
{
    Node *item;
    if (!type_is_array(value->ty) && !type_is_model(value->ty)) return;
    *budget -= value->nargs;
    if (*budget < 0) const_error(where, QMSG_0134);
    for (item = value->lhs; item; item = item->next)
        constant_size(where, type_is_model(value->ty) ? item->lhs : item, budget);
}

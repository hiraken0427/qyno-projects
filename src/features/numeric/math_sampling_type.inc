static void check_sampling(Node *node)
{
    int normal = node->val == BI_RANDOM_NORMAL, shuffle = node->val == BI_RANDOM_SHUFFLE;
    const char *names[] = {"mean", "std", "size", "replace"};
    Node *args[4] = {0};
    int k = 0, named = 0;
    if (node->nargs > (shuffle ? 1 : 3) || (!normal && !node->nargs))
        math_bad(node);
    Node **link = &node->lhs;
    while (*link) {
        Node *p = *link;
        Token *name = p->arg_name;
        int slot = k;
        if (name) {
            named = 1;
            for (slot = 0; slot < 4; slot++)
                if (same_name(name->loc, name->len, names[slot], strlen(names[slot])))
                    break;
            if (slot == 4 || (normal ? slot == 3 : !k || slot < 2))
                math_bad(node);
        } else if (named || (normal ? k > 1 : k != 0))
            math_bad(node);
        if (args[slot])
            math_bad(node);
        node->numeric_slots[k++] = slot;
        if (shuffle) {
            if (p->kind != ND_REFARG || p->arg_view)
                math_bad(node);
            check_expr(p->lhs);
            Var param = {.ty = p->lhs->ty};
            check_ref_arg(p, &param, 1);
        } else {
            check_expr(p);
            if (slot == 2 && p->ty != TY_INT)
                math_bad(node);
            if (slot == 3 && p->ty != TY_BOOL)
                math_bad(node);
            if (normal && slot < 2) {
                if (!is_numeric(p->ty))
                    math_bad(node);
                Node *next = p->next;
                p->next = NULL;
                *link = p = coerce(p, TY_DOUBLE, node->tok, "normal");
                p->next = next;
            }
            if ((slot == 2 || (normal && slot == 1)) && is_const_expr(p) &&
                compare_values(eval_const(p), (Value){.ty = p->ty}, CMP_LT))
                error_tok(p->tok, QMSG_1106);
        }
        args[slot] = p;
        link = &p->next;
    }
    if (args[3] && !args[2])
        math_bad(node);
    Type result = TY_DOUBLE;
    if (!normal) {
        Type array = shuffle ? args[0]->lhs->ty : args[0]->ty;
        result = array_base(array);
        if (array_rank(array) != 1 ||
            (!is_number(result) && !type_is_text(result) && result != TY_BOOL && !type_is_enum(result)))
            math_bad(node);
    }
    node->ty = shuffle ? TY_VOID : args[2] ? array_type(result) : result;
}

typedef struct TransactionCall {
    const struct TransactionCall *parent;
    Function *function;
} TransactionCall;

static Var *transaction_root(Node *place)
{
    while (place && place->kind == ND_INDEX) place = place->lhs;
    return place && place->kind == ND_VAR ? place->var : NULL;
}

static int transaction_owned(Var *var)
{
    if (!var || var->is_ref || var->is_global || var->is_capture) return 0;
    Type ty = array_base(var->ty);
    return type_is_hash_collection(ty) || tagged_value_type(ty) || is_number(ty) || type_is_text(ty) || ty == TY_BOOL || ty == TY_VOID || type_is_enum(ty);
}

/* Map/Set mutations journal their backing storage, including through a ref
 * parameter. Whole-value assignments and array resizes require ownership. */
static int transaction_collection(Node *place)
{
    Var *root = transaction_root(place);
    return root && !root->is_capture && !root->is_global &&
           (!root->is_ref || (root->is_param && type_is_hash_collection(root->ty)));
}

static int transaction_builtin(Builtin b)
{
    const char *ns = builtin_namespace(b);
    int table = builtin_table_operation(b);
    return (b>=BI_NET_ENCODE&&b<=BI_NET_JSON_FORMAT) || !ns || numeric_builtin(b) || !strcmp(ns,"math") || b == BI_LIB_SIZE || b == BI_MATH_DIGITS || builtin_is_aggregate(b) ||
        table == TABLE_BUILTIN_PARSE || table == TABLE_BUILTIN_FORMAT ||
        (b >= BI_TABLE_COLUMN && b <= BI_TABLE_JOIN);
}

static Token *transaction_untracked(Node *list, const TransactionCall *calls, int *remaining)
{
    for (Node *n = list; n; n = n->next) {
        if (--*remaining < 0) return n->tok;
        switch (n->kind) {
        case ND_TRY: case ND_GUI: case ND_GROUP: case ND_AWAIT: case ND_TASK_CANCEL: case ND_GROUP_CANCEL:
        case ND_PRINT: case ND_INPUT: case ND_ADDR: case ND_ADDR_ASSIGN: case ND_REFARG:
        case ND_INVOKE: case ND_CONSTRUCT: case ND_MODEL_NEW:
            return n->tok;
        case ND_ASSIGN:
            if (!transaction_owned(n->var)) return n->tok;
            break;
        case ND_STORE:
            if (n->lhs->kind == ND_MAP_OP) {
                if (!transaction_collection(n->lhs->lhs)) return n->tok;
            } else if (!transaction_owned(transaction_root(n->lhs))) return n->tok;
            break;
        case ND_METHOD:
            if (!transaction_owned(transaction_root(n->lhs))) return n->tok;
            break;
        case ND_MAP_OP:
            if ((n->val == MAP_DELETE || n->val == MAP_APPEND) && !transaction_collection(n->lhs)) return n->tok;
            break;
        case ND_BUILTIN:
            if (!transaction_builtin((Builtin)n->val)) return n->tok;
            break;
        case ND_CALL: {
            Function *fn = n->func;
            if (!fn || fn->is_async || fn->dll) return n->tok;
            for (const TransactionCall *f = calls; f; f = f->parent)
                if (fn == f->function) return n->tok;
            TransactionCall call = {calls, fn};
            if (transaction_untracked(fn->body, &call, remaining)) return n->tok;
            break;
        }
        default: break;
        }
        Node *children[] = {n->lhs, n->rhs, n->cond, n->then, n->els,
                            n->init, n->step, n->inc, n->for_amount, n->end};
        for (size_t i = 0; i < sizeof(children) / sizeof(*children); i++) {
            Token *site = transaction_untracked(children[i], calls, remaining);
            if (site) return site;
        }
    }
    return NULL;
}

static void find_transactions(Node *list, Function *fn)
{
    for (Node *n = list; n; n = n->next) {
        if (n->kind == ND_TRY && n->cond) {
            int remaining = 65536;
            TransactionCall call = {NULL, fn};
            Token *site = transaction_untracked(n->cond, &call, &remaining);
            if (!site) site = transaction_untracked(n->then, &call, &remaining);
            if (site) error_tok(site, Q39("EFFECT","Cannot roll back this operation in a transaction","transaction で取り消せない操作です"));
        }
        find_transactions(n->then, fn);
        find_transactions(n->els, fn);
        if (n->kind == ND_TRY) find_transactions(n->rhs, fn);
    }
}

static void check_transactions(Ast *ast)
{
    for (Function *fn = ast->funcs; fn; fn = fn->next)
        if (!fn->is_template && fn->has_transaction) find_transactions(fn->body, fn);
}

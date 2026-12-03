/* Diagnose only synchronous direct recursion that blocks every ordinary exit.
 * Conditional exits are sufficient; this is not a general termination proof.
 * Loops and exception scopes are left unknown rather than guessed. */
enum { RX_NEXT=1, RX_RETURN=2, RX_RECURSE=4, RX_UNKNOWN=8 };
static int recursion_expr(Node *n, Function *fn, Token **site);
static int recursion_exprs(Node *list, Function *fn, Token **site)
{
    Node *n;
    for (n=list;n;n=n->next) if (recursion_expr(n,fn,site)) return 1;
    return 0;
}
static int recursion_constant_bool(Node *n, int *value)
{
    if (!n || n->ty!=TY_BOOL || !is_const_expr(n)) return 0;
    *value=eval_const(n).i!=0;
    return 1;
}
static int recursion_expr(Node *n, Function *fn, Token **site)
{
    int value;
    if (!n) return 0;
    switch (n->kind) {
    case ND_CALL:
        if (n->func==fn) { if (!*site) *site=n->tok; return 1; }
        return recursion_exprs(n->lhs,fn,site);
    case ND_AND: case ND_OR:
        if (recursion_expr(n->lhs,fn,site)) return 1;
        if (recursion_constant_bool(n->lhs,&value) &&
            (n->kind==ND_AND ? value : !value)) return recursion_expr(n->rhs,fn,site);
        return 0;
    case ND_CHAIN:
        /* Later comparisons can be skipped by the first comparison. */
        return n->lhs && (recursion_expr(n->lhs->lhs,fn,site) || recursion_expr(n->lhs->rhs,fn,site));
    case ND_ADD: case ND_SUB: case ND_MUL: case ND_DIV: case ND_MOD: case ND_POW:
    case ND_BIT_AND: case ND_BIT_OR: case ND_BIT_XOR: case ND_XOR:
    case ND_SHL: case ND_SHR: case ND_CMP: case ND_INDEX: case ND_FIELD:
        return recursion_expr(n->lhs,fn,site) || recursion_expr(n->rhs,fn,site);
    case ND_NOT: case ND_BIT_NOT: case ND_NEG: case ND_ABS: case ND_CAST:
    case ND_LENGTH: case ND_CREAL: case ND_CIMAG: case ND_ARRAY_COPY: case ND_MODEL_COPY:
        return recursion_expr(n->lhs,fn,site);
    case ND_REFARG:
        return recursion_expr(n->rhs,fn,site) || recursion_expr(n->lhs,fn,site);
    case ND_ARRAY_LITERAL: case ND_FORMAT:
        return recursion_exprs(n->lhs,fn,site);
    case ND_LAMBDA:
        /* Capture expressions run now; the lambda body does not. */
        return recursion_exprs(n->lhs,fn,site);
    default:
        /* In particular, sizeof-like builtins may not evaluate their argument. */
        return 0;
    }
}
static unsigned recursion_flow(Node *list, Function *fn, Token **site)
{
    Node *n;
    unsigned flow=RX_NEXT,step;
    int value;
    for (n=list;n && (flow&RX_NEXT);n=n->next) {
        switch (n->kind) {
        case ND_RETURN:
            step=recursion_expr(n->lhs,fn,site)?RX_RECURSE:RX_RETURN;
            break;
        case ND_IF:
            if (recursion_expr(n->cond,fn,site)) step=RX_RECURSE;
            else if (recursion_constant_bool(n->cond,&value))
                step=recursion_flow(value?n->then:n->els,fn,site);
            else step=recursion_flow(n->then,fn,site)|recursion_flow(n->els,fn,site);
            break;
        case ND_TRY: case ND_FOR: case ND_WHILE: case ND_GROUP:
            step=RX_NEXT|RX_UNKNOWN;
            break;
        case ND_THROW: case ND_BREAK: case ND_CONTINUE:
            step=RX_UNKNOWN;
            break;
        case ND_PRINT:
            step=recursion_exprs(n->lhs,fn,site)||recursion_exprs(n->rhs,fn,site)||
                recursion_exprs(n->cond,fn,site)||recursion_exprs(n->end,fn,site)?RX_RECURSE:RX_NEXT;
            break;
        case ND_DECL: case ND_ASSIGN: case ND_EXPR_STMT: case ND_ADDR_ASSIGN:
            step=recursion_expr(n->lhs,fn,site)?RX_RECURSE:RX_NEXT;
            break;
        case ND_STORE:
            step=recursion_expr(n->lhs,fn,site)||recursion_expr(n->rhs,fn,site)?RX_RECURSE:RX_NEXT;
            break;
        default:
            step=RX_NEXT;
            break;
        }
        flow=(flow&~RX_NEXT)|step;
    }
    return flow;
}
static void check_recursion_exits(Ast *ast)
{
    Function *fn;
    for (fn=ast->funcs;fn;fn=fn->next) {
        Token *site=NULL;
        unsigned flow;
        if (fn->is_template || fn->is_internal || fn->is_async) continue;
        flow=recursion_flow(fn->body,fn,&site);
        if (flow==RX_RECURSE && site)
            error_tok(site,QMSG_0923,fn->name_len,fn->name);
    }
}

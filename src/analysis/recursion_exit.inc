/* Diagnose only synchronous direct recursion that blocks every ordinary exit.
 * Conditional exits are sufficient; this is not a general termination proof.
 * Loops and exception scopes are left unknown rather than guessed. */
enum { RX_NEXT=1, RX_RETURN=2, RX_RECURSE=4, RX_UNKNOWN=8 };
#define RX_LOCAL_LIMIT 48
#define RX_DEPTH_LIMIT 128
#define RX_BUDGET 16384

typedef struct {
    Function *fn;
    Var *locals[RX_LOCAL_LIMIT];
    int count, budget;
    Token *site;
} RecursionCheck;

typedef struct {
    long long value[RX_LOCAL_LIMIT];
    unsigned char known[RX_LOCAL_LIMIT];
} RecursionFacts;

static int recursion_local(const RecursionCheck *check, const Var *var)
{
    for (int i = 0; i < check->count; i++) if (check->locals[i] == var) return i;
    return -1;
}

static int recursion_scalar(Type type)
{
    return type == TY_BOOL || (type_is_integer(type) && !type_is_wide(type));
}

static void recursion_forget_place(RecursionCheck *check, Node *place)
{
    Node *root = place_root(place);
    int index = root && root->kind == ND_VAR ? recursion_local(check, root->var) : -1;
    if (index >= 0) check->locals[index] = NULL;
}

/* A scalar local can be changed by another call only through an alias. Ignore
 * borrowed, addressed and input targets throughout the function. */
static void recursion_find_aliases(RecursionCheck *check, Node *n, int depth)
{
    for (; n && check->budget > 0; n = n->next) {
        if (depth > RX_DEPTH_LIMIT) { check->budget = 0; return; }
        check->budget--;
        if (n->kind == ND_ADDR || n->kind == ND_REFARG) recursion_forget_place(check, n->lhs);
        for (InputField *field = n->fields; field; field = field->next) {
            recursion_forget_place(check, field->var);
            recursion_find_aliases(check, field->var, depth + 1);
        }
        recursion_find_aliases(check, n->lhs, depth + 1);
        recursion_find_aliases(check, n->rhs, depth + 1);
        recursion_find_aliases(check, n->cond, depth + 1);
        recursion_find_aliases(check, n->then, depth + 1);
        recursion_find_aliases(check, n->els, depth + 1);
        recursion_find_aliases(check, n->init, depth + 1);
        recursion_find_aliases(check, n->step, depth + 1);
        recursion_find_aliases(check, n->end, depth + 1);
    }
}

static int recursion_value(Node *n, RecursionCheck *check, const RecursionFacts *facts, long long *value, int depth)
{
    long long a = 0, b = 0, result = 0;
    int i;
    if (!n || depth > RX_DEPTH_LIMIT || check->budget <= 0) return 0;
    check->budget--;
    if (n->kind != ND_CMP && !recursion_scalar(n->ty)) return 0;
    switch (n->kind) {
    case ND_BOOL: case ND_NUM:
        if (type_is_integer(n->ty) && integer_unsigned(n->ty) && n->val < 0) return 0;
        *value = n->val;
        return 1;
    case ND_VAR:
        if (n->var->is_const) return recursion_value(n->var->const_val, check, facts, value, depth + 1);
        i = recursion_local(check, n->var);
        if (i < 0 || !facts->known[i]) return 0;
        *value = facts->value[i];
        return 1;
    case ND_CHAIN:
        for (Node *cmp = n->lhs; cmp; cmp = cmp->next) {
            if (!recursion_value(cmp, check, facts, &a, depth + 1)) return 0;
            if (!a) break;
        }
        *value = a;
        return 1;
    case ND_AND: case ND_OR:
        if (!recursion_value(n->lhs, check, facts, &a, depth + 1)) return 0;
        if (n->kind == ND_AND ? a : !a)
            return recursion_value(n->rhs, check, facts, value, depth + 1);
        *value = a;
        return 1;
    case ND_NOT:
        if (!recursion_value(n->lhs, check, facts, &a, depth + 1)) return 0;
        *value = !a;
        return 1;
    case ND_CMP:
        if (!recursion_scalar(n->cmp_ty) ||
            !recursion_value(n->lhs, check, facts, &a, depth + 1) ||
            !recursion_value(n->rhs, check, facts, &b, depth + 1)) return 0;
        if (type_is_integer(n->cmp_ty) &&
            (!integer_fits(a, TY_I64, n->cmp_ty) || !integer_fits(b, TY_I64, n->cmp_ty))) return 0;
        *value = compare_values((Value){.ty = n->cmp_ty, .i = a},
                                (Value){.ty = n->cmp_ty, .i = b}, (CmpKind)n->val);
        return 1;
    case ND_CAST: case ND_NEG: case ND_ADD: case ND_SUB:
        if (!type_is_integer(n->ty) || !type_is_integer(n->lhs->ty) ||
            !recursion_value(n->lhs, check, facts, &a, depth + 1)) return 0;
        if (n->rhs && !recursion_value(n->rhs, check, facts, &b, depth + 1)) return 0;
        if (n->kind == ND_CAST) result = a;
        else if (n->kind == ND_NEG) { if (__builtin_sub_overflow(0LL, a, &result)) return 0; }
        else if (n->kind == ND_ADD) { if (__builtin_add_overflow(a, b, &result)) return 0; }
        else if (__builtin_sub_overflow(a, b, &result)) return 0;
        if (!integer_fits(result, TY_I64, n->ty)) return 0;
        *value = result;
        return 1;
    default:
        return 0;
    }
}

static int recursion_constant_bool(Node *n, RecursionCheck *check, const RecursionFacts *facts, int *value)
{
    long long result;
    if (!n || n->ty != TY_BOOL) return 0;
    if (is_const_expr(n)) result = eval_const(n).i;
    else if (!recursion_value(n, check, facts, &result, 0)) return 0;
    *value = result != 0;
    return 1;
}

static int recursion_expr(Node *n, RecursionCheck *check, const RecursionFacts *facts, int depth);
static int recursion_exprs(Node *list, RecursionCheck *check, const RecursionFacts *facts, int depth)
{
    for (Node *n = list; n && check->budget > 0; n = n->next)
        if (recursion_expr(n,check,facts,depth)) return 1;
    return 0;
}
static int recursion_expr(Node *n, RecursionCheck *check, const RecursionFacts *facts, int depth)
{
    int value;
    if (!n || depth > RX_DEPTH_LIMIT || check->budget <= 0) return 0;
    check->budget--;
    switch (n->kind) {
    case ND_CALL:
        if (n->func==check->fn) { if (!check->site) check->site=n->tok; return 1; }
        return recursion_exprs(n->lhs,check,facts,depth + 1);
    case ND_AND: case ND_OR:
        if (recursion_expr(n->lhs,check,facts,depth + 1)) return 1;
        if (recursion_constant_bool(n->lhs,check,facts,&value) &&
            (n->kind==ND_AND ? value : !value)) return recursion_expr(n->rhs,check,facts,depth + 1);
        return 0;
    case ND_CHAIN:
        /* Later comparisons can be skipped by the first comparison. */
        return n->lhs && (recursion_expr(n->lhs->lhs,check,facts,depth + 1) || recursion_expr(n->lhs->rhs,check,facts,depth + 1));
    case ND_MAP_OP: case ND_SLICE:
        return recursion_expr(n->lhs,check,facts,depth + 1) ||
               recursion_expr(n->rhs,check,facts,depth + 1) ||
               recursion_expr(n->cond,check,facts,depth + 1);
    case ND_ADD: case ND_SUB: case ND_MUL: case ND_DIV: case ND_MOD: case ND_POW:
    case ND_BIT_AND: case ND_BIT_OR: case ND_BIT_XOR: case ND_XOR:
    case ND_SHL: case ND_SHR: case ND_CMP: case ND_INDEX: case ND_FIELD: case ND_SET_OP: case ND_OPTION_ACCESS:
        return recursion_expr(n->lhs,check,facts,depth + 1) || recursion_expr(n->rhs,check,facts,depth + 1);
    case ND_NOT: case ND_BIT_NOT: case ND_NEG: case ND_ABS: case ND_CAST:
    case ND_LENGTH: case ND_CREAL: case ND_CIMAG: case ND_ARRAY_COPY: case ND_MODEL_COPY:
        return recursion_expr(n->lhs,check,facts,depth + 1);
    case ND_REFARG:
        return recursion_expr(n->rhs,check,facts,depth + 1) || recursion_expr(n->lhs,check,facts,depth + 1);
    case ND_ARRAY_LITERAL: case ND_FORMAT:
        return recursion_exprs(n->lhs,check,facts,depth + 1);
    case ND_LAMBDA:
        /* Capture expressions run now; the lambda body does not. */
        return recursion_exprs(n->lhs,check,facts,depth + 1);
    default:
        /* In particular, sizeof-like builtins may not evaluate their argument. */
        return 0;
    }
}
static void recursion_assign(Node *n, RecursionCheck *check, RecursionFacts *facts)
{
    int i = recursion_local(check, n->var);
    if (i < 0) return;
    if (!n->lhs) facts->value[i] = 0;
    facts->known[i] = !n->lhs || recursion_value(n->lhs, check, facts, &facts->value[i], 0);
}

static unsigned recursion_flow(Node *list, RecursionCheck *check, RecursionFacts *facts, int depth)
{
    unsigned flow = RX_NEXT, step;
    int value;
    if (depth > RX_DEPTH_LIMIT) { check->budget = 0; return RX_UNKNOWN; }
    for (Node *n = list; n && (flow & RX_NEXT); n = n->next) {
        if (check->budget <= 0) return RX_UNKNOWN;
        check->budget--;
        switch (n->kind) {
        case ND_RETURN:
            step = recursion_expr(n->lhs,check,facts,0) ? RX_RECURSE : RX_RETURN;
            break;
        case ND_IF:
            if (recursion_expr(n->cond,check,facts,0)) step = RX_RECURSE;
            else if (recursion_constant_bool(n->cond,check,facts,&value))
                step = recursion_flow(value ? n->then : n->els,check,facts,depth + 1);
            else {
                RecursionFacts other = *facts;
                unsigned yes = recursion_flow(n->then,check,facts,depth + 1);
                unsigned no = recursion_flow(n->els,check,&other,depth + 1);
                if (!(yes & RX_NEXT) && (no & RX_NEXT)) *facts = other;
                else if ((yes & RX_NEXT) && (no & RX_NEXT)) {
                    for (int i = 0; i < check->count; i++)
                        if (!other.known[i] || facts->value[i] != other.value[i]) facts->known[i] = 0;
                }
                step = yes | no;
            }
            break;
        case ND_TRY: case ND_FOR: case ND_FOREACH: case ND_WHILE: case ND_GROUP:
            memset(facts, 0, sizeof(*facts));
            step = RX_NEXT | RX_UNKNOWN;
            break;
        case ND_THROW: case ND_BREAK: case ND_CONTINUE:
            step = RX_UNKNOWN;
            break;
        case ND_PRINT:
            step = recursion_exprs(n->lhs,check,facts,0) || recursion_exprs(n->rhs,check,facts,0) ||
                   recursion_exprs(n->cond,check,facts,0) || recursion_exprs(n->end,check,facts,0) ? RX_RECURSE : RX_NEXT;
            break;
        case ND_DECL: case ND_ASSIGN:
            step = recursion_expr(n->lhs,check,facts,0) ? RX_RECURSE : RX_NEXT;
            if (step == RX_NEXT) recursion_assign(n, check, facts);
            break;
        case ND_EXPR_STMT: case ND_ADDR_ASSIGN:
            step = recursion_expr(n->lhs,check,facts,0) ? RX_RECURSE : RX_NEXT;
            break;
        case ND_STORE:
            step = recursion_expr(n->lhs,check,facts,0) || recursion_expr(n->rhs,check,facts,0) ? RX_RECURSE : RX_NEXT;
            break;
        default:
            step = RX_NEXT;
            break;
        }
        flow = (flow & ~RX_NEXT) | step;
    }
    return flow;
}

static void check_recursion_exits(Ast *ast)
{
    for (Function *fn = ast->funcs; fn; fn = fn->next) {
        RecursionCheck check = {.fn = fn, .budget = RX_BUDGET};
        RecursionFacts facts = {0};
        unsigned flow;
        if (fn->is_template || fn->is_internal || fn->is_async) continue;
        for (Var *v = fn->locals; v && check.count < RX_LOCAL_LIMIT; v = v->next)
            if (v->name_len && !v->is_const && !v->is_ref && recursion_scalar(v->ty)) check.locals[check.count++] = v;
        recursion_find_aliases(&check, fn->body, 0);
        flow = recursion_flow(fn->body, &check, &facts, 0);
        if (check.budget > 0 && flow == RX_RECURSE && check.site)
            error_tok(check.site,QMSG_0923,fn->name_len,fn->name);
    }
}

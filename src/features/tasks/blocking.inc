/* Only resolved operations can block. An arbitrary function value is opaque. */
typedef struct WaitSite WaitSite;
struct WaitSite {
    Function *owner;
    Node *call;
    WaitSite *next;
};

static int blocking_operation(Node *n, char *name, size_t size)
{
    if (n->kind == ND_INPUT) {
        snprintf(name, size, "io.input");
        return 1;
    }
    if (n->kind != ND_BUILTIN || n->net_async || type_is_task(n->ty)) return 0;
    if (n->net_method) {
        switch (n->net_method) {
        case SO_CONNECT: case SO_WS: break;
        case SO_READ: case SO_EXACT: case SO_LINE: case SO_WRITE: case SO_WRITE_LINE:
        case SO_ACCEPT: case SO_SEND: case SO_RECEIVE: case SO_EXCHANGE: case SO_RESPOND:
        case SO_WS_SEND: case SO_WS_RECV:
            snprintf(name, size, "%s", n->name);
            return 2;
        default: return 0;
        }
    }
    Builtin b = n->val;
    int async = b == BI_TIME_SLEEP || b == BI_NET_RESOLVE ||
        (b >= BI_NET_GET && b <= BI_NET_TCP_CONNECT) || b == BI_NET_WS_CONNECT ||
        (b >= BI_FILE_READ_TEXT && b <= BI_FILE_WRITE_LINES) ||
        b == BI_FILE_READ_BYTES || b == BI_FILE_WRITE_BYTES;
    if (!async) switch (b) {
    case BI_FILE_OPEN: case BI_FILE_TRY_OPEN: case BI_FILE_READ: case BI_FILE_READ_LINE:
    case BI_FILE_WRITE: case BI_FILE_COPY: case BI_FILE_MOVE: case BI_NET_JSON_READ:
    case BI_NET_JSON_WRITE: case BI_CSV_READ: case BI_CSV_WRITE: case BI_TSV_READ:
    case BI_TSV_WRITE: case BI_DSV_READ: case BI_DSV_WRITE: break;
    default: return 0;
    }
    snprintf(name, size, "%s.%s", builtin_namespace(b), builtin_name(b));
    return async ? 2 : 1;
}

static void collect_waits(Function *fn, Node *n, WaitSite **list)
{
    char name[128];
    for (; n; n = n->next) {
        int direct = blocking_operation(n, name, sizeof(name));
        if (direct || (n->kind == ND_CALL && n->func && !n->func->is_async)) {
            WaitSite *s = malloc(sizeof(*s));
            if (!s) fatal(QMSG_0334);
            *s = (WaitSite){fn, n, *list};
            *list = s;
            if (direct && !fn->blocking_source) {
                fn->blocking_source = n;
                fn->blocking_distance = 1;
            }
        }
        collect_waits(fn, n->lhs, list);
        collect_waits(fn, n->rhs, list);
        collect_waits(fn, n->cond, list);
        collect_waits(fn, n->init, list);
        collect_waits(fn, n->then, list);
        collect_waits(fn, n->els, list);
        collect_waits(fn, n->step, list);
        collect_waits(fn, n->end, list);
        for (InputField *i = n->fields; i; i = i->next) collect_waits(fn, i->var, list);
    }
}

static void warn_blocking_calls(Ast *ast)
{
    WaitSite *list = NULL;
    for (Function *fn = ast->funcs; fn; fn = fn->next)
        if (!fn->is_template && !fn->is_generic && !fn->is_internal)
            collect_waits(fn, fn->body, &list);

    /* Distances strictly decrease, including in recursive components. */
    int changed;
    do {
        changed = 0;
        for (WaitSite *s = list; s; s = s->next) {
            Function *fn = s->owner;
            if (fn->is_async || s->call->kind != ND_CALL) continue;
            Function *via = s->call->func;
            if (via->blocking_source && (!fn->blocking_source ||
                via->blocking_distance + 1 < fn->blocking_distance)) {
                fn->blocking_distance = via->blocking_distance + 1;
                fn->blocking_source = via->blocking_source;
                changed = 1;
            }
        }
    } while (changed);
    while (list) {
        WaitSite *s = list;
        Node *n = s->call;
        Node *source = n->kind == ND_CALL ? n->func->blocking_source : n;
        list = s->next;
        int report = source && s->owner->is_async;
        free(s);
        if (!report) continue;
        char name[128];
        int alt = blocking_operation(source, name, sizeof(name)) == 2;
        const char *fmt = diagnostic_japanese ?
            (alt ? "[W37-BLOCKING] %s の待機中は他のタスクも停止します。await %s_async(...) を使用してください" :
                   "[W37-BLOCKING] %s の待機中は他のタスクも停止します") :
            (alt ? "[W37-BLOCKING] %s blocks the event loop. Use await %s_async(...)" :
                   "[W37-BLOCKING] %s blocks the event loop");
        warning_with_note(n->tok, source == n ? NULL : source->tok,
            diagnostic_japanese ? "ここで待機します" : "Blocking operation here", fmt, name, name);
    }
}

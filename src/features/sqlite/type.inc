#include "ops.h"
static void db_invalid(Node *n) {
    error_tok(n->tok, "%s",
              diagnostic_japanese ? "SQLite の引数または型が正しくありません"
                                  : "Invalid SQLite argument or type");
}
static int db_tag(Node *n, Type t) {
    int optional = 0;
    if (type_is_model(t) && type_model(t)->tagged_value && !type_model(t)->result_error) {
        optional = DB_OPTION;
        t = type_model(t)->tagged_value;
    }
    if (t == TY_BOOL)
        return optional + DB_BOOL;
    if (t == TY_STR)
        return optional + DB_STRING;
    if (t == TY_CHAR)
        return optional + DB_CHAR;
    if (t == array_type(TY_U8))
        return optional + DB_BINARY;
    if (type_is_integer(t) || (type_is_real(t) && t != TY_QUAD))
        return optional + wide_tag(t);
    db_invalid(n);
    return 0;
}
static int db_key(Node *p, const char *name) {
    Token *t = p->arg_name;
    return t && same_name(t->loc, t->len, name, strlen(name));
}
static void db_arg(Node *n, Node **link, int slot, Type t) {
    Node *p = *link, *next = p->next;
    if (n->net_mask & (1u << slot))
        db_invalid(p);
    if ((n->net_method == DB_QUERY || n->net_method == DB_EXEC) && slot)
        n->net_slots[n->nargs - n->schema_size / 4] = slot;
    else
        n->net_slots[n->nargs] = slot;

    n->nargs++;
    n->net_mask |= 1u << slot;
    p->next = NULL;
    if (t != TY_NONE) {
        check_expected(p, t);
        *link = coerce(p, t, p->tok, "SQLite");
    } else
        check_expr(p);
    (*link)->next = next;
}
static void db_call(Node *n, int op, Type t) {
    n->net_method = op;
    n->ty = t;
    n->kind = ND_BUILTIN;
    n->val = BI_NET_DB_OPEN;
}
static void db_factory(Node *n) {
    int memory = n->val == BI_NET_DB_MEMORY;
    if (!n->net_bind)
        db_invalid(n);
    n->nargs = 0;
    for (Node **it = &n->lhs; *it; it = &(*it)->next) {
        Node *p = *it;
        if (memory)
            db_invalid(p);
        if (!n->nargs && !p->arg_name)
            db_arg(n, it, 0, TY_STR);
        else if (db_key(p, "read_only"))
            db_arg(n, it, 1, TY_BOOL);
        else if (db_key(p, "create"))
            db_arg(n, it, 2, TY_BOOL);
        else if (db_key(p, "timeout"))
            db_arg(n, it, 3, TY_DOUBLE);
        else
            db_invalid(p);
    }
    if (!memory && !(n->net_mask & 1))
        db_invalid(n);
    db_call(n, memory ? DB_MEMORY : DB_OPEN, TY_DB);
}
static int db_row(Node *n) {
    if (standard_type_named(n->lhs->ty, "io.sqlite", "Rows") && !strcmp(n->name, "to_table")) {
        n->lhs->next = n->rhs;
        n->rhs = NULL;
        n->nargs = 1;
        n->net_slots[0] = 15;
        for (Node **it = &n->lhs->next; *it; it = &(*it)->next) {
            if (db_key(*it, "null_text"))
                db_arg(n, it, 0, TY_STR);
            else if (db_key(*it, "blob"))
                db_arg(n, it, 1, TY_STR);
            else
                db_invalid(*it);
        }
        db_call(n, DB_TABLE, standard_type(cur_ast, "io", "Table"));
        return 1;
    }
    if (!standard_type_named(n->lhs->ty, "io.sqlite", "Row"))
        return 0;
    int get = !strcmp(n->name, "get");
    if (!get && strcmp(n->name, "kind"))
        return 0;
    Node *p = n->rhs;
    if (!p || p->arg_name)
        db_invalid(n);
    Node *type = p->next;
    p->next = NULL;
    check_expr(p);
    int text = type_is_text(p->ty);
    n->rhs = coerce(p, text ? TY_STR : TY_I64, p->tok, "column");
    Type t = standard_type(cur_ast, "io.sqlite", "Kind");
    if (get) {
        if (!type || !db_key(type, "type") || type->next)
            db_invalid(n);
        t = json_target(type);
        n->numeric_hint = db_tag(type, t);
    } else if (type)
        db_invalid(n);
    if (text)
        n->net_mask |= 256;
    n->lhs->next = n->rhs;
    n->rhs = NULL;
    n->nargs = 2;
    n->net_slots[1] = 1;
    db_call(n, get ? DB_GET : DB_KIND, t);
    return 1;
}
static int db_member(Node *n) {
    Node *self = n->lhs;
    if (n->kind != ND_MODEL_METHOD)
        return 0;
    int tx = self->var->ty == TY_DB_TX;
    int op = !strcmp(n->name, "query")                                    ? DB_QUERY
             : !strcmp(n->name, "execute")                                ? DB_EXEC
             : tx && n->net_cleanup                                       ? DB_CLEANUP
             : tx && !strcmp(n->name, "commit")                           ? DB_COMMIT
             : tx && !strcmp(n->name, "rollback")                         ? DB_ROLLBACK
             : !tx && !strcmp(n->name, "transaction") && n->net_bind == 2 ? DB_BEGIN
             : !tx && !strcmp(n->name, "close")                           ? DB_CLOSE
                                                                          : 0;
    if (!strcmp(n->name, "insert_table")) {
        self->ty = self->var->ty;
        self->next = n->rhs;
        n->rhs = NULL;
        n->nargs = 1;
        n->net_slots[0] = 15;
        if (!self->next || !self->next->next || self->next->next->next || self->next->arg_name ||
            self->next->next->arg_name)
            db_invalid(n);
        db_arg(n, &self->next, 0, TY_STR);
        db_arg(n, &self->next->next, 1, standard_type(cur_ast, "io", "Table"));
        if (tx)
            n->net_mask |= 512;
        db_call(n, DB_INSERT, TY_I64);
        return 1;
    }
    if (!op)
        db_invalid(n);
    self->ty = self->var->ty;
    self->next = n->rhs;
    n->rhs = NULL;
    n->nargs = 1;
    n->net_slots[0] = 15;
    n->net_method = op;
    for (Node **it = &self->next; *it; it = &(*it)->next) {
        Node *p = *it;
        if (op == DB_BEGIN && db_key(p, "mode")) {
            db_arg(n, it, 0, standard_type(cur_ast, "io.sqlite", "Mode"));
            continue;
        }
        if (op != DB_EXEC && op != DB_QUERY)
            db_invalid(p);
        if (n->nargs == 1 && !p->arg_name) {
            db_arg(n, it, 0, TY_STR);
            if (p->kind != ND_STRLIT && p->kind != ND_STR && !(p->kind == ND_VAR && p->var && p->var->is_const))
                error_tok(p->tok, "%s",
                          diagnostic_japanese ? "SQL は定数文字列にしてください" : "Use a constant SQL string");
        } else if (!p->arg_name && !(n->net_mask & 6)) {
            if (n->schema_size >= 256 * sizeof(int))
                db_invalid(p);
            if (!n->json_schema)
                n->json_schema = calloc(256, sizeof(int));
            Node *next = p->next;
            p->next = NULL;
            check_expr(p);
            p->next = next;
            ((int *)n->json_schema)[n->schema_size / sizeof(int)] = db_tag(p, p->ty);
            n->schema_size += sizeof(int);
            n->nargs++;
        } else if (op == DB_QUERY && db_key(p, "max_rows"))
            db_arg(n, it, 1, TY_I64);
        else if (op == DB_QUERY && db_key(p, "max_bytes"))
            db_arg(n, it, 2, TY_I64);
        else
            db_invalid(p);
    }
    if ((op == DB_EXEC || op == DB_QUERY) && !(n->net_mask & 1))
        db_invalid(n);
    if (op == DB_QUERY)
        n->numeric_hint = standard_type(cur_ast, "io.sqlite", "Row");
    if (tx)
        n->net_mask |= 512;
    db_call(n, op,
            op == DB_BEGIN                      ? TY_DB_TX
            : op >= DB_COMMIT || op == DB_CLOSE ? TY_VOID
            : op == DB_EXEC                     ? TY_I64
                                                : standard_type(cur_ast, "io.sqlite", "Rows"));
    return 1;
}
/* Track the possible states of an explicit handle before lowering the
 * lexical guard. Branches with no fallthrough do not contribute a state. */
static int db_flow(Node *list, Var *v, int state, int scoped, int loop) {
    for (Node *p = list; p && state; p = p->next) {
        if (p->kind == ND_DECL && p->net_bind == 2 && p->lhs && p->lhs->kind == ND_MODEL_METHOD &&
            p->lhs->lhs && p->lhs->lhs->var == v && !strcmp(p->lhs->name, "transaction")) {
            db_flow(p->next, v, 4, scoped, loop);
            return state;
        }
        if ((p->kind == ND_AWAIT || p->kind == ND_GROUP ||
             ((p->kind == ND_CALL || p->kind == ND_INVOKE || p->kind == ND_BUILTIN) &&
              type_is_task(p->ty))) && (state & 1))
            error_tok(p->tok, "%s",
                      diagnostic_japanese ? "SQLite の接続中はタスクの開始や await はできません"
                                          : "Close SQLite resources before starting or awaiting a task");
        if (p->kind == ND_VAR && p->var == v && (state & 4))
            error_tok(p->tok, "%s",
                      diagnostic_japanese ? "トランザクション内では tx を使用してください"
                                          : "Use the transaction while it borrows the connection");
        if (p->kind == ND_VAR && p->var == v && (state & 2))
            error_tok(p->tok, "%s",
                      diagnostic_japanese ? "閉じた接続は使えません" : "Connection already closed");
        db_flow(p->lhs, v, state, scoped, loop);
        db_flow(p->rhs, v, state, scoped, loop);
        db_flow(p->cond, v, state, scoped, loop);
        db_flow(p->init, v, state, scoped, loop);
        db_flow(p->step, v, state, scoped, loop);
        if (p->kind == ND_MODEL_METHOD && p->lhs && p->lhs->var == v && !strcmp(p->name, "close")) {
            if (loop)
                db_invalid(p);
            state = 2;
        }
        if (p->kind == ND_EXPR_STMT && p->lhs && p->lhs->kind == ND_MODEL_METHOD && p->lhs->lhs &&
            p->lhs->lhs->var == v &&
            (!strcmp(p->lhs->name, "close") ||
             (v->ty == TY_DB_TX && (!strcmp(p->lhs->name, "commit") || !strcmp(p->lhs->name, "rollback")))))
            state = 2;
        if (p->kind == ND_IF) {
            state = db_flow(p->then, v, state, scoped, loop) | db_flow(p->els, v, state, scoped, loop);
        } else if (p->then) {
            int nested = loop || p->kind == ND_WHILE || p->kind == ND_FOR || p->kind == ND_FOREACH;
            state |= db_flow(p->then, v, state, scoped, nested);
            db_flow(p->els, v, state, scoped, nested);
        }
        if (p->kind == ND_RETURN || (!loop && (p->kind == ND_BREAK || p->kind == ND_CONTINUE))) {
            if (!scoped && (state & 1))
                error_tok(p->tok, "%s",
                          diagnostic_japanese ? "SQLite の接続を閉じてください"
                                              : "Close the SQLite connection before leaving the scope");
            return 0;
        }
        if (p->kind == ND_THROW)
            return 0;
    }
    return state;
}

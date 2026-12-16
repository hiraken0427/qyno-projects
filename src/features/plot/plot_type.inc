static void plot_bad(Node *n) {
    error_tok(n->tok, "%s",
              diagnostic_japanese ? "plot の引数、型または利用場所が正しくありません"
                                  : "Invalid plot argument, type or context");
}
static int plot_allowed(const char *opts, const char *key) {
    size_t len = strlen(key);
    for (const char *p = opts; *p;) {
        if (!strncmp(p, key, len) && (!p[len] || p[len] == ' '))
            return 1;
        p = strchr(p, ' ');
        if (!p)
            break;
        p++;
    }
    return 0;
}
static void check_plot(Node *n) {
    static const struct {
        int min, max;
        const char *opts;
    } specs[] = {
#define PLOT_API(id, name, lo, hi, opt) {lo, hi, opt},
#include "plot_api.def"
#undef PLOT_API
    };
    static const struct {
        const char *name;
        char kind;
    } keys[] = {
#define PLOT_OPT(id, name, kind) {name, #kind[0]},
#include "plot_options.def"
#undef PLOT_OPT
    };
    int b = n->val;
    int pos = 0, named = 0;
    int lo = specs[b - BI_PLOT_LINE].min, hi = specs[b - BI_PLOT_LINE].max;
    const char *opts = specs[b - BI_PLOT_LINE].opts;
    if (n->inside_canvas && b != BI_PLOT_CANVAS)
        plot_bad(n);
    if (!cur_func || cur_func->is_async || n->inc)
        plot_bad(n);
    if (b == BI_PLOT_SHOW) {
        if (checking_target != TARGET_WINDOWS)
            error_tok(n->tok, "%s",
                      diagnostic_japanese ? "plot.show は Windows 専用です" : "plot.show requires Windows");
        cur_func->gui_effect = cur_ast->gui_used = 1;
    }
    cur_ast->plot_used = 1;
    int table = 0;
    int sampling = (b == BI_PLOT_LINE || b == BI_PLOT_SCATTER) && n->lhs && n->lhs->next &&
                   n->lhs->next->kind == ND_CHAIN;
    if (sampling) {
        Node *chain = n->lhs->next, *u = chain->lhs, *v = u ? u->next : NULL;
        if (!v || v->next || chain->arg_name || u->rhs->kind != ND_VAR ||
            (u->rhs->name && strchr(u->rhs->name, '.')) || (u->val != CMP_LE && u->val != CMP_GE))
            plot_bad(chain);
        int down = u->val == CMP_GE;
        if (down ? (v->val != CMP_GT && v->val != CMP_GE) : (v->val != CMP_LT && v->val != CMP_LE))
            plot_bad(chain);
        n->numeric_flags = 1 + 2 * down + 4 * (v->val == CMP_GT || v->val == CMP_LT);
        n->lhs->next = u->lhs;
        u->lhs->next = v->rhs;
        v->rhs->next = chain->next;
        lo = hi = 3;
    }
    n->ty = TY_VOID;
    n->nargs = 0;
    unsigned char used[PA_END] = {0};
    if (b == BI_PLOT_FIGURE) {
        if (!n->net_bind)
            plot_bad(n);
        n->ty = TY_FIGURE;
    }
    if (b >= BI_PLOT_REPLACE && !n->var)
        plot_bad(n);
    if (b == BI_PLOT_PICK)
        n->ty = checked_option_type(n->tok, standard_type(cur_ast, "plot", "Point"));
    if (b == BI_PLOT_UPDATE) {
        Node *w = n->lhs;
        if (!w || w->kind != ND_VAR || !w->var || w->var->ty != TY_WINDOW || w->arg_name)
            plot_bad(n);
        n->lhs = w->next;
    }
    if (b == BI_PLOT_CANVAS && (!n->name || strcmp(n->name, "plot")))
        plot_bad(n);
    if (b == BI_PLOT_SELECT && !n->var)
        plot_bad(n);
    for (Node **pp = &n->lhs; *pp; pp = &(*pp)->next) {
        Node *p = *pp, *next = p->next;
        Token *key = p->arg_name;
        char kind = 'A';
        int slot;
        if (key) {
            named = 1;
            size_t j = 0;
            for (; j < sizeof(keys) / sizeof(*keys); j++)
                if (same_name(key->loc, key->len, keys[j].name, strlen(keys[j].name)))
                    break;
            if (j == sizeof(keys) / sizeof(*keys) || !plot_allowed(opts, keys[j].name))
                plot_bad(p);
            slot = PA_WIDTH + (int)j;
            kind = keys[j].kind;
            if (b == BI_PLOT_SHOW || (b == BI_PLOT_SAVE && slot != PA_OVERWRITE))
                kind = 'I';
        } else {
            if (named || pos >= hi)
                plot_bad(p);
            slot = pos++;
            if (b == BI_PLOT_PICK || b == BI_PLOT_UPDATE || b == BI_PLOT_CANVAS ||
                ((b == BI_PLOT_REPLACE || b == BI_PLOT_APPEND) && !slot))
                kind = 'I';
            else if (b == BI_PLOT_APPEND)
                kind = 'N';
            if (b == BI_PLOT_XSCALE || b == BI_PLOT_YSCALE || b == BI_PLOT_SAVE)
                kind = 'S';
            if (b == BI_PLOT_SELECT)
                kind = 'I';
            if (sampling)
                kind = slot ? 'N' : 'F';
            if (b >= BI_PLOT_TITLE && b <= BI_PLOT_YLABEL)
                kind = 'S';
            if (b == BI_PLOT_INTERACTIVE || b == BI_PLOT_COLORBAR || b == BI_PLOT_GRID ||
                b == BI_PLOT_LEGEND) {
                kind = 'B';
                slot = PA_ENABLED;
            }
            if (b == BI_PLOT_XLIM || b == BI_PLOT_YLIM)
                kind = 'N';
        }
        if (used[slot]++ || n->nargs >= 32)
            plot_bad(p);
        n->plot_slots[n->nargs++] = slot;
        p->next = NULL;
        if (kind == 'F') {
            Var v = {.ty = TY_DOUBLE};
            Function sig = {.params = &v, .param_count = 1, .ret = TY_DOUBLE};
            Type expected = function_type(&sig);
            check_expected(p, expected);
            if (p->ty != expected)
                plot_bad(p);
        } else
            check_expr(p);
        Type t = p->ty;
        int matrix = b == BI_PLOT_HEATMAP || b == BI_PLOT_CONTOUR;
        if (matrix) {
            if (!slot) {
                if (array_rank(t) != 2 || !is_numeric(array_base(t)))
                    plot_bad(p);
                kind = 'F';
            } else if (slot == PA_X || slot == PA_Y)
                kind = 'A';
        }
        if (slot == 0 && !sampling &&
            (b == BI_PLOT_LINE || b == BI_PLOT_SCATTER || b == BI_PLOT_BAR || b == BI_PLOT_HIST) &&
            standard_type_named(t, "io", "Table")) {
            kind = 'F';
            table = 1;
            lo = hi = 1;
        }
        if (slot == 0 && (b == BI_PLOT_LINE || b == BI_PLOT_SCATTER) && array_rank(t) == 1 &&
            standard_type_named(array_base(t), "time", "DateTime")) {
            kind = 'F';
            lo = 2;
        }
        if (kind == 'K')
            kind = t == TY_STR || t == TY_CHAR ? 'S' : 'I';
        if (b == BI_PLOT_BAR && slot == 0 && array_base(t) == TY_STR && next && !next->arg_name)
            kind = 'L';
        if (kind == 'H')
            kind = array_rank(t) ? 'A' : 'I';
        if (b == BI_PLOT_ERRORBAR && slot == 2 && !array_rank(t))
            kind = 'N';
        if (kind == 'C') {
            if (array_rank(t) != 1 || array_base(t) != TY_INT)
                plot_bad(p);
        } else if (kind == 'F') {
        } else if (kind == 'A') {
            if (array_rank(t) != 1 || !is_numeric(array_base(t)))
                plot_bad(p);
        } else if (kind == 'N') {
            if (!is_numeric(t))
                plot_bad(p);
        } else if (kind == 'S') {
            if (t != TY_STR && t != TY_CHAR)
                plot_bad(p);
            *pp = coerce(p, TY_STR, p->tok, "plot");
        } else if (kind == 'L') {
            if (array_rank(t) != 1 || array_base(t) != TY_STR)
                plot_bad(p);
        } else if (kind == 'B') {
            if (t != TY_BOOL)
                plot_bad(p);
        } else if (kind == 'I') {
            if (!type_is_integer(t))
                plot_bad(p);
            *pp = coerce(p, TY_INT, p->tok, "plot");
        } else
            plot_bad(p);
        if (slot == PA_SAMPLES &&
            (!sampling || (is_const_expr(*pp) && (eval_const(*pp).i < 2 || eval_const(*pp).i > 1000000))))
            plot_bad(p);
        if (slot == PA_COLOR && is_const_expr(*pp) && (uint64_t)eval_const(*pp).i > 0xffffff)
            plot_bad(p);
        (*pp)->next = next;
    }
    if (table) {
        if (b == BI_PLOT_HIST ? !used[PA_COLUMN] : !used[PA_X] || !used[PA_Y])
            plot_bad(n);
    } else if (b != BI_PLOT_HEATMAP && b != BI_PLOT_CONTOUR)
        if (used[PA_X] || used[PA_Y] || used[PA_COLUMN] || used[PA_MISSING] || used[PA_X_TYPE])
            plot_bad(n);
    if (pos < lo)
        plot_bad(n);
    if ((b == BI_PLOT_XLIM || b == BI_PLOT_YLIM) && pos == 1)
        plot_bad(n);
    if ((b == BI_PLOT_XTICKS || b == BI_PLOT_YTICKS) && !pos && used[PA_LABELS])
        plot_bad(n);
}

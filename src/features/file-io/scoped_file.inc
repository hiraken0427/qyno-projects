/* Verify ownership after all callees have been typed. A synchronous
 * helper can borrow a handle only if its parameter passes the same check. */
static Token *file_escape(Node *list, Node *parent, Var *owner, int depth, int *budget)
{
    for (Node *n=list; n; n=n->next) {
        if (--*budget<0) return n->tok;
        if (n->kind==ND_AWAIT || n->kind==ND_GROUP) return n->tok;
        if (n->var==owner) {
            if (n->kind!=ND_VAR || !parent) return n->tok;
            if (parent->kind==ND_BUILTIN && parent->lhs==n &&
                parent->val>=BI_FILE_IS_OPEN && parent->val<=BI_FILE_MODIFIED_AT &&
                parent->val!=BI_FILE_TRY_OPEN) continue;
            if (parent->kind==ND_CALL && parent->func && !parent->func->dll &&
                !parent->func->is_async && depth<32) {
                Var *param=parent->func->params;
                for (Node *arg=parent->lhs; param && arg && arg!=n; arg=arg->next)
                    param=param->next;
                if (param && !param->is_ref && param->ty==TY_FILE &&
                    !file_escape(parent->func->body,NULL,param,depth+1,budget)) continue;
            }
            return n->tok;
        }
        Node *children[]={n->lhs,n->rhs,n->cond,n->then,n->els,n->init,n->step,n->inc,n->for_amount,n->end};
        for (size_t i=0;i<sizeof(children)/sizeof(*children);i++) {
            Token *problem=file_escape(children[i],n,owner,depth,budget);
            if (problem) return problem;
        }
    }
    return NULL;
}

static void scoped_files(Node *list)
{
    for (Node *n=list; n; n=n->next) {
        if (n->kind==ND_DECL && n->net_bind==2 && n->var->ty==TY_FILE) {
            int budget=65536;
            Token *site=file_escape(n->next->then,NULL,n->var,0,&budget);
            if (site) error_tok(site,Q39("ESCAPE",
                "File '%.*s' is managed by with. Do not close, retain or suspend with it",
                "with で管理する %.*s は手動で閉じたり、保持したまま待機したりできません"),
                n->var->name_len,n->var->name);
        }
        scoped_files(n->then);
        scoped_files(n->els);
        if (n->kind==ND_TRY) scoped_files(n->rhs);
    }
}

static void check_scoped_files(Ast *ast)
{
    for (Function *fn=ast->funcs;fn;fn=fn->next)
        if (!fn->is_template) scoped_files(fn->body);
}

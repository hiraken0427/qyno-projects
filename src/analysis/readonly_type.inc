/* Permissions belong to paths, not nominal model types. Copies of owned data
 * are independent, whereas file handles retain their shared resource identity. */
static int contains_file(Type ty)
{
    Model *m; ModelField *f;
    if (type_is_array(ty)) return contains_file(array_element(ty));
    if(error_common_model(ty))return 0;
    if (ty == TY_FILE) return 1;
    if (!type_is_model(ty)) return 0;
    m = type_model(ty);
    if (m->tagged_value) return 0;
    if (m->file_state) return m->file_state != 2;
    m->file_state = 1;
    for (f = m->fields; f; f = f->next)
        if (contains_file(f->ty)) { m->file_state = 3; return 1; }
    m->file_state = 2;
    return 0;
}

static Node *place_root(Node *n)
{
    while (n && (n->kind == ND_INDEX || n->kind == ND_FIELD)) n = n->lhs;
    return n;
}

static int standard_immutable(Type t){return error_common_model(t)||standard_type_named(t,"net.http","Request")||standard_type_named(t,"net.ws","Message")||standard_type_named(t,"net.udp","Datagram")||standard_type_named(t,"net","Endpoint")||standard_type_named(t,"net.http","Download")||standard_type_named(t,"net.http","Response")||standard_type_named(t,"net.url","Url")||standard_type_named(t,"json","Value");}
static int readonly_place(Node *n)
{
    for(Node *p=n;p&&(p->kind==ND_INDEX||p->kind==ND_FIELD);p=p->lhs)
        if(p->field&&standard_immutable(p->field->model->ty))return 1;
    n = place_root(n);
    return n && n->kind == ND_VAR && (n->var->is_const || n->var->is_readonly);
}

static void check_value_transfer(Node *n)
{
    if (contains_file(n->ty) && readonly_place(n) && place_root(n)->var->is_readonly)
        error_tok(n->tok, QMSG_0318);
}

static Var *hidden_local(Type ty, ArrayDim *dims, int readonly, Token *tok)
{
    Var *v, *other; int offset = 0;
    if (!cur_func) error_tok(tok, QMSG_0128);
    v = calloc(1, sizeof(*v));
    if (!v) fatal(QMSG_0481);
    for (other = cur_func->locals; other; other = other->next)
        if (other->offset > offset) offset = other->offset;
    v->name = ""; v->ty = ty; v->dims = dims; v->tok = tok;
    v->is_readonly = readonly; v->offset = offset + 8;
    v->next = cur_func->locals; cur_func->locals = v;
    cur_func->stack_size = (v->offset + 15) / 16 * 16;
    return v;
}

static Node *clone_ref_path(Node *n, Var *root)
{
    Node *copy = calloc(1, sizeof(*copy));
    if (!copy) fatal(QMSG_0740);
    *copy = *n;
    if (n->kind == ND_INDEX) copy->lhs = clone_ref_path(n->lhs, root);
    else copy->var = root;
    return copy;
}

static void materialize_const_ref(Node *arg, Var *root)
{
    Node *source = place_root(arg->lhs);
    Var *v = hidden_local(root->ty, root->dims, 1, arg->tok);
    arg->rhs = type_is_array(root->ty) ? copy_array(source, root->dims, 1) : source;
    arg->ref_temp = v;
    arg->lhs = clone_ref_path(arg->lhs, v);
}

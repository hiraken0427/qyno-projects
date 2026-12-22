/* Model values are nominal, copied aggregates. Field accesses lower to the
 * existing checked slot path, keeping ref borrowing and single evaluation. */
static void check_call(Node *node);
static void check_model_init(Node *node, Type expected);
static void check_model_definition(Model *m);
static void check_field_initial(ModelField *f);
static Node *copy_model(Node *source)
{
    /* A parsed table or a Set operation owns its result. */
    if (source->kind == ND_SET_OP || builtin_returns_fresh_table(source)) return source;
    Node *copy = calloc(1, sizeof(*copy));
    if (!copy) fatal(QMSG_0450);
    copy->kind = ND_MODEL_COPY; copy->lhs = source; copy->ty = source->ty; copy->tok = source->tok;
    copy->access_model = source->access_model;
    return copy;
}
static Node *model_default(Type ty, ArrayDim *dims, Token *tok)
{
    Node *n = calloc(1, sizeof(*n));
    if (!n) fatal(QMSG_0454);
    n->tok = tok; n->ty = ty;
    require_default(ty, dims, tok);
    if (type_is_model(ty)) n->kind = ND_MODEL_NEW;
    else if (type_is_array(ty)) { n->kind = ND_ARRAY_NEW; n->dims = dims; }
    else if (type_is_text(ty)) { n->kind = ND_STRLIT; n->str = ""; n->str_len = ty == TY_CHAR; }
    else if (ty == TY_FLOAT || ty == TY_DOUBLE) n->kind = ND_FNUM;
    else n->kind = ND_NUM;
    return n;
}
static ModelField *find_model_field(Model *m, const char *name)
{
    ModelField *f;
    for (f = m->fields; f; f = f->next) if (strcmp(f->name, name) == 0) return f;
    return NULL;
}
/* Use source ownership, never the currently checked function: default ASTs
 * are cached and reused at construction sites outside their declaring model. */
static void check_member_access(Node *use, Model *owner, int is_private,
                                const char *name, Token *declaration)
{
    if (is_private && use->access_model != owner)
        error_tok(use->tok, QMSG_0054,
                  owner->name, declaration->len, name, declaration->source->filename, declaration->line, declaration->col);
}
static void check_model_init(Node *node, Type expected)
{
    Node *item, **end; ModelField *f; Model *m;
    if (!type_is_model(expected)) error_tok(node->tok, QMSG_0377);
    /* Inferred arrays revisit their typed elements. Do not reinterpret the
     * omitted defaults appended below as explicit user-written field names. */
    if (node->ty != TY_NONE) {
        if (node->ty != expected) error_tok(node->tok, QMSG_0456);
        return;
    }
    if (error_common_model(expected)) error_tok(node->tok,QMSG_0130);
    m = type_model(expected);
    if (m->state == 0) check_model_definition(m);
    if (m->initializer) { check_construction(node, m); return; }
    if (m->result_error) error_tok(node->tok, QMSG_1034);
    if (m->tagged_value && !node->lhs) {
        node->ty = expected;
        return;
    }
    for (item = node->lhs; item; item = item->next) {
        Node *before;
        f = find_model_field(m, item->name);
        if (!f) error_tok(item->tok, QMSG_0445, m->name, item->name);
        for (before = node->lhs; before != item; before = before->next)
            if (before->field == f) error_tok(item->tok, QMSG_0422, f->name);
        check_member_access(item, f->model, f->is_private, f->name, f->tok);
        item->field = f;
        check_expected(item->lhs, f->ty);
        check_value_transfer(item->lhs);
        item->lhs = coerce(item->lhs, f->ty, item->tok, QMSG_0425);
        if (type_is_array(f->ty)) item->lhs = copy_array(item->lhs, f->dims, 1);
        if (type_is_model(f->ty)) item->lhs = copy_model(item->lhs);
    }
    end = &node->lhs; while (*end) end = &(*end)->next;
    for (f = m->fields; f; f = f->next) {
        for (item = node->lhs; item && item->field != f; item = item->next) { }
        if (item) continue;
        check_field_initial(f);
        item = calloc(1, sizeof(*item)); if (!item) fatal(QMSG_0426);
        item->kind = ND_FIELD; item->field = f; item->tok = f->tok; item->name = f->name;
        item->lhs = f->initial ? f->initial : model_default(f->ty, f->dims, f->tok);
        if (f->initial && type_is_model(f->ty)) item->lhs = copy_model(item->lhs);
        if (f->initial && type_is_array(f->ty)) item->lhs = copy_array(item->lhs, f->dims, 1);
        *end = item; end = &item->next;
    }
    node->ty = expected;
}
static void check_model_field(Node *node)
{
    ModelField *f; Node *index;
    check_expr(node->lhs);
    if (!type_is_model(node->lhs->ty)) error_tok(node->tok, QMSG_0025, type_name(node->lhs->ty), node->name);
    if((standard_type_named(node->lhs->ty,"net.http","Response")||standard_type_named(node->lhs->ty,"net.http","Request"))){
        if(!strcmp(node->name,"body")){json_member(node,HR_BODY,TY_STR);return;}
        if(!strcmp(node->name,"bytes")){json_member(node,HR_BYTES,array_type(TY_U8));return;}
    }
    f = find_model_field(type_model(node->lhs->ty), node->name);
    if (!f) error_tok(node->tok, QMSG_0445, type_name(node->lhs->ty), node->name);
    check_member_access(node, f->model, f->is_private, f->name, f->tok);
    index = calloc(1, sizeof(*index)); if (!index) fatal(QMSG_0434);
    index->kind = ND_NUM; index->ty = TY_INT; index->val = f->index; index->tok = node->tok;
    node->kind = ND_INDEX; node->rhs = index; node->field = f; node->ty = f->ty;
}
static void check_model_method(Node *node)
{
    Function *fn; Node *self; int allow = allow_void;
    if(node->lhs){
        ModelField *field;check_interface_receiver(node->lhs);
        if(type_is_model(node->lhs->ty)&&(field=find_model_field(type_model(node->lhs->ty),node->name))&&type_is_function(field->ty)){
            reject_named_arguments(node->rhs);
            Node *callee=calloc(1,sizeof(*callee));if(!callee)fatal(QMSG_0437);
            *callee=*node;callee->next=NULL;callee->kind=ND_FIELD;callee->rhs=NULL;callee->nargs=0;callee->ty=TY_NONE;
            node->kind=ND_INVOKE;node->lhs=node->rhs;node->rhs=callee;check_invoke(node);return;
        }
    }
    allow_void = 0; check_interface_receiver(node->lhs); allow_void = allow;
    if (type_is_hash_collection(node->lhs->ty)) { check_hash_collection_method(node); return; }
    if (tagged_value_type(node->lhs->ty)) { check_tagged_method(node); return; }
    if((standard_type_named(node->lhs->ty,"net.http","Response")||standard_type_named(node->lhs->ty,"net.http","Request"))&&node->rhs&&!node->rhs->next&&
       (!strcmp(node->name,"header")||!strcmp(node->name,"headers"))){
        int many=!strcmp(node->name,"headers");check_expr(node->rhs);
        node->rhs=coerce(node->rhs,TY_STR,node->rhs->tok,"header");
        json_member(node,many?HR_HEADERS:HR_HEADER,many?array_type(TY_STR):checked_option_type(node->tok,TY_STR));return;
    }
    if(standard_type_named(node->lhs->ty,"net.ws","Message")&&!strcmp(node->name,"text")&&!node->rhs){
        json_member(node,HR_TEXT,TY_STR);return;
    }
    if(db_row(node)||json_method(node)||check_random_method(node)||check_table_method(node))return;
    reject_named_arguments(node->rhs);
    if(type_is_array(node->lhs->ty)){
        int count=0;Node *arg;
        if(!strcmp(node->name,"add"))error_tok(node->tok,QMSG_0757);
        if(!strcmp(node->name,"append"))node->val=AM_APPEND;
        else if(!strcmp(node->name,"remove_at"))node->val=AM_REMOVE_AT;
        else if(!strcmp(node->name,"clear"))node->val=AM_CLEAR;
        else error_tok(node->tok,QMSG_0749,node->name);
        for(arg=node->rhs;arg;arg=arg->next)count++;
        node->kind=ND_METHOD;node->nargs=count;check_method(node);return;
    }
    if(check_text_method(node))return;
    if (type_is_interface(node->lhs->ty)) {
        for (fn = type_interface(node->lhs->ty)->methods; fn; fn = fn->next)
            if (same_name(fn->name, fn->name_len, node->tok->loc, node->tok->len)) break;
        if (!fn) error_tok(node->tok, QMSG_0245, type_name(node->lhs->ty), node->tok->len, node->tok->loc);
    } else {
    if (!type_is_model(node->lhs->ty)) error_tok(node->tok, QMSG_0021, type_name(node->lhs->ty));
    for (fn = cur_ast->funcs; fn; fn = fn->next)
        if (fn->model == type_model(node->lhs->ty) && same_name(fn->name, fn->name_len, node->tok->loc, node->tok->len)) break;
    if (!fn) error_tok(node->tok, QMSG_0446, type_name(node->lhs->ty), node->tok->len, node->tok->loc);
    }
    if (fn->is_initializer) error_tok(node->tok, QMSG_0230);
    check_member_access(node, fn->model, fn->is_private, fn->name, fn->tok);
    if (readonly_place(node->lhs) && !fn->is_readonly)
        error_tok(node->tok, QMSG_0122, type_name(node->lhs->ty));
    if (fn->is_async) {
        /* A value parameter takes the snapshot before evaluating explicit arguments. */
        node->lhs->next = node->rhs;
        node->kind = ND_CALL;
        node->func = fn;
        node->rhs = NULL;
        node->nargs++;
        check_call(node);
        return;
    }
    self = calloc(1, sizeof(*self)); if (!self) fatal(QMSG_0436);
    { Node *root = node->lhs;
      while (root->kind == ND_INDEX) root = root->lhs;
      if (root->kind != ND_VAR) {
          Var *v, *other; Node *temp; int offset = 0;
          if (!cur_func) error_tok(node->tok, QMSG_0479);
          v = calloc(1, sizeof(*v)); temp = calloc(1, sizeof(*temp));
          if (!v || !temp) fatal(QMSG_0480);
          for (other = cur_func->locals; other; other = other->next) if (other->offset > offset) offset = other->offset;
          v->name = ""; v->ty = node->lhs->ty; v->tok = node->tok; v->offset = offset + 8;
          v->next = cur_func->locals; cur_func->locals = v;
          cur_func->stack_size = (v->offset + 15) / 16 * 16;
          temp->kind = ND_VAR; temp->var = v; temp->tok = node->tok;
          self->rhs = node->lhs; node->lhs = temp;
      }
    }
    self->kind = ND_REFARG; self->tok = node->tok; self->lhs = node->lhs; self->next = node->rhs;
    node->kind = ND_CALL; node->func = fn; node->lhs = self; node->rhs = NULL; node->nargs++;
    check_call(node);
}
static int model_constant_default(Node *n)
{
    Node *item;
    if (n->kind == ND_MODEL_COPY || n->kind == ND_ARRAY_COPY || n->kind == ND_ENUM_CONVERT || n->kind == ND_CAST || n->kind == ND_NEG ||
        n->kind == ND_NOT || n->kind == ND_BIT_NOT || n->kind == ND_ABS || n->kind == ND_LENGTH) return model_constant_default(n->lhs);
    if (n->kind == ND_MODEL_INIT || n->kind == ND_CONSTRUCT || n->kind == ND_ARRAY_LITERAL) {
        for (item = n->lhs; item; item = item->next)
            if (!model_constant_default(n->kind != ND_ARRAY_LITERAL ? item->lhs : item)) return 0;
        return 1;
    }
    if (n->kind == ND_INT_PARSE || n->kind == ND_INT_FORMAT || (n->kind == ND_BUILTIN && n->val < BI_FILE_OPEN)) {
        for (item = n->lhs; item; item = item->next) if (!model_constant_default(item)) return 0;
        return 1;
    }
    if (n->kind == ND_CHAIN) {
        for (item = n->lhs; item; item = item->next)
            if (!model_constant_default(item->lhs) || !model_constant_default(item->rhs)) return 0;
        return 1;
    }
    if (n->kind == ND_TAGGED_ACCESS) return model_constant_default(n->lhs) && (!n->rhs || model_constant_default(n->rhs));
    if (n->kind == ND_INDEX || n->kind == ND_ADD || n->kind == ND_SUB || n->kind == ND_MUL ||
        n->kind == ND_DIV || n->kind == ND_MOD || n->kind == ND_POW || n->kind == ND_AND || n->kind == ND_OR ||
        n->kind == ND_XOR || n->kind == ND_SET_OP || n->kind == ND_BIT_AND || n->kind == ND_BIT_OR || n->kind == ND_BIT_XOR || n->kind == ND_SHL || n->kind == ND_SHR)
        return model_constant_default(n->lhs) && model_constant_default(n->rhs);
    return n->kind == ND_MODEL_NEW || n->kind == ND_ARRAY_NEW || is_const_expr(n);
}
static int model_definition_depth;
static void check_field_initial(ModelField *f)
{
    if (!f->initial || f->initial_state == 2) return;
    if (f->initial_state == 1) error_tok(f->tok, QMSG_0423, f->name);
    f->initial_state = 1;
    check_dims(f->dims);
    check_expected(f->initial, f->ty);
    f->initial = coerce(f->initial, f->ty, f->tok, QMSG_0427);
    if (!model_constant_default(f->initial)) error_tok(f->tok, QMSG_0428);
    f->initial_state = 2;
}
static void check_model_definition(Model *m)
{
    ModelField *f, *other;
    if (m->state == 2) return;
    if (m->state == 1) error_tok(m->tok, QMSG_0447, m->name);
    if (++model_definition_depth > MAX_PLACE_DEPTH) error_tok(m->tok, QMSG_0453);
    m->state = 1;
    for (f = m->fields; f; f = f->next) {
        Function *fn;
        concrete_only(f->ty, f->tok);
        for (fn = cur_ast->funcs; fn; fn = fn->next) if (fn->model == m && same_name(fn->name, fn->name_len, f->name, (int)strlen(f->name))) error_tok(f->tok, QMSG_0424, f->name);
        for (other = m->fields; other != f; other = other->next)
            if (!strcmp(other->name, f->name)) error_tok(f->tok, QMSG_0420, f->name);
        if (type_is_model(array_base(f->ty))&&!error_recursive_field(f)) check_model_definition(type_model(array_base(f->ty)));
        check_dims(f->dims);
        f->pending = !f->initial && !defaultable(f->ty, f->dims);
        if (f->pending && !m->initializer) error_tok(f->tok, QMSG_0421, f->name);
        check_field_initial(f);
    }
    m->state = 2; model_definition_depth--;
    check_initializer_defaults(m);
}

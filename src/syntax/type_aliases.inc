/* Type bindings are local to a source file. A use adds its own outer
 * dimensions without mutating the shape stored on the declaration. */
static TypeAlias *lookup_alias(Token *name)
{
    if (!name || name->kind != TK_IDENT) return NULL;
    for (TypeAlias *a=type_aliases; a; a=a->next)
        if (a->name->len==name->len && !memcmp(a->name->loc,name->loc,name->len)) return a;
    return NULL;
}

static void reject_type_collision(Token *name)
{
    reject_discard_name(name);
    TypeAlias *a=lookup_alias(name);
    if (a) error_tok(name, Q37("ALIAS","Type alias already declared on line %d","同名の型別名は %d 行目で宣言済みです"),a->name->line);
}

static int alias_declaration(Token *first)
{
    if (equal(first,"func") || equal(first,"(") || standard_type_name(first)!=TY_NONE ||
        lookup_alias(first)) return 1;
    if (first->kind!=TK_IDENT) return 0;
    Token *end=first->next;
    while (equal(end,".") && end->next->kind==TK_IDENT) end=end->next->next;
    return equal(end,"[") || equal(end,"(");
}

static TypeAlias *register_alias(Token *first)
{
    Token *as=first;
    while (as->kind!=TK_NEWLINE && as->kind!=TK_EOF && !equal(as,"as")) as=as->next;
    if (!equal(as,"as") || as->next->kind!=TK_IDENT || as->next->next->kind!=TK_NEWLINE)
        error_tok(first,Q37("ALIAS","Write using Type as Name","using 型 as 名前 と記述してください"));
    Token *name=as->next;
    reject_type_collision(name);
    if (is_keyword(name) || standard_type_name(name)!=TY_NONE)
        error_tok(name,QMSG_0932);
    for (Var *v=visible; v; v=v->vnext)
        if (v->name_len==name->len && !memcmp(v->name,name->loc,name->len))
            error_tok(name,Q37("ALIAS","Name already in use","この名前は既に使用されています"));
    TypeAlias *a=calloc(1,sizeof(*a));
    if (!a) fatal(QMSG_0437);
    a->name=name; a->start=first; a->end=as; a->scope=local_usings;
    a->next=type_aliases; type_aliases=a;
    a->all_next=ast->aliases; ast->aliases=a;
    tok=name->next->next;
    return a;
}

static TypeAlias *alias_path[32];
static int alias_depth;

static void resolve_alias(TypeAlias *a)
{
    if (a->state==2) return;
    if (a->state==1) {
        Buffer chain;
        buf_init(&chain);
        for (int i=0; i<alias_depth; i++) {
            Token *part=alias_path[i]->name;
            if (!part) continue;
            buf_add(&chain, (const unsigned char *)part->loc, (size_t)part->len);
            buf_add(&chain, (const unsigned char *)" -> ", 4);
        }
        buf_add_u8(&chain,0);
        error_tok(a->start,Q37("CYCLE","Cyclic type alias: %s%.*s","型別名が循環しています: %s%.*s"),chain.data,a->name->len,a->name->loc);
    }
    if (++parsing_signature>32) error_tok(a->start,QMSG_0905);
    Token *saved=tok;
    alias_path[alias_depth++]=a;
    a->state=1;
    tok=a->start;
    a->base=type_keyword(tok);
    if (a->base==TY_NONE) error_tok(tok,Q37("ALIAS","Expected a concrete type","具体的な型を指定してください"));
    skip_type();
    a->dims=declarator_shape(a->start);
    if (a->name) {
        if (tok!=a->end) error_tok(tok,QMSG_0593);
    } else {
        expect(")");
        a->end=tok;
    }
    alias_depth--;
    a->state=2;
    tok=saved;
    parsing_signature--;
}

static TypeAlias *type_binding(Token *name)
{
    TypeAlias *a=lookup_alias(name);
    if (equal(name,"(")) {
        for (a=type_groups; a; a=a->next)
            if (a->start==name->next) return a;
        a=calloc(1,sizeof(*a));
        if (!a) fatal(QMSG_0437);
        a->start=name->next; a->next=type_groups; type_groups=a;
    }
    if (a) resolve_alias(a);
    return a;
}

static ArrayDim *declarator_shape(Token *start)
{
    TypeAlias *a=type_binding(start);
    ArrayDim *dims=read_dimensions();
    if (a && a->dims) {
        ArrayDim **tail=&dims;
        int rank=0;
        while (*tail) { tail=&(*tail)->next; rank++; }
        for (ArrayDim *d=a->dims; d; d=d->next)
            if (++rank>MAX_ARRAY_RANK) error_tok(start,QMSG_0760,MAX_ARRAY_RANK);
        *tail=a->dims;
    }
    return dims;
}

/* A prototype keeps its lexical bindings. Each typed creation site clones it,
 * allowing lambdas inside generic functions to specialize independently. */
static int lambda_parse_depth;
static int lambda_owns(Function *fn,Var *v)
{
    Var *p;Capture *c;
    for(p=fn->params;p;p=p->next)if(p==v)return 1;
    for(p=fn->locals;p;p=p->next)if(p==v)return 1;
    for(c=fn->captures;c;c=c->next)if(c->local==v)return 1;
    return 0;
}
static Var *lambda_capture(Function *fn,Var *source)
{
    Capture *c,**tail=&fn->captures;Var *v;int index=0;
    if(!fn||!fn->is_lambda||lambda_owns(fn,source))return source;
    if (source->ty == TY_IMAGE) error_tok(source->tok, QMSG_1078);
    if (source->ty == TY_CANVAS) error_tok(source->tok, QMSG_1071);
    if (source->ty == TY_WINDOW) error_tok(source->tok, QMSG_1060);
    if(fn->lexical_parent&&fn->lexical_parent->is_lambda)source=lambda_capture(fn->lexical_parent,source);
    for(c=fn->captures;c;c=c->next,index++){
        if(c->source==source)return c->local;
        tail=&c->next;
    }
    c=calloc(1,sizeof(*c));v=calloc(1,sizeof(*v));if(!c||!v)fatal(QMSG_0437);
    v->name=source->name;v->name_len=source->name_len;v->tok=source->tok;v->ty=source->ty;
    v->is_capture=1;v->capture_index=index;v->is_readonly=1;v->opt_addressed=1;
    c->source=source;c->local=v;*tail=c;return v;
}
static Node *lambda_expr(void)
{
    Token *start=tok;Function *outer=cur_fn,*fn=calloc(1,sizeof(*fn)),**tail;
    Var *saved_visible=visible,**param_tail;Node *node,**captures;int i=0,count=0,saved_group=async_group_depth;
    char name[64];
    if(!fn)fatal(QMSG_0437);
    if(++lambda_parse_depth>32)error_tok(start,QMSG_0905);
    fn->is_lambda=1;fn->is_private=1;fn->is_template=fn->is_generic=1;fn->infer_return=1;
    fn->tok=start;fn->lexical_parent=outer;
    snprintf(name,sizeof(name),".lambda.%u",++lambda_sequence);
    fn->name=calloc(strlen(name)+1,1);if(!fn->name)fatal(QMSG_0437);
    strcpy((char *)fn->name,name);fn->name_len=(int)strlen(name);
    node=new_node(ND_LAMBDA,start);node->func=fn;
    tok=tok->next;expect("(");cur_fn=fn;async_group_depth=0;param_tail=&fn->params;
    if(equal(tok,"void")&&equal(tok->next,")"))tok=tok->next;
    while(!equal(tok,")")){
        int ref,ro,infer,omitted;Type ty;Var *v,*p;
        ArrayDim *type_dims = NULL;
        parameter_qualifiers(&ref,&ro);
        omitted = tok->kind == TK_IDENT && !is_keyword(tok) && standard_type_name(tok) == TY_NONE &&
            (equal(tok->next, ",") || equal(tok->next, ")"));
        Token *type_start=tok;
        infer=omitted||equal(tok,"auto");ty=infer?TY_NONE:type_keyword(tok);
        if(!infer&&ty==TY_NONE)error_tok(tok,QMSG_0915);
        if(!omitted)skip_type();
        if (!infer) type_dims = declarator_shape(type_start);
        if(tok->kind!=TK_IDENT||is_keyword(tok))error_tok(tok,QMSG_0629);
        for(p=fn->params;p;p=p->next)if(same_name(p,tok))error_tok(tok,QMSG_0627,tok->len,tok->loc);
        v=new_var(tok,ty);tok=tok->next;v->is_param=1;v->is_ref=ref;v->is_readonly=ro;v->is_inferred=infer;
        v->dims=dimensions(&v->ty, type_dims);*param_tail=v;param_tail=&v->next;fn->param_count++;
        v->vnext=visible;visible=v;
        if(!consume(","))break;
    }
    expect(")");if(!consume("="))error_tok(tok,QMSG_0917);
    for(Var *v=fn->params;v;v=v->next,i++)v->offset=-(24+8*(fn->param_count-1-i));
    fn->is_math_form=1;fn->body=new_node(ND_RETURN,start);fn->body->lhs=expr();
    for(Var *v=fn->locals;v;v=v->next)if(!v->is_const)count++;
    fn->stack_size=(count*8+15)/16*16;
    captures=&node->lhs;
    for(Capture *c=fn->captures;c;c=c->next){Node *value=new_node(ND_VAR,start);value->var=c->source;*captures=value;captures=&value->next;}
    cur_fn=outer;visible=saved_visible;async_group_depth=saved_group;
    tail=&lambda_functions;while(*tail)tail=&(*tail)->next;*tail=fn;
    lambda_parse_depth--;return node;
}

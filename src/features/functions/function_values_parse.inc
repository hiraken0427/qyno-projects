/* Cache token spans so nested signature lookahead stays linear. */
typedef struct FunctionTypeParse FunctionTypeParse;
struct FunctionTypeParse {FunctionTypeParse *next;Token *start,*end;Type type;};
static FunctionTypeParse *function_type_parses;
static Type parse_function_type(Token *at,Token **end)
{
    Token *saved=tok;Function f={0};Var **tail=&f.params;Type result;FunctionTypeParse *cached;
    for(cached=function_type_parses;cached;cached=cached->next)if(cached->start==at){if(end)*end=cached->end;return cached->type;}
    if(++parsing_signature>32)error_tok(at,QMSG_0905);
    tok=at->next;f.tok=at;
    f.is_async=consume("async");
    Token *result_start=tok;
    f.ret=type_keyword(tok);
    ArrayDim *return_shape;
    if(f.ret==TY_NONE)error_tok(tok,QMSG_0897);
    skip_type();
    return_shape = declarator_shape(result_start);
    expect("(");
    if(equal(tok,"void")&&equal(tok->next,")"))tok=tok->next;
    while(!equal(tok,")")){
        Var *p=calloc(1,sizeof(*p));if(!p)fatal(QMSG_0437);p->tok=tok;
        parameter_qualifiers(&p->is_ref, &p->is_readonly);
        ArrayDim *param_shape;
        Token *param_start=tok;
        p->ty=type_keyword(tok);if(p->ty==TY_NONE)error_tok(tok,QMSG_0897);skip_type();
        param_shape = declarator_shape(param_start);
        if(tok->kind==TK_IDENT&&!is_keyword(tok)){reject_discard_name(tok);p->name=tok->loc;p->name_len=tok->len;tok=tok->next;}
        p->dims=dimensions(&p->ty, param_shape);*tail=p;tail=&p->next;f.param_count++;
        if(!consume(","))break;
    }
    expect(")");f.return_dims=apply_dimensions(&f.ret, return_shape);result=function_type(&f);
    cached=calloc(1,sizeof(*cached));if(!cached)fatal(QMSG_0437);cached->start=at;cached->end=tok;cached->type=result;cached->next=function_type_parses;function_type_parses=cached;
    if(end)*end=tok;
    tok=saved;parsing_signature--;return result;
}

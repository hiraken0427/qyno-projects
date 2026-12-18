static void check_lambda(Node *node,Type expected)
{
    Function *origin=node->func,*fn,*signature=type_is_function(expected)?function_signature(expected):NULL,**tail;
    GenericCopy *map=NULL;Var *old,*v,**end,*parameter=signature?signature->params:NULL;
    Capture *capture,**capture_tail;Node *value;Type path[MAX_PLACE_DEPTH];
    if(node->ty!=TY_NONE){if(signature&&node->ty!=expected)error_tok(node->tok,QMSG_0902,type_name(expected));return;}
    if(signature&&signature->is_async)error_tok(node->tok,QMSG_0898);
    if(signature&&origin->param_count!=signature->param_count)error_tok(node->tok,QMSG_0902,type_name(expected));
    fn=generic_alloc(sizeof(*fn));*fn=*origin;fn->next=NULL;fn->is_template=fn->is_generic=0;
    fn->check_state=0;fn->value_taken=1;fn->label=fn->value_label=0;fn->captures=NULL;
    fn->params=NULL;end=&fn->params;
    for(old=origin->params;old;old=old->next){
        v=generic_alloc(sizeof(*v));*v=*old;v->next=NULL;
        if(v->is_inferred){
            if(!parameter)error_tok(node->tok,QMSG_0915);
            v->ty=parameter->ty;
        }
        generic_register(&map,old,v);*end=v;end=&v->next;if(parameter)parameter=parameter->next;
    }
    fn->locals=NULL;end=&fn->locals;
    for(old=origin->locals;old;old=old->next){v=generic_alloc(sizeof(*v));*v=*old;v->next=NULL;generic_register(&map,old,v);*end=v;end=&v->next;}
    capture_tail=&fn->captures;value=node->lhs;
    for(capture=origin->captures;capture;capture=capture->next,value=value->next){
        Capture *copy=generic_alloc(sizeof(*copy));*copy=*capture;copy->next=NULL;
        check_expr(value);
        if((value->var&&value->var->is_ref)||function_unsafe(value->ty,path,0))error_tok(value->tok,QMSG_0916);
        v=generic_alloc(sizeof(*v));*v=*capture->local;v->ty=value->ty;v->dims=expression_dims(value);
        if(value->var&&value->var->is_const){
            v->is_const=1;v->const_state=2;v->const_val=value_node(eval_const(value),value->tok);
            v->decl=generic_alloc(sizeof(Node));v->decl->kind=ND_DECL;v->decl->tok=value->tok;v->decl->var=v;v->decl->lhs=v->const_val;
        }
        generic_register(&map,capture->local,v);copy->local=v;copy->source=value->var;
        *capture_tail=copy;capture_tail=&copy->next;
    }
    for(old=origin->params;old;old=old->next){v=generic_var(map,old);v->dims=generic_dims(old->dims,&map);v->vnext=NULL;}
    for(old=origin->locals;old;old=old->next){
        v=generic_var(map,old);v->dims=generic_dims(old->dims,&map);v->decl=generic_node(old->decl,&map);v->const_val=generic_node(old->const_val,&map);v->vnext=NULL;
    }
    fn->body=generic_node(origin->body,&map);fn->return_dims=NULL;
    if(signature){fn->ret=signature->ret;fn->return_dims=signature->return_dims;fn->infer_return=0;}
    while(map){GenericCopy *next=map->next;free(map);map=next;}
    tail=&cur_ast->funcs;while(*tail)tail=&(*tail)->next;*tail=fn;node->func=fn;
    /* A contextual return type is already known. Check its body in the
     * ordinary function pass, after model definitions have completed. */
    if(!signature)ensure_function(fn,node->tok);
    check_function_shape(fn);node->ty=function_type(fn);
    if(signature&&node->ty!=expected)error_tok(node->tok,QMSG_0902,type_name(expected));
}

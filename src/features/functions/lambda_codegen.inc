/* Heap closure [tag=1<<32, static descriptor, captured slots...]. The static
 * descriptor retains its rel32 entry, avoiding heap-to-text range assumptions. */
static void gen_lambda(Node *node)
{
    Node *value;int count=0,index=0;
    if(!node->lhs){x64_lea_label(RAX,node->func->value_label);return;}
    for(value=node->lhs;value;value=value->next)count++;
    x64_mov_imm(RDI,16+8*count);x64_call(alloc_label);push();
    x64_mov_imm(RDX,INT64_C(1)<<32);x64_store(RAX,0,RDX);
    x64_lea_label(RDX,node->func->value_label);x64_store(RAX,8,RDX);
    for(index=0;index<count;index++)x64_store_imm(RAX,16+8*index,0);
    for(value=node->lhs,index=0;value;value=value->next,index++){
        gen_expr(value);
        if(type_is_model(value->ty))x64_call(type_model(value->ty)->copy_label);
        else if(type_is_array(value->ty)){
            collection_shape(value->ty,value->var->dims,RDI);
            x64_xor(RSI,RSI);x64_call(array_runtime_label(value->ty,AR_COPY));gen_copy_check(value->ty);
        }
        x64_load(RDX,RSP,0);x64_store(RDX,16+8*index,RAX);
    }
    pop(RAX);
}

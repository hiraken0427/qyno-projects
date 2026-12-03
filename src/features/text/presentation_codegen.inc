/* A capture evaluates each expression before installing the output sink, so
 * user functions' print side effects still go to their original destination. */
static void gen_capture_parts(Node *parts,int literal)
{
    Node *part;
    x64_load(RAX,R14,OUTPUT_SINK);push();
    x64_mov_imm(RDI,24);x64_call(alloc_label);push();
    for(part=parts;part;part=part->next){
        if(literal&&part->kind==ND_STR){
            x64_load(RAX,RSP,0);x64_lea_data(RSI,prog_add_data(prog,part->str,(size_t)part->str_len));
            x64_mov_imm(RDX,part->str_len);x64_call(file_append_label);
        }else{
            Node saved=*part;
            gen_expr(part);push();
            saved.kind=ND_SAVED;saved.next=NULL;saved.val=emitting_function->stack_size+depth*8;
            x64_load(R10,RSP,8);x64_store(R14,OUTPUT_SINK,R10);
            gen_print_value(&saved);
            x64_load(R10,RSP,16);x64_store(R14,OUTPUT_SINK,R10);pop(RDX);
        }
    }
    x64_load(RAX,RSP,0);x64_call(file_string_label);
    pop(RDX);pop(R10);x64_store(R14,OUTPUT_SINK,R10);
}
static void gen_presentation_value(Node *expr)
{
    Presentation *spec=expr->presentation;Type ty=expr->ty;
    int raw=!type_is_integer(ty)&&!(type_is_real(ty)&&(spec->precision>=0||spec->type=='f'||spec->type=='e'||spec->type=='E'));
    push();
    if(raw){
        Node saved=*expr;
        saved.kind=ND_SAVED;saved.next=NULL;saved.val=emitting_function->stack_size+depth*8;
        saved.presentation=NULL;saved.format_base=0;
        gen_capture_parts(&saved,0);x64_mov(RSI,RAX);
    }else x64_xor(RSI,RSI);
    pop(RAX);
    /* String storage guarantees descriptor alignment in both data passes. */
    x64_lea_data(RDI,prog_add_str(prog,(const char *)spec,sizeof(*spec)+(size_t)spec->fill_length));
    x64_add_imm(RDI,8);
    x64_mov_imm(R8,type_is_integer(ty)||type_is_real(ty)?wide_tag(ty):0);
    x64_call(presentation_label);
    {int ok=new_label("presentation.ok");x64_test(R8,R8);x64_jcc(CC_Z,ok);gen_fail(expr->format_tok,QMSG_0911,EX_SOFTWARE);x64_bind(ok);}
    x64_call(print_str_label);
}
static void presentation_invoke(void)
{
    int i;
    for(i=0;i<32;i++){x64_sub_imm(RSP,4096);x64_store_imm(RSP,0,0);}
    x64_add_imm(RSP,131072);x64_and_imm(RSP,-16);
    x64_lea(RDI,RBP,-256);x64_call(wide_engine_label);x64_lea(RSP,RBP,-512);
}
static void gen_presentation_runtime(void)
{
    int done=new_label("presentation.done"),i;
    rt_enter(presentation_label,64);
    rt_save(1,RAX);rt_save(2,RDI);rt_save(3,RSI);rt_save(4,R8);
    x64_store_imm(RBP,-40,0);
    for(i=-256;i<=-128;i+=8)x64_store_imm(RBP,i,0);
    wide_unpack(RAX,R8,-256);
    rt_load(RAX,3);x64_store(RBP,-240,RAX);
    x64_store_imm(RBP,-208,W_PRESENT);rt_load(RAX,4);x64_store(RBP,-200,RAX);
    rt_load(RAX,2);x64_store(RBP,-144,RAX);
    presentation_invoke();
    x64_load(R8,RBP,-176);x64_test(R8,R8);x64_jcc(CC_NZ,done);
    x64_load(RDI,RBP,-160);x64_add_imm(RDI,8);x64_call(alloc_label);rt_save(5,RAX);
    x64_load(RCX,RBP,-160);x64_store(RAX,0,RCX);x64_store(RBP,-168,RCX);
    x64_add_imm(RAX,8);x64_store(RBP,-136,RAX);
    presentation_invoke();
    x64_bind(done);rt_load(RAX,5);x64_load(R8,RBP,-176);rt_leave();
}
/* The multi-value path renders arguments left to right, then keyword values
 * in source order, and emits separators only between positional arguments. */
static void gen_print_multiple(Node *node)
{
    Node *arg;int values=0,keyword_count=0,sep_slot=-1,end_slot=-1,i,base;
    if(node->nargs){gen_capture_parts(node->lhs,(int)node->val);push();values++;}
    for(arg=node->rhs;arg;arg=arg->next){gen_capture_parts(arg->lhs,(int)arg->val);push();values++;}
    for(i=0;i<2;i++){
        int sep_first=!node->has_end||node->option_index;
        if((i==0)==sep_first){
            if(node->cond){gen_capture_parts(node->cond->lhs,(int)node->cond->val);push();sep_slot=values+keyword_count++;}
        }else if(node->has_end){gen_capture_parts(node->end,node->end_literal);push();end_slot=values+keyword_count++;}
    }
    base=values+keyword_count;
    for(i=0;i<values;i++){
        if(i){
            if(sep_slot>=0){x64_load(RAX,RSP,(base-1-sep_slot)*8);x64_call(print_str_label);}
            else gen_write_const(" ");
        }
        x64_load(RAX,RSP,(base-1-i)*8);x64_call(print_str_label);
    }
    if(end_slot>=0){x64_load(RAX,RSP,(base-1-end_slot)*8);x64_call(print_str_label);}
    else gen_write_data(newline_offset,1);
    if(base){x64_add_imm(RSP,base*8);depth-=base;}
}

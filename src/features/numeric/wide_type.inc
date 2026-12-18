/* All wide constants use the same bit-oriented engine as generated programs. */
static WideBits value_bits(Value v)
{
    WideBits b = {0,0};
    if (type_is_wide(v.ty)) return v.wide;
    if (type_is_integer(v.ty)) { b.lo=(uint64_t)v.i; return b; }
    if (v.ty==TY_FLOAT) { float f=(float)v.d; uint32_t n; memcpy(&n,&f,4); b.lo=n; }
    else memcpy(&b.lo,&v.d,8);
    return b;
}
static Value bits_value(WideBits b, Type ty)
{
    Value v={0};v.ty=ty;
    if(type_is_wide(ty))v.wide=b;
    else if(type_is_integer(ty)||ty==TY_BOOL)v.i=integer_bits(b.lo);
    else if(ty==TY_FLOAT){uint32_t n=(uint32_t)b.lo;float f;memcpy(&f,&n,4);v.d=f;}
    else memcpy(&v.d,&b.lo,8);
    return v;
}
static Value wide_calculate(Node *node,int op,Value a,Value b,Type ty,int aux)
{
    WideRequest r={0};r.op=op;r.ty=wide_tag(ty);r.from=wide_tag(a.ty);r.aux=aux;r.a=value_bits(a);r.b=value_bits(b);
    wide_execute(&r);
    if(r.status)const_error(node,r.status==3?QMSG_0075:r.status==4?QMSG_0745:QMSG_0648);
    return bits_value(r.out,op==W_CMP?TY_BOOL:ty);
}
static int wide_fits(Value v,Type ty)
{
    WideRequest r={0};r.op=W_CONVERT;r.ty=wide_tag(ty);r.from=wide_tag(v.ty);r.a=value_bits(v);wide_execute(&r);return !r.status;
}
static int wide_operation(NodeKind k)
{
    return k==ND_ADD?W_ADD:k==ND_SUB?W_SUB:k==ND_MUL?W_MUL:k==ND_DIV?W_DIV:k==ND_MOD?W_MOD:
           k==ND_BIT_AND?W_AND:k==ND_BIT_OR?W_OR:k==ND_BIT_XOR?W_XOR:k==ND_BIT_NOT?W_NOT:k==ND_SHL?W_SHL:W_SHR;
}
static void wide_literal_context(Node *n,Type ty)
{
    if (type_is_complex(ty)) {
        if (n->kind==ND_VAR && !n->var) { n->numeric_hint=ty; return; }
        if (n->kind==ND_COMPLEX && n->raw_numeric==1) {
            WideRequest w={.op=W_READ,.ty=component_tag(complex_tag(ty)),
                           .input=n->tok->loc+(*n->tok->loc=='i'),.length=n->tok->len-1};
            wide_execute(&w);
            if (w.status) error_tok(n->tok,QMSG_0625,type_name(ty));
            n->ty=ty;
            if (ty==TY_C256) n->pair[1]=w.out;
            else {
                w.op=W_CONVERT;w.from=w.ty;w.ty=W_DOUBLE;w.a=w.out;wide_execute(&w);
                n->pair[0].hi=w.out.lo;
            }
            return;
        }
        if (n->kind==ND_NEG||n->kind==ND_ADD||n->kind==ND_SUB||n->kind==ND_MUL||n->kind==ND_DIV||n->kind==ND_POW) {
            if (n->ty!=TY_NONE) return;
            wide_literal_context(n->lhs,ty);
            if (n->rhs && n->kind!=ND_POW) wide_literal_context(n->rhs,ty);
            return;
        }
        ty=complex_component(ty);
    }
    if (ty==TY_FLOAT && n->kind==ND_FNUM && n->raw_numeric) {
        WideRequest w={.op=W_READ,.ty=W_FLOAT,.input=n->tok->loc,.length=n->tok->len};
        wide_execute(&w);
        if(w.status)error_tok(n->tok,QMSG_0625,type_name(ty));
        n->ty=TY_FLOAT;
        n->fval=bits_value(w.out,TY_FLOAT).d;
        return;
    }
    if(type_is_real(ty) && n->kind==ND_VAR && !n->var) n->numeric_hint=ty;
    if(ty!=TY_HALF&&ty!=TY_QUAD)return;
    if((n->kind==ND_FNUM||n->kind==ND_WIDE)&&n->raw_numeric&&n->tok->kind==TK_FNUM){
        WideRequest r={0};r.op=W_READ;r.ty=wide_tag(ty);r.input=n->tok->loc;r.length=n->tok->len;wide_execute(&r);
        if(r.status)error_tok(n->tok,QMSG_0625,type_name(ty));
        n->kind=ND_WIDE;n->ty=ty;n->wide=r.out;return;
    }
    if(n->kind==ND_NEG||n->kind==ND_ADD||n->kind==ND_SUB||n->kind==ND_MUL||n->kind==ND_DIV||n->kind==ND_POW){
        /* Explicit conversions and already checked nonliteral expressions retain their type. */
        if(n->ty!=TY_NONE)return;
        wide_literal_context(n->lhs,ty);if(n->rhs&&n->kind!=ND_POW)wide_literal_context(n->rhs,ty);
    }
}
static Value wide_read_value(Node *node,Value text,Type ty,int base)
{
    WideRequest r={0};int end=text.len;
    while(end&& (text.s[end-1]==' '||text.s[end-1]=='\t'))end--;
    r.op=W_READ;r.ty=wide_tag(ty);r.input=text.s;r.length=end;r.base=base;wide_execute(&r);
    if(r.status||r.used!=end)const_error(node,QMSG_0682);
    return bits_value(r.out,ty);
}

static int wide_finite(Value v)
{
    return v.ty==TY_HALF ? (v.wide.lo&31744)!=31744 : v.ty==TY_QUAD ? (v.wide.hi&UINT64_C(0x7fff000000000000))!=UINT64_C(0x7fff000000000000) : 1;
}
static int wide_sign(Value v)
{
    WideRequest r={0};r.op=W_CMP;r.ty=wide_tag(v.ty);r.a=v.wide;r.aux=CMP_EQ;wide_execute(&r);if(r.out.lo)return 0;
    return integer_unsigned(v.ty)?1 : (v.ty==TY_HALF ? v.wide.lo>>15 : v.wide.hi>>63) ? -1 : 1;
}

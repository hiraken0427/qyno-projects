static void check_presentation(Node *part)
{
    Presentation *s=part->presentation;Type ty=part->ty;int integer=type_is_integer(ty),real=type_is_real(ty);
    Token *site=part->format_tok;
    if(!s)return;
    if((s->precision>=0&&!real)||
       (s->type&&strchr("dboxX",(int)s->type)&&!integer)||
       (s->type&&strchr("feE",(int)s->type)&&!real)||
       ((s->flags&(PF_PLUS|PF_ZERO))&&!integer&&!real)||
       ((s->flags&PF_PREFIX)&&(!integer||!s->type||!strchr("dboxX",(int)s->type)))||
       (s->precision>=0&&s->type&&strchr("dboxX",(int)s->type))||
       (!integer&&!real&&!type_is_text(ty)&&ty!=TY_BOOL&&!type_is_enum(ty)))
        error_tok(site,QMSG_0910,type_name(ty));
    if(s->width&&type_is_text(ty)&&is_const_expr(part)){
        Value v=eval_const(part);int i;
        for(i=0;i<v.len;i++)if(v.s[i]=='\n'||v.s[i]=='\r'||v.s[i]=='\t')error_tok(site,QMSG_0911);
    }
}

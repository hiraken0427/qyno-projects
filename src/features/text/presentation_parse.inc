/* The alignment marker disambiguates a fill grapheme from flags and types. */
static Presentation *parse_presentation(const char *p,const char *end,Token *site)
{
    Presentation spec={0},*result;const char *fill=" ";uint64_t off,bytes,count;
    spec.precision=-1;spec.fill_length=1;
    if(p==end)error_tok(site,QMSG_0908);
    if(!grapheme_scan((const unsigned char *)p,(uint64_t)(end-p),0,&off,&bytes,&count)&&
            bytes<(uint64_t)(end-p)&&strchr("<>^",p[bytes])){
        uint64_t i;fill=p;spec.fill_length=(int64_t)bytes;
        for(i=0;i<bytes;i++)if((unsigned char)p[i]<32||p[i]=='{'||p[i]=='}'||p[i]=='\\')error_tok(site,QMSG_0908);
        p+=bytes;spec.align=*p++;
    }else if(strchr("<>^",*p))spec.align=*p++;
    if(p<end&&*p=='+'){spec.flags|=PF_PLUS;p++;}
    if(p<end&&*p=='#'){spec.flags|=PF_PREFIX;p++;}
    if(p<end&&*p=='0'){
        if(spec.align)error_tok(site,QMSG_0908);
        spec.flags|=PF_ZERO;p++;
    }
    if(p<end&&*p>='0'&&*p<='9'){
        while(p<end&&*p>='0'&&*p<='9'){
            spec.width=spec.width*10+(*p++-'0');if(spec.width>4096)error_tok(site,QMSG_0909);
        }
        if(!spec.width)error_tok(site,QMSG_0909);
    }
    if(p<end&&*p=='.'){
        p++;spec.precision=0;
        if(p==end||*p<'0'||*p>'9')error_tok(site,QMSG_0908);
        while(p<end&&*p>='0'&&*p<='9'){
            spec.precision=spec.precision*10+(*p++-'0');if(spec.precision>128)error_tok(site,QMSG_0909);
        }
    }
    if(p<end&&strchr("dboxXfeE",*p))spec.type=*p++;
    if(p!=end||((spec.flags&PF_ZERO)&&!spec.width)||(spec.align&&!spec.width))error_tok(site,QMSG_0908);
    result=calloc(1,sizeof(spec)+(size_t)spec.fill_length);if(!result)fatal(QMSG_0450);
    *result=spec;memcpy(result+1,fill,(size_t)spec.fill_length);return result;
}

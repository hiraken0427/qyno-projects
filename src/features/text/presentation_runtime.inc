/* Exact binary-to-decimal formatting. These helpers use the numeric engine's
 * integer arithmetic; no host printf, locale, or narrowing conversion. */
#include "presentation.h"
static unsigned presentation_bit(const Big *a,int bit)
{return bit>=0&&bit/32<a->n?(a->v[bit/32]>>(bit%32))&1:0;}
static void presentation_shift_round(Big *a,int n)
{
    int i,words=n/32,rem=n%32,old=a->n,sticky=0;
    unsigned guard=presentation_bit(a,n-1),odd=presentation_bit(a,n);
    for(i=0;i<old&&i<(n-1)/32;i++)if(a->v[i])sticky=1;
    if(n>1&&(n-1)/32<old&&((n-1)%32)&&
       (a->v[(n-1)/32]&((UINT32_C(1)<<((n-1)%32))-1)))sticky=1;
    for(i=0;i<old-words;i++){
        uint64_t v=a->v[i+words];
        if(rem&&i+words+1<old)v|=(uint64_t)a->v[i+words+1]<<32;
        a->v[i]=(uint32_t)(v>>rem);
    }
    a->n=old>words?old-words:0;trim(a);
    if(guard&&(sticky||odd))add_small(a,1);
}
static unsigned presentation_div10(Big *a)
{
    uint64_t rest=0;int i;
    for(i=a->n-1;i>=0;i--){uint64_t v=(rest<<32)|a->v[i];a->v[i]=(uint32_t)(v/10);rest=v%10;}
    trim(a);return (unsigned)rest;
}
static int presentation_real(WideRequest *r,char *out,int precision,int scientific)
{
    Quad q;Big num,den,a,b,temp;U mantissa;int e,neg,pos=0,i,k=0,digits=0;char ds[5200];
    if(precision<0||precision>128)return -1;
    ds[0]='0';
    q.q=real(r->a,(int)r->ty);neg=(int)(q.u>>127);e=(int)((q.u>>112)&32767);
    mantissa=q.u&(((U)1<<112)-1);
    if(neg)out[pos++]='-';
    if(e==32767){const char *s=mantissa?"nan":"inf";for(i=0;i<3;i++)out[pos++]=s[i];out[pos]=0;return pos;}
    if(e)mantissa|=(U)1<<112;else e=1;
    e=e-16383-112;big_u(&num,mantissa);
    if(!scientific){
        for(i=0;i<precision;i++)if(!mul_small(&num,5))return -1;
        if(e+precision>=0){if(!shift(&num,e+precision))return -1;}
        else presentation_shift_round(&num,-e-precision);
        do{ds[digits++]=(char)('0'+presentation_div10(&num));}while(num.n);
        if(digits<=precision){out[pos++]='0';if(precision)out[pos++]='.';for(i=digits;i<precision;i++)out[pos++]='0';}
        for(i=digits-1;i>=0;i--){out[pos++]=ds[i];if(i==precision&&i)out[pos++]='.';}
    }else{
        big_u(&den,1);
        if(e>=0){if(!shift(&num,e))return -1;}else if(!shift(&den,-e))return -1;
        if(num.n){
            k=((bitlen(&num)-bitlen(&den))*30103)/100000;
            copy(&a,&num);copy(&b,&den);if(k>=0)pow10(&b,k);else pow10(&a,-k);
            while(cmp(&a,&b)<0){k--;mul_small(&a,10);}
            copy(&temp,&b);mul_small(&temp,10);
            while(cmp(&a,&temp)>=0){k++;copy(&b,&temp);mul_small(&temp,10);}
            for(i=0;i<=precision;i++){
                int digit=0;while(cmp(&a,&b)>=0){sub(&a,&b);digit++;}ds[i]=(char)('0'+digit);
                if(i<precision)mul_small(&a,10);
            }
            copy(&temp,&a);shift(&temp,1);i=cmp(&temp,&b);
            if(i>0||(i==0&&((ds[precision]-'0')&1))){
                for(i=precision;i>=0&&ds[i]=='9';i--)ds[i]='0';
                if(i>=0)ds[i]++;else{ds[0]='1';k++;}
            }
        }else for(i=0;i<=precision;i++)ds[i]='0';
        out[pos++]=ds[0];if(precision)out[pos++]='.';
        for(i=1;i<=precision;i++)out[pos++]=ds[i];
        out[pos++]=(char)(scientific==2?'E':'e');out[pos++]=k<0?'-':'+';if(k<0)k=-k;
        digits=0;do{ds[digits++]=(char)('0'+k%10);k/=10;}while(k);
        if(digits<2)out[pos++]='0';
        while(digits)out[pos++]=ds[--digits];
    }
    out[pos]=0;return pos;
}
static void presentation_emit(WideRequest *r,const char *s,int64_t n)
{
    int64_t i;
    if(n<0||r->used>INT64_MAX-n){r->status=1;return;}
    if(r->buffer){if(r->used+n>r->length){r->status=1;return;}for(i=0;i<n;i++)r->buffer[r->used+i]=s[i];}
    r->used+=n;
}
static void presentation_execute(WideRequest *r)
{
    const Presentation *s=(const Presentation *)r->input;
    const char *text,*fill=(const char *)(s+1);int64_t length,i,left=0,right=0,pad,prefix=0;
    char plain[5200];uint64_t count=0,offset,bytes;WideRequest conversion;int numeric=r->ty!=0;
    r->status=0;r->used=0;
    if(r->ty&&r->ty<1000){
        conversion=*r;conversion.buffer=plain;
        conversion.base=s->type=='b'?2:s->type=='o'?8:s->type=='x'||s->type=='X'?16:10;
        conversion.aux=!!(s->flags&PF_PREFIX);
        if(integer_format(&conversion)){r->status=1;return;}
        length=(int64_t)conversion.out.lo;
        if(s->type=='X')for(i=0;i<length;i++)if((plain[i]>='a'&&plain[i]<='f')||plain[i]=='x')plain[i]=(char)(plain[i]-32);
        text=plain;
    }else if(r->ty&&(s->precision>=0||s->type=='f'||s->type=='e'||s->type=='E')){
        length=presentation_real(r,plain,s->precision>=0?(int)s->precision:6,s->type=='e'?1:s->type=='E'?2:0);
        if(length<0){r->status=1;return;}text=plain;
    }else{
        const int64_t *raw=(const int64_t *)(uintptr_t)r->b.lo;
        if(!raw){r->status=1;return;}length=*raw;text=(const char *)(raw+1);
    }
    if((s->flags&PF_PLUS)&&(!length||text[0]!='-')){
        prefix=1;
    }
    if(s->width){
        for(i=0;i<length;i++)if(text[i]=='\n'||text[i]=='\r'||text[i]=='\t'){r->status=2;return;}
        if(grapheme_scan((const unsigned char *)text,(uint64_t)length,-1,&offset,&bytes,&count)){r->status=1;return;}
    }else count=(uint64_t)length;
    pad=s->width>(int64_t)count+prefix?s->width-(int64_t)count-prefix:0;
    if(s->flags&PF_ZERO){
        if(prefix)presentation_emit(r,"+",1);
        if(length&&(text[0]=='-'||text[0]=='+')){presentation_emit(r,text++,1);length--;}
        if(length>=2&&text[0]=='0'&&(text[1]=='b'||text[1]=='o'||text[1]=='d'||text[1]=='x'||text[1]=='X')){presentation_emit(r,text,2);text+=2;length-=2;}
        for(i=0;i<pad;i++)presentation_emit(r,"0",1);
        presentation_emit(r,text,length);return;
    }
    if(s->align=='<'||(!s->align&&!numeric))right=pad;
    else if(s->align=='^'){left=pad/2;right=pad-left;}else left=pad;
    for(i=0;i<left;i++)presentation_emit(r,fill,s->fill_length);
    if(prefix)presentation_emit(r,"+",1);
    presentation_emit(r,text,length);
    for(i=0;i<right;i++)presentation_emit(r,fill,s->fill_length);
}

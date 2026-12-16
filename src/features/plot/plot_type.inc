static void plot_bad(Node *n){
 error_tok(n->tok,"%s",diagnostic_japanese?"plot の引数、型または利用場所が正しくありません":"Invalid plot argument, type or context");
}
static int plot_allowed(const char *opts,const char *key){
 size_t len=strlen(key);
 for(const char *p=opts;*p;){if(!strncmp(p,key,len)&&(!p[len]||p[len]==' '))return 1;
 p=strchr(p,' ');if(!p)break;p++;}
 return 0;
}
static void check_plot(Node *n){
 static const struct {int min,max;const char *opts;} specs[]={
#define PLOT_API(id,name,lo,hi,opt) {lo,hi,opt},
#include "plot_api.def"
#undef PLOT_API
 };
 static const struct {const char *name;char kind;} keys[]={
#define PLOT_OPT(id,name,kind) {name,#kind[0]},
#include "plot_options.def"
#undef PLOT_OPT
 };
 int b=n->val;int pos=0, named=0;
 int lo=specs[b-BI_PLOT_LINE].min, hi=specs[b-BI_PLOT_LINE].max;
 const char *opts=specs[b-BI_PLOT_LINE].opts;
 if(!cur_func||cur_func->is_async||n->inc)plot_bad(n);
 if(b==BI_PLOT_SHOW){
 if(checking_target!=TARGET_WINDOWS)error_tok(n->tok,"%s",diagnostic_japanese?"plot.show は Windows 専用です":"plot.show requires Windows");
 cur_func->gui_effect=cur_ast->gui_used=1;
 }
 cur_ast->plot_used=1;
 n->ty=TY_VOID;n->nargs=0;unsigned char used[PA_END]={0};
 for(Node **pp=&n->lhs;*pp;pp=&(*pp)->next){
 Node *p=*pp,*next=p->next; Token *key=p->arg_name;
 char kind='A';int slot;
 if(key){
 named=1;size_t j=0;
 for(;j<sizeof(keys)/sizeof(*keys);j++)if(same_name(key->loc,key->len,keys[j].name,strlen(keys[j].name)))break;
 if(j==sizeof(keys)/sizeof(*keys)||!plot_allowed(opts,keys[j].name))plot_bad(p);
 slot=PA_WIDTH+(int)j;kind=keys[j].kind;
 if(b==BI_PLOT_SHOW)kind='I';
 }else{
 if(named||pos>=hi)plot_bad(p);
 slot=pos++;
if(b>=BI_PLOT_TITLE&&b<=BI_PLOT_YLABEL)kind='S';
 if(b==BI_PLOT_GRID||b==BI_PLOT_LEGEND){kind='B';slot=PA_ENABLED;}
 if(b==BI_PLOT_XLIM||b==BI_PLOT_YLIM)kind='N';
 }
 if(used[slot]++||n->nargs>=32)plot_bad(p);
 n->plot_slots[n->nargs++]=slot;
 p->next=NULL;
 check_expr(p);
 Type t=p->ty;
 if(b==BI_PLOT_BAR&&slot==0&&array_base(t)==TY_STR&&next&&!next->arg_name)kind='L';
 if(kind=='A'){if(array_rank(t)!=1||!is_numeric(array_base(t)))plot_bad(p);}
 else if(kind=='N'){if(!is_numeric(t))plot_bad(p);}
 else if(kind=='S'){if(t!=TY_STR&&t!=TY_CHAR)plot_bad(p);*pp=coerce(p,TY_STR,p->tok,"plot");}
 else if(kind=='L'){if(array_rank(t)!=1||array_base(t)!=TY_STR)plot_bad(p);}
 else if(kind=='B'){if(t!=TY_BOOL)plot_bad(p);}
else if(kind=='I'){if(!type_is_integer(t))plot_bad(p); *pp=coerce(p,TY_INT,p->tok,"plot");}
 else plot_bad(p);
 if(slot==PA_COLOR&&is_const_expr(*pp)&&(uint64_t)eval_const(*pp).i>0xffffff)plot_bad(p);
 (*pp)->next=next;
 }
 if(pos<lo)plot_bad(n);
if((b==BI_PLOT_XLIM||b==BI_PLOT_YLIM)&&pos==1)plot_bad(n);
 if((b==BI_PLOT_XTICKS||b==BI_PLOT_YTICKS)&&!pos&&used[PA_LABELS])plot_bad(n);
}

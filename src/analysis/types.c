#include "qyc.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    int is_task;
    Type map_key, map_value, tagged_value, result_error;
    Function *signature;
    EnumDef *enumeration;
    Model *model;
    Interface *contract;
    Token *tok;
    char *path;
    Using *scope;
    Type resolved;
    Type element;
    int rank;
    char *name;
} DynamicType;

static DynamicType *types;
static int count;
static Ast *type_program;

int type_is_array(Type ty)
{
    return (int)ty >= TY_ARRAY && !types[(int)ty - TY_ARRAY].map_key && !types[(int)ty - TY_ARRAY].tagged_value && !types[(int)ty - TY_ARRAY].is_task && !types[(int)ty - TY_ARRAY].signature && types[(int)ty - TY_ARRAY].enumeration == NULL && types[(int)ty - TY_ARRAY].model == NULL && types[(int)ty - TY_ARRAY].contract == NULL && types[(int)ty - TY_ARRAY].path == NULL;
}

Type array_type(Type element)
{
    int i;
    DynamicType *grown;
    for (i = 0; i < count; i++) {
        if (!types[i].map_key && !types[i].tagged_value && !types[i].is_task && !types[i].signature && !types[i].enumeration && !types[i].model && !types[i].contract && !types[i].path && types[i].element == element) {
            return (Type)(TY_ARRAY + i);
        }
    }
    grown = realloc(types, (size_t)(count + 1) * sizeof(*types));
    if (grown == NULL) {
        fatal(QMSG_0771);
    }
    types = grown;
    memset(&types[count], 0, sizeof(types[count]));
    types[count].element = element;
    types[count].rank = array_rank(element) + 1;
    return (Type)(TY_ARRAY + count++);
}

Type array_element(Type array)
{
    return types[(int)array - TY_ARRAY].element;
}

Type array_base(Type array)
{
    while (type_is_array(array)) {
        array = array_element(array);
    }
    return array;
}

int array_rank(Type array)
{
    return type_is_array(array) ? types[(int)array - TY_ARRAY].rank : 0;
}

int type_is_model(Type ty)
{
    return (int)ty >= TY_ARRAY && types[(int)ty - TY_ARRAY].model != NULL;
}
Model *type_model(Type ty) { return types[(int)ty - TY_ARRAY].model; }
static Type add_type(DynamicType entry)
{
    DynamicType *grown = realloc(types, (size_t)(count + 1) * sizeof(*types));
    if (!grown) fatal(QMSG_0589);
    types = grown; types[count] = entry; return (Type)(TY_ARRAY + count++);
}
#include "../features/functions/function_types.inc"

int type_is_task(Type ty) { return (int)ty >= TY_ARRAY && types[(int)ty-TY_ARRAY].is_task; }
Type task_result(Type ty) { return types[(int)ty-TY_ARRAY].element; }
Type task_type(Type result)
{
    DynamicType e = {0}; int i;
    for(i=0;i<count;i++)if(types[i].is_task && types[i].element==result)return (Type)(TY_ARRAY+i);
    e.is_task=1;e.element=result;return add_type(e);
}
Type model_type(Model *model)
{
    DynamicType e = {0}; e.model = model; return add_type(e);
}
int type_is_hash_collection(Type ty)
{
    return type_is_model(ty) && type_model(ty)->map_key != TY_NONE;
}

int type_is_set(Type ty)
{
    return type_is_hash_collection(ty) && type_model(ty)->map_value == TY_NONE;
}

Type map_type_syntax(Token *site, Type key, Type value)
{
    DynamicType entry = {0};
    entry.tok = site;
    entry.map_key = key;
    entry.map_value = value;
    return add_type(entry);
}

static Type resolved_map(Token *site, Type key, Type value)
{
    Model *m;
    for (m = type_program->models; m; m = m->next)
        if (m->map_key == key && m->map_value == value) return m->ty;
    m = calloc(1, sizeof(*m));
    if (!m) fatal(QMSG_0589);
    m->tok = site;
    m->name = ".map";
    m->map_key = key;
    m->map_value = value;
    m->field_count = 1; /* private storage slot, with no language-visible field */
    m->ty = model_type(m);
    m->next = type_program->models;
    type_program->models = m;
    return m->ty;
}

Type tagged_value_type(Type ty)
{
    return type_is_model(ty) ? type_model(ty)->tagged_value : TY_NONE;
}

Type result_error_type(Type ty)
{
    return type_is_model(ty) ? type_model(ty)->result_error : TY_NONE;
}

Type tagged_type_syntax(Token *site, Type value, Type error)
{
    DynamicType entry = {0};
    entry.tok = site;
    entry.tagged_value = value;
    entry.result_error = error;
    return add_type(entry);
}

static Type resolved_tagged_type(Token *site, Type value, Type error)
{
    for (Model *m = type_program->models; m; m = m->next)
        if (m->tagged_value == value && m->result_error == error) return m->ty;
    Model *m = calloc(1, sizeof(*m));
    int count = error == TY_NONE ? 2 : 3;
    ModelField *fields = calloc((size_t)count, sizeof(*fields));
    if (!m || !fields) fatal(QMSG_0589);
    m->tok = site;
    m->name = error == TY_NONE ? ".option" : ".result";
    m->tagged_value = value;
    m->result_error = error;
    m->field_count = count;
    m->fields = fields;
    m->state = 2;
    m->ty = model_type(m);
    fields[0] = (ModelField){.next = &fields[1], .model = m, .tok = site,
                            .name = ".present", .ty = TY_BOOL, .is_private = 1};
    fields[1] = (ModelField){.model = m, .tok = site, .name = ".value",
                            .ty = value, .index = 1, .is_private = 1};
    if (error != TY_NONE) {
        fields[1].next = &fields[2];
        fields[2] = (ModelField){.model = m, .tok = site, .name = ".error",
                                .ty = error, .index = 2, .is_private = 1};
    }
    m->next = type_program->models;
    type_program->models = m;
    return m->ty;
}

Type option_type(Token *site, Type value)
{
    return resolved_tagged_type(site, value, TY_NONE);
}

int type_is_interface(Type ty)
{
    return (int)ty >= TY_ARRAY && types[(int)ty - TY_ARRAY].contract != NULL;
}
Interface *type_interface(Type ty) { return types[(int)ty - TY_ARRAY].contract; }
Type interface_type(Interface *contract)
{
    DynamicType e = {0}; e.contract = contract; return add_type(e);
}
Type named_type(Token *tok, const char *name, Using *scope)
{
    DynamicType e = {0}; size_t n = strlen(name);
    e.path = malloc(n + 1); if (!e.path) fatal(QMSG_0592);
    memcpy(e.path, name, n + 1); e.tok = tok; e.scope = scope;
    return add_type(e);
}

static void add_type_text(Buffer *out, const char *text)
{
    buf_add(out, (const unsigned char *)text, strlen(text));
}

/* Named types use their declaring module, regardless of local using aliases. */
static void add_nominal_type(Buffer *out, Token *site, const char *name)
{
    const char *module = site->source->module->name;
    if (*module && !(site->source->module->builtin && !strcmp(module,"lib") &&
                     (!strcmp(name,"Error") || !strcmp(name,"ErrorCode")))) {
        add_type_text(out, module);
        buf_add_u8(out, '.');
    }
    add_type_text(out, name);
}

static void describe_type(Buffer *out, Type ty, const ArrayDim *dims, int *complete)
{
    const DynamicType *entry;
    if ((int)ty < TY_ARRAY) {
        add_type_text(out, type_name(ty));
        return;
    }
    entry = &types[(int)ty - TY_ARRAY];
    if (entry->path) {
        if (entry->resolved) describe_type(out, entry->resolved, dims, complete);
        else {
            add_type_text(out, entry->path);
            *complete = 0;
        }
    } else if (entry->map_key || (entry->model && entry->model->map_key)) {
        Type key = entry->model ? entry->model->map_key : entry->map_key;
        Type value = entry->model ? entry->model->map_value : entry->map_value;
        add_type_text(out, value == TY_NONE ? "lib.Set(" : "lib.Map(");
        describe_type(out, key, NULL, complete);
        if (value != TY_NONE) {
            add_type_text(out, ", ");
            describe_type(out, value, NULL, complete);
        }
        buf_add_u8(out, ')');
    } else if (entry->tagged_value || (entry->model && entry->model->tagged_value)) {
        Type error = entry->model ? entry->model->result_error : entry->result_error;
        add_type_text(out, error == TY_NONE ? "lib.Option(" : "lib.Result(");
        describe_type(out, entry->model ? entry->model->tagged_value : entry->tagged_value, NULL, complete);
        if (error != TY_NONE) {
            add_type_text(out, ", ");
            describe_type(out, error, NULL, complete);
        }
        buf_add_u8(out, ')');
    } else if (entry->model) {
        add_nominal_type(out, entry->model->tok, entry->model->name);
    } else if (entry->enumeration) {
        add_nominal_type(out, entry->enumeration->tok, entry->enumeration->name);
    } else if (entry->contract) {
        add_nominal_type(out, entry->contract->tok, entry->contract->name);
    } else if (entry->signature) {
        const Function *sig = entry->signature;
        add_type_text(out, sig->is_async?"func async ":"func ");
        describe_type(out, sig->ret, sig->return_dims, complete);
        buf_add_u8(out, '(');
        for (const Var *p = sig->params; p; p = p->next) {
            if (p != sig->params) add_type_text(out, ", ");
            if (p->is_ref) add_type_text(out, p->is_readonly ? "view " : "ref ");
            describe_type(out, p->ty, p->dims, complete);
            if (p->ty == TY_VOID && sig->param_count == 1) add_type_text(out, " value");
        }
        buf_add_u8(out, ')');
    } else if (entry->is_task) {
        add_type_text(out, "async ");
        describe_type(out, entry->element, NULL, complete);
    } else {
        Type base = array_base(ty);
        if (type_is_task(base)) add_type_text(out, "async");
        else {
            if (type_is_function(base)) buf_add_u8(out, '(');
            describe_type(out, base, NULL, complete);
            if (type_is_function(base)) buf_add_u8(out, ')');
        }
        for (int rank = array_rank(ty); rank > 0; rank--) {
            if (dims && dims->checked && dims->limit >= 0) {
                char bound[32];
                snprintf(bound, sizeof(bound), "[%lld]", dims->limit);
                add_type_text(out, bound);
            } else if (dims && !dims->checked && dims->bound) {
                add_type_text(out, "[?]");
                *complete = 0;
            } else add_type_text(out, "[]");
            if (dims) dims = dims->next;
        }
        if (type_is_task(base)) {
            buf_add_u8(out, ' ');
            describe_type(out, task_result(base), NULL, complete);
        }
    }
}

const char *dynamic_type_name(Type ty)
{
    DynamicType *entry = &types[(int)ty - TY_ARRAY];
    Buffer out;
    int complete = 1;
    if (entry->name) return entry->name;
    buf_init(&out);
    describe_type(&out, ty, NULL, &complete);
    buf_add_u8(&out, 0);
    /* Parser diagnostics can precede name resolution or bound evaluation. */
    if (complete) entry->name = (char *)out.data;
    return (char *)out.data;
}

Type resolve_type(Type ty)
{
    int index;
    Type element, result;
    if ((int)ty < TY_ARRAY) return ty;
    index = (int)ty - TY_ARRAY;
    if (types[index].resolved) return types[index].resolved;
    if(types[index].signature){
        Function f=*types[index].signature;Var *p,**tail=&f.params,*old=types[index].signature->params;
        f.ret=resolve_type(f.ret);f.params=NULL;
        for(;old;old=old->next){p=malloc(sizeof(*p));if(!p)fatal(QMSG_0589);*p=*old;p->ty=resolve_type(p->ty);p->next=NULL;*tail=p;tail=&p->next;}
        check_function_shape(&f);result=function_type(&f);types[index].resolved=result;return result;
    }
    if (types[index].map_key) {
        Token *site = types[index].tok;
        Type key = resolve_type(types[index].map_key);
        Type value = resolve_type(types[index].map_value);
        result = resolved_map(site, key, value);
    } else if (types[index].tagged_value) {
        Token *site = types[index].tok;
        Type value = resolve_type(types[index].tagged_value);
        Type error = resolve_type(types[index].result_error);
        result = resolved_tagged_type(site, value, error);
    } else if (types[index].path) result = resolve_module_type(types[index].tok, types[index].path, types[index].scope);
    else if (types[index].enumeration || types[index].model || types[index].contract) return ty;
    else { element = resolve_type(types[index].element); result = types[index].is_task ? task_type(element) : array_type(element); }
    types[index].resolved = result; return result;
}
void resolve_model_types(Ast *ast)
{
    Function *fn; Model *m; ModelField *f; Var *v;
    type_program = ast;
    for (Module *mod=ast->modules; mod; mod=mod->next)
        if (mod->ast) for (TypeAlias *a=mod->ast->aliases; a; a=a->all_next)
            (void)resolve_type(a->base);
    for (m = ast->models; m; m = m->next)
        for (f = m->fields; f; f = f->next) f->ty = resolve_type(f->ty);
    for (fn = ast->funcs; fn; fn = fn->next) {
        fn->ret = resolve_type(fn->ret);
        for (v = fn->params; v; v = v->next) v->ty = resolve_type(v->ty);
        for (v = fn->locals; v; v = v->next) v->ty = resolve_type(v->ty);
    }
    { Interface *in;
      for (in = ast->interfaces; in; in = in->next)
          for (fn = in->methods; fn; fn = fn->next) {
              fn->ret = resolve_type(fn->ret);
              for (v = fn->params; v; v = v->next) v->ty = resolve_type(v->ty);
          }
    }
    for (m = ast->models; m; m = m->next) {
        Implementation *im;
        for (im = m->implements; im; im = im->next) im->ty = resolve_type(im->ty);
    }
    for (v = ast->global_vars; v; v = v->next) v->ty = resolve_type(v->ty);
}

/* Logical integer widths; runtime scalar slots stay eight bytes. */
int type_is_integer(Type ty) { return ty >= TY_I64 && ty <= TY_U128; }
int integer_unsigned(Type ty) { return (ty >= TY_U8 && ty <= TY_U64) || ty == TY_U128; }
int integer_width(Type ty)
{
    switch (ty) {
    case TY_I128: case TY_U128: return 128;
    case TY_I8: case TY_U8: return 8;
    case TY_I16: case TY_U16: return 16;
    case TY_I32: case TY_U32: return 32;
    default: return 64;
    }
}
Type integer_type(int bits, int u)
{
    return bits == 8 ? (u ? TY_U8 : TY_I8) : bits == 16 ? (u ? TY_U16 : TY_I16) :
           bits == 32 ? (u ? TY_U32 : TY_I32) : bits == 128 ? (u ? TY_U128 : TY_I128) : (u ? TY_U64 : TY_I64);
}
long long integer_normalize(long long value, Type ty)
{
    int bits = integer_width(ty); uint64_t n = (uint64_t)value;
    if (bits < 64) {
        uint64_t mask = (UINT64_C(1) << bits) - 1;
        n &= mask;
        if (!integer_unsigned(ty) && (n & (UINT64_C(1) << (bits - 1)))) n |= ~mask;
    }
    return integer_bits(n);
}
int integer_fits(long long value, Type from, Type to)
{
    int bits = integer_width(to); uint64_t n = (uint64_t)value;
    if (bits == 128) return !integer_unsigned(to) || integer_unsigned(from) || value >= 0;
    if (integer_unsigned(to)) {
        if (!integer_unsigned(from) && value < 0) return 0;
        return bits == 64 || n < (UINT64_C(1) << bits);
    }
    if (integer_unsigned(from)) return n <= (bits == 64 ? INT64_MAX : (UINT64_C(1) << (bits - 1)) - 1);
    return bits == 64 || (value >= -(INT64_C(1) << (bits - 1)) && value < (INT64_C(1) << (bits - 1)));
}
Type integer_common(Type a, Type b)
{
    int aw = integer_width(a), bw = integer_width(b), bits = aw > bw ? aw : bw;
    int au = integer_unsigned(a), bu = integer_unsigned(b);
    if (au == bu) return integer_type(bits, au);
    if ((au ? aw : bw) >= (au ? bw : aw)) {
        if (bits == 128) return TY_NONE;
        bits = bits == 8 ? 16 : bits == 16 ? 32 : bits == 32 ? 64 : 128;
    }
    return integer_type(bits, 0);
}

static const Type components[] = {TY_HALF, TY_FLOAT, TY_DOUBLE, TY_QUAD};
static const int complex_tags[] = {NM_C32, NM_C64, NM_C128, NM_C256};
int type_is_complex(Type ty) { return ty >= TY_C32 && ty <= TY_C256; }
Type complex_component(Type ty) { return components[ty - TY_C32]; }
int complex_tag(Type ty) { return complex_tags[ty - TY_C32]; }
Type complex_type(Type component)
{
    for (int i=0; i<4; i++) if (component == components[i]) return TY_C32 + i;
    return TY_NONE;
}
Type complex_common(Type a, Type b)
{
    if (!type_is_complex(a)) a = complex_type(a);
    if (!type_is_complex(b)) b = complex_type(b);
    return a > b ? a : b;
}

int type_is_real(Type ty) { return ty == TY_HALF || ty == TY_FLOAT || ty == TY_DOUBLE || ty == TY_QUAD; }
int type_is_boxed(Type ty) { return ty == TY_I128 || ty == TY_U128 || ty == TY_QUAD; }
int type_is_wide(Type ty) { return type_is_boxed(ty) || ty == TY_HALF; }
int wide_tag(Type ty) {
    if(ty==TY_VOID)return 2000;
    if (type_is_integer(ty)) return integer_unsigned(ty) ? integer_width(ty) : -integer_width(ty);
    return ty == TY_HALF ? W_HALF : ty == TY_FLOAT ? W_FLOAT : ty == TY_DOUBLE ? W_DOUBLE : W_QUAD;
}
Type real_common(Type a, Type b) {
    if (a == TY_QUAD || b == TY_QUAD) return TY_QUAD;
    if (a == TY_DOUBLE || b == TY_DOUBLE) return TY_DOUBLE;
    if (a == TY_FLOAT || b == TY_FLOAT) return TY_FLOAT;
    return TY_HALF;
}

/* Logical payload widths, independently of runtime slots and allocation. */
int value_bit_width(Type ty)
{
    if(type_is_function(ty) || ty == TY_HWND)return 64;
    if(type_is_enum(ty))return 32;
    if(type_is_integer(ty))return integer_width(ty);
    if(ty==TY_HALF)return 16;
    if(ty==TY_FLOAT)return 32;
    if(ty==TY_DOUBLE)return 64;
    if(ty==TY_QUAD)return 128;
    if(type_is_complex(ty))return complex_tag(ty)-2000;
    if(ty==TY_BOOL)return 1;
    if(ty==TY_VOID)return 0;
    return -1;
}

int type_is_enum(Type ty) { return (int)ty>=TY_ARRAY && types[(int)ty-TY_ARRAY].enumeration!=NULL; }
EnumDef *type_enum(Type ty) { return types[(int)ty-TY_ARRAY].enumeration; }
Type enum_type(EnumDef *definition) { DynamicType e={0};e.enumeration=definition;return add_type(e); }
EnumMember *enum_find(EnumDef *definition,const char *name) {
    EnumMember *m;
    if(error_common_code(definition->ty)&&strchr(name,'.'))return NULL;
    for(m=definition->members;m;m=m->next)if(!strcmp(m->name,name))return m;
    return NULL;
}

#include "schema.h"
static void schema_name(Buffer *out, const char *s, long long index)
{
    buf_add_u64(out, index);
    buf_add_u64(out, strlen(s));
    buf_add(out, (const unsigned char *)s, strlen(s));
}
static void json_schema(Buffer *out, Type ty, ArrayDim *dims, int read, Token *tok, const char *field,
                        int depth)
{
    if (depth > 64 || out->len > 1048576)
        error_tok(tok, QMSG_1121, type_name(ty), field);
    Model *m = type_is_model(ty) ? type_model(ty) : NULL;
    int tag = ty == TY_BOOL                                 ? JS_BOOL
              : ty == TY_CHAR                               ? JS_CHAR
              : ty == TY_STR                                ? JS_STR
              : type_is_array(ty)                           ? JS_ARRAY
              : type_is_enum(ty)                            ? JS_ENUM
              : standard_type_named(ty, "io.json", "Value") ? JS_VALUE
              : m                                           ? (m->map_key        ? JS_MAP
                                                               : m->tagged_value ? JS_OPTION
                                                                                 : JS_MODEL)
              : type_is_integer(ty) || type_is_real(ty)     ? wide_tag(ty)
                                                            : 0;
    if (m && (tag == JS_MAP || tag == JS_OPTION) && !m->default_builder) {
        prepare_model_builder(cur_ast, m);
        finish_model_builder(m);
    }
    if(read==2){
        if(type_is_complex(ty))tag=ty==TY_C64?NM_C64:NM_C128;
        if(tag==JS_VALUE||tag==JS_MAP||(m&&m->field_count>1024)||
           (tag==JS_ENUM&&type_enum(ty)->count>1024))tag=0;
    }
    if (!tag)
        error_tok(tok, QMSG_1121, type_name(ty), field);
    size_t start = out->len;
    buf_add_u32(out, tag);
    buf_add_u32(out, 0);
    buf_add_u64(out, m ? m->field_count : tag == JS_ENUM ? type_enum(ty)->count : 0);
    switch (tag) {
    case JS_ARRAY: {
        ArrayDim *d = dims;
        for (int i = array_rank(ty); i; i--) {
            buf_add_u64(out, i);
            buf_add_u64(out, array_base(ty));
            buf_add_u64(out, d ? d->limit : -1);
            if (d)
                d = d->next;
        }
        json_schema(out, array_element(ty), dims ? dims->next : NULL, read, tok, field, depth + 1);
        break;
    }
    case JS_OPTION:
    case JS_MAP:
        if (m->result_error || (tag == JS_MAP && (m->map_key != TY_STR || !m->map_value)))
            error_tok(tok, QMSG_1121, type_name(ty), field);
        json_schema(out, tag == JS_MAP ? m->map_value : m->tagged_value, NULL, read, tok, field, depth + 1);
        break;
    case JS_ENUM:
        for (EnumMember *e = type_enum(ty)->members; e; e = e->next)
            schema_name(out, e->name, e->value);
        break;
    case JS_MODEL:
        if ((read && m->initializer) || (m->tok->source->module->builtin&&
            !(read==2&&(standard_type_named(ty,"time","DateTime")||standard_type_named(ty,"time","Duration")||standard_type_named(ty,"io","Table")))))
            error_tok(tok, QMSG_1121, type_name(ty), field);
        for (ModelField *f = m->fields; f; f = f->next) {
            if (f->is_private) {
                if (read)
                    error_tok(tok, QMSG_1121, type_name(ty), f->name);
                continue;
            }
            schema_name(out, f->name, f->index);
            json_schema(out, f->ty, f->dims, read, tok, f->name, depth + 1);
        }
        break;
    }
    if(read==2&&tag==JS_MODEL){
        if(standard_type_named(ty,"time","DateTime"))buf_set_u32(out,start,JS_DATE);
        if(standard_type_named(ty,"io","Table"))buf_set_u32(out,start,JS_TABLE);
    }
    buf_set_u32(out, start + 4, out->len - start);
}
static void json_metadata(Node *n, Type ty, int read)
{
    Buffer out;
    buf_init(&out);
    json_schema(&out, ty, NULL, read, n->tok, "$", 0);
    n->json_schema = (char *)out.data;
    n->schema_size = out.len;
}
static Type json_target(Node *p)
{
    Type ty = p->numeric_hint;
    if (!ty && (p->kind == ND_VAR || p->kind == ND_FIELD)) {
        Node *base = p;
        while (base->kind == ND_FIELD)
            base = base->lhs;
        if (base->kind == ND_VAR && base->name) {
            Buffer path;
            buf_init(&path);
            for (Token *part = base->tok;; part = part->next) {
                buf_add(&path, (const unsigned char *)part->loc, part->len);
                if (!part->next || part->next->len != 1 || *part->next->loc != '.')
                    break;
                buf_add_u8(&path, '.');
                part = part->next;
            }
            buf_add_u8(&path, 0);
            ty = named_type(base->tok, (char *)path.data, base->usings);
            buf_free(&path);
        }
    }
    if (!ty)
        error_tok(p->tok, QMSG_0961);
    ty = resolve_type(ty);
    p->kind = ND_NUM;
    p->ty = TY_INT;
    p->val = 0;
    p->lhs = p->rhs = NULL;
    return ty;
}
static void json_member(Node *n, int method, Type ret)
{
    Node *self = n->lhs;
    n->kind = ND_BUILTIN;
    n->val = BI_NET_JSON_PARSE;
    n->net_method = method;
    self->next = n->rhs;
    n->rhs = NULL;
    n->nargs++;
    n->ty = ret;
    n->net_slots[0] = 0;
    n->net_slots[1] = 1;
}
static int json_method(Node *n)
{
    Type ty = n->lhs->ty;
    if (!standard_type_named(ty, "io.json", "Value"))
        return 0;
    Node *arg = n->rhs;
    if (!strcmp(n->name, "keys") && !arg)
        json_member(n, JV_KEYS, array_type(TY_STR));
    else if (!strcmp(n->name, "read") && arg && !arg->next && arg->arg_name &&
             same_name(arg->arg_name->loc, arg->arg_name->len, "type", 4)) {
        Type type = json_target(arg);
        json_metadata(n, type, 1);
        json_member(n, JV_READ, type);
    } else if ((!strcmp(n->name, "contains") || !strcmp(n->name, "get")) && arg && !arg->next &&
               !arg->arg_name) {
        check_expr(arg);
        int has = !strcmp(n->name, "contains"), key = type_is_text(arg->ty);
        n->rhs = coerce(arg, has || key ? TY_STR : TY_I64, arg->tok, n->name);
        json_member(n,
                    has   ? JV_CONTAINS
                    : key ? JV_KEY
                          : JV_INDEX,
                    has ? TY_BOOL : checked_option_type(n->tok, ty));
    } else
        return 0;
    return 1;
}

/*
 * 工程4：型検査
 *
 * 式の型を決めてノードに付け、必要な型変換（ND_CAST）を挿入する。
 * 推論付きのローカル変数・const は初期値から型を決め、それ以外は明示された型を使う。
 *
 * 暗黙の型変換の規則
 *   int    → float・double      許可（自動昇格）
 *   float  → double             許可
 *   double → float              リテラルだけでできた式（例：3.14、-0.5、100 * 3.14）のときだけ許可
 *   char   → str               許可（同じ文字列の表現）
 *   str    → char              1スカラー値に限り許可。定数なら静的検査、それ以外は実行時検査
 *   それ以外（float → int、int → bool など）はコンパイルエラー
 *
 * 小数リテラルは double として扱う。
 * 演算の結果の型は、int < float < double の広いほうに合わせる。
 * ただし float と「小数リテラル」の演算は float にする。
 *
 * %：int 同士のみ。結果は int（余りの符号は割られる数と同じ）。
 * ^：整数指数は底の型を保ち、実数指数は小数型とする。
 *
 * 比較：数値同士は上と同じ規則で型をそろえて比べる。bool 同士・str 同士は == と != のみ。
 * and・or・not・if の条件は bool のみ。
 * const の値はここでコンパイル時に計算し、リテラルのノードとして変数に持たせる。
 */

#include "qyc.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

const char *type_name(Type ty)
{
    if(ty==TY_GROUP)return "task.Group";
    if ((int)ty >= TY_ARRAY) return dynamic_type_name(ty);
    switch (ty) {
    case TY_I128: return "int_128";
    case TY_U128: return "uint_128";
    case TY_HALF: return "half";
    case TY_QUAD: return "quadruple";
    case TY_I64: return "int_64";
    case TY_I8: return "int_8";
    case TY_I16: return "int_16";
    case TY_I32: return "int";
    case TY_U8: return "uint_8";
    case TY_U16: return "uint_16";
    case TY_U32: return "uint";
    case TY_U64: return "uint_64";
    case TY_C32: return "complex_32";
    case TY_C64: return "complex_64";
    case TY_C256: return "complex_256";
    case TY_C128: return "complex_128";
    case TY_FLOAT:
        return "float";
    case TY_DOUBLE:
        return "double";
    case TY_BOOL:
        return "bool";
    case TY_STR:
        return "str";
    case TY_CHAR:
        return "char";
    case TY_SERVER:return "net.http.Server";
    case TY_EXCHANGE:return "net.http.Exchange";
    case TY_FIGURE:return "plot.Figure";
    case TY_DB_TX:return "sqlite.Transaction";
    case TY_DB:return "sqlite.Connection";
    case TY_WS:return "net.ws.Connection";
    case TY_UDP: return "net.udp.Socket";
    case TY_STREAM: return "net.tcp.Stream";
    case TY_LISTENER: return "net.tcp.Listener";
    case TY_IMAGE: return "gui.Image";
    case TY_CANVAS: return "gui.Canvas";
#define WIDGET(name) case TY_UI_##name: return "gui." #name;
#include "../features/gui/gui_types.def"
#undef WIDGET
    case TY_WINDOW: return "gui.Window";
    case TY_HWND: return "HWND";
    case TY_FILE:
        return "io.File";
    case TY_VOID:
        return "void";
    case TY_ADDR:
        return QMSG_0600;
    default:
        return QMSG_0791;
    }
}

int type_is_text(Type ty)
{
    return ty == TY_STR || ty == TY_CHAR;
}

static int is_numeric(Type ty)
{
    return type_is_integer(ty) || type_is_real(ty);
}

static int is_number(Type ty) { return is_numeric(ty) || type_is_complex(ty); }

static Ast *cur_ast;
static Target checking_target;
static Function *cur_func;
static int allow_void;          /* 次に調べる呼び出しが文として使われるなら 1 */
static int const_check_depth;
static int function_check_depth;
static int time_pure_builtin(int b);
static int io_has_recovery;

static void check_try_open(Node *node);

/* const の計算に使う値 */
typedef struct {
    Type ty;
    Function *function;
    WideBits wide;
    long long i;        /* all integer types and bool; unsigned uses the same bits */
    WideBits pair[2];
    double d;           /* float・double（float は float に丸めた値） */
    char *s;            /* str */
    int len;
    Node *items;
} Value;

static Value eval_const(Node *node);
static int is_const_expr(Node *node);
static void check_expr(Node *node);
static void check_slice(Node *node, Type expected);
static int contains_hash_collection(Type ty, int depth);
static Type checked_option_type(Token *tok, Type value);
static void check_option_some(Node *node);
static void check_tagged_method(Node *node);
static void check_result_constructor(Node *node, Type expected);
static int is_result_constructor(Builtin builtin)
{
    return builtin == BI_LIB_OK || builtin == BI_LIB_ERR;
}
static void const_error(Node *node, const char *msg);
static Node *value_node(Value v, Token *tok);
static void check_expected(Node *node, Type expected);
static void check_function_value(Node *node,Type expected);
static void check_lambda(Node *node,Type expected);
static void check_invoke(Node *node);
static void check_dims(ArrayDim *dims);
static Node *copy_array(Node *source, ArrayDim *dims, int pad);
static void check_model_init(Node *node, Type expected);
static Node *copy_model(Node *source);
static Node *model_default(Type ty, ArrayDim *dims, Token *tok);
static void validate_const_array(Node *where, Value source, ArrayDim *dims);
static int contains_initializer(Type ty);
static int defaultable(Type ty, ArrayDim *dims);
static void require_default(Type ty, ArrayDim *dims, Token *tok);
static void check_padding(Node *source, Type ty, ArrayDim *dims);
static void check_array_capacity(Node *source, Type ty, ArrayDim *dims);
static void check_construction(Node *node, Model *m);
static void check_initializer_defaults(Model *m);
static void ensure_function(Function *fn, Token *site);
static Function *specialize_generic_call(Node *call);

/*
 * リテラルだけでできた式か（3.14、-0.5、100 * 3.14、2.0^2 など）。
 * double の値でもこの形なら float に自動変換できる。変数や const は含まない。
 */
static int is_float_literal(Node *node)
{
    Node *arg;

    switch (node->kind) {
    case ND_WIDE:
    case ND_COMPLEX:
    case ND_FNUM:
    case ND_NUM:
        return 1;
    case ND_NEG:
    case ND_CAST:
        return is_float_literal(node->lhs);
    case ND_ADD:
    case ND_SUB:
    case ND_MUL:
    case ND_DIV:
    case ND_MOD:
    case ND_POW:
        return is_float_literal(node->lhs) && is_float_literal(node->rhs);
    case ND_CREAL: case ND_CIMAG:
    case ND_ABS:
        return is_float_literal(node->lhs);
    case ND_INT_PARSE:
    case ND_INT_FORMAT:
    case ND_BUILTIN:
        if (node->kind==ND_BUILTIN && node->val==BI_MATH_DIGITS && type_is_real(node->lhs->ty)) return 0;
        if(node->kind==ND_BUILTIN&&(builtin_network(node->val)||type_is_array(node->ty)||(node->val>=BI_MATH_ARANGE&&node->val<BI_INT)||node->val==BI_TASK_YIELD||node->val==BI_TIME_SLEEP_ASYNC||node->val==BI_TASK_GROUP||node->val==BI_TASK_ALL||node->val==BI_TASK_FIRST||node->val==BI_TASK_TIMEOUT||builtin_is_file_async((int)node->val)||node->val>=BI_FILE_OPEN||builtin_is_aggregate((int)node->val)||builtin_is_random((int)node->val)||builtin_is_directory((int)node->val)||(builtin_is_time((int)node->val)&&!time_pure_builtin((int)node->val))))return 0;
        for (arg = node->lhs; arg != NULL; arg = arg->next) {
            if (!is_float_literal(arg)) {
                return 0;
            }
        }
        return 1;
    default:
        return 0;
    }
}

static void ensure_const(Var *v);
static void check_stmt(Node *node);
static int allow_group_factory;
/* Bare i imported by 'using math' can be shadowed before its first use. */
static Token *implicit_unit_use;
static int checking_explicit_group;
static void check_builtin(Node *node);
static void check_input(Node *node);
static void check_print(Node *node);
static void reject_named_arguments(Node *args);
static void check_ref_arg(Node *arg, Var *param, int index);
static void check_print_parts(Node *list);

/* 名前が同じか */
static int same_name(const char *a, int alen, const char *b, int blen)
{
    return alen == blen && strncmp(a, b, (size_t)alen) == 0;
}

static Var *find_global(Module *module, const char *name, int len)
{
    Var *v;

    for (v = cur_ast->global_vars; v != NULL; v = v->next) {
        if (v->tok->source->module == module && same_name(v->name, v->name_len, name, len)) {
            return v;
        }
    }
    return NULL;
}

static Node *new_cast(Node *expr, Type ty)
{
    Node *node;

    node = calloc(1, sizeof(Node));
    if (node == NULL) {
        fatal(QMSG_0437);
    }
    node->kind = ND_CAST;
    node->lhs = expr;
    node->ty = ty;
    node->tok = expr->tok;
    return node;
}

static int untyped_number(Node *n)
{
    switch(n->kind) {
    case ND_FNUM: case ND_WIDE: case ND_NUM: case ND_COMPLEX: return 1;
    case ND_NEG: return untyped_number(n->lhs);
    case ND_ADD: case ND_SUB: case ND_MUL: case ND_DIV: case ND_POW:
        return untyped_number(n->lhs) && untyped_number(n->rhs);
    default: return 0;
    }
}
#include "../features/numeric/wide_type.inc"
static Value convert_value(Node *node,Value v,Type to);
#include "../features/enums/enums_type.inc"

static int integer_literal(Node *n)
{
    if (!type_is_integer(n->ty)) return 0;
    if (n->kind == ND_WIDE && n->raw_numeric) return 1;
    if (n->kind == ND_NUM || (n->kind == ND_VAR && n->var->is_const && n->ty == TY_INT)) return 1;
    if (n->kind == ND_NEG) return integer_literal(n->lhs);
    if (n->kind == ND_ADD || n->kind == ND_SUB || n->kind == ND_MUL || n->kind == ND_DIV || n->kind == ND_MOD || n->kind == ND_POW)
        return integer_literal(n->lhs) && integer_literal(n->rhs);
    return 0;
}
static int integer_constant_fits(Node *expr, Type to)
{
    return type_is_integer(expr->ty) && is_const_expr(expr) && ((type_is_wide(expr->ty) || type_is_wide(to)) ? wide_fits(eval_const(expr), to) : integer_fits(eval_const(expr).i, expr->ty, to));
}
static int integer_widens(Type from, Type to)
{
    return integer_common(from, to) == to;
}
static int real_fits_integer(double d, Type to)
{
    int bits = integer_width(to);
    double maximum = ldexp(1.0, bits - !integer_unsigned(to));
    return isfinite(d) && d >= (integer_unsigned(to) ? 0.0 : -maximum) && d < maximum;
}
/* expr を to 型に変換する。変換できなければ NULL */
static Node *convert(Node *expr, Type to)
{
    Type from;

    from = expr->ty;
    if (from == to) {
        return expr;
    }
    if(error_common_code(to)){
        if(error_code_domain(from)>=0)return new_cast(expr,to);
        return NULL;
    }
    if(type_is_enum(to)&&type_is_integer(from)&&is_const_expr(expr)){
        Value v=eval_const(expr);
        if(type_is_wide(v.ty))v=wide_calculate(expr,W_CONVERT,v,(Value){0},TY_I32,0);
        if(!integer_fits(v.i,v.ty,TY_I32)||!enum_value_member(to,v.i))error_tok(expr->tok,QMSG_0142);
        return new_cast(expr,to);
    }
    if (type_is_complex(to) && is_number(from)) {
        if (complex_common(from,to)==to || untyped_number(expr))
            return new_cast(expr,to);
        error_tok(expr->tok, Q37("NARROW", "Use an explicit complex conversion to reduce precision", "精度を下げる場合は複素数型を明示して変換してください"));
    }
    if (type_is_text(from) && type_is_text(to)) {
        Node *cast = new_cast(expr, to);
        if (to == TY_CHAR && is_const_expr(expr)) {
            (void)eval_const(cast);
        }
        return cast;
    }
    /* 値の形の input は、代入先の型で読む */
    if (expr->kind == ND_INPUT && !expr->input_pattern && from == TY_STR &&
        (type_is_integer(to) || type_is_real(to) || type_is_enum(to) || to == TY_VOID || to == TY_BOOL || type_is_complex(to))) {
        expr->ty = to;
        return expr;
    }
    if (type_is_integer(from) && type_is_integer(to)) {
        if (integer_widens(from, to) || integer_constant_fits(expr, to)) return new_cast(expr, to);
        return NULL;
    }
    if (type_is_integer(from) && type_is_real(to)) {
        return new_cast(expr, to);
    }
    if (type_is_real(from) && type_is_real(to) && (real_common(from,to)==to || is_float_literal(expr))) return new_cast(expr,to);
    if (from == TY_FLOAT && to == TY_DOUBLE) {
        return new_cast(expr, to);
    }
    if (from == TY_DOUBLE && to == TY_FLOAT && is_float_literal(expr)) {
        return new_cast(expr, to);
    }
    return NULL;
}

/* 変換できなければエラーにする */
static Node *coerce(Node *expr, Type to, Token *where, const char *what)
{
    Node *result;

    result = convert(expr, to);
    if (result == NULL) {
        if (expr->ty == TY_DOUBLE && to == TY_FLOAT) {
            error_tok(where, QMSG_0064, what);
        }
        if (type_is_array(to) && type_is_task(array_base(to)) && type_is_task(expr->ty)) {
            Type completed = task_result(expr->ty);
            if (array_rank(completed) == array_rank(to) && array_base(completed) == task_result(array_base(to)))
                error_tok(where, QMSG_0926, what, type_name(expr->ty), type_name(to), type_name(completed));
        }
        error_tok(where, QMSG_0063, what, type_name(expr->ty), type_name(to));
    }
    return result;
}

/* 二項演算の結果の型 */
static Type binary_type(Node *lhs, Node *rhs)
{
    Type l;
    Type r;

    check_expected(lhs, rhs->ty); check_expected(rhs, lhs->ty);
    l = lhs->ty;
    r = rhs->ty;
    if (l == r) {
        return l;
    }
    if (type_is_complex(l) || type_is_complex(r)) {
        if (!untyped_number(lhs) && untyped_number(rhs) && !type_is_integer(l))
            return type_is_complex(l)?l:complex_type(l);
        if (!untyped_number(rhs) && untyped_number(lhs) && !type_is_integer(r))
            return type_is_complex(r)?r:complex_type(r);
        return complex_common(l, r);
    }
    if (type_is_integer(l) && type_is_integer(r)) {
        Type common;
        if (integer_literal(rhs) && integer_constant_fits(rhs, l)) return l;
        if (integer_literal(lhs) && integer_constant_fits(lhs, r)) return r;
        common = integer_common(l, r);
        if (common == TY_NONE) error_tok(lhs->tok, QMSG_0659, type_name(l), type_name(r));
        return common;
    }
    if (type_is_integer(l)) return r;
    if (type_is_integer(r)) return l;
    if (l==TY_QUAD || r==TY_QUAD) return TY_QUAD;
    if (l==TY_HALF && is_float_literal(rhs)) return TY_HALF;
    if (r==TY_HALF && is_float_literal(lhs)) return TY_HALF;
    /* float と double の組み合わせ */
    if (l == TY_FLOAT && is_float_literal(rhs)) {
        return TY_FLOAT;
    }
    if (r == TY_FLOAT && is_float_literal(lhs)) {
        return TY_FLOAT;
    }
    return real_common(l,r);
}

static const char *cmp_name(CmpKind kind)
{
    switch (kind) {
    case CMP_EQ:
        return "==";
    case CMP_NE:
        return "!=";
    case CMP_LT:
        return "<";
    case CMP_LE:
        return "<=";
    case CMP_GT:
        return ">";
    default:
        return ">=";
    }
}

static void check_expr(Node *node);

/* 比較1つの型を決める（左右は変換せず、比べるときの型 cmp_ty だけを記録する） */
static void check_cmp(Node *cmp)
{
    Type l;
    Type r;
    CmpKind kind;

    if(cmp->lhs->kind==ND_NONE){check_expr(cmp->rhs);check_expected(cmp->lhs,cmp->rhs->ty);}
    else if (enum_unbound_name(cmp->lhs) && !enum_unbound_name(cmp->rhs)) {
        check_expr(cmp->rhs);check_expected(cmp->lhs,cmp->rhs->ty);
    } else if ((cmp->lhs->kind == ND_ARRAY_LITERAL || cmp->lhs->kind == ND_MODEL_INIT) && cmp->rhs->kind != ND_ARRAY_LITERAL && cmp->rhs->kind != ND_MODEL_INIT) {
        check_expr(cmp->rhs);
        check_expected(cmp->lhs, cmp->rhs->ty);
    } else {
        check_expr(cmp->lhs);
        check_expected(cmp->rhs, cmp->lhs->ty);
    }
    if(type_is_enum(cmp->lhs->ty)&&type_is_integer(cmp->rhs->ty))cmp->rhs=coerce(cmp->rhs,cmp->lhs->ty,cmp->rhs->tok,QMSG_0161);
    if(type_is_enum(cmp->rhs->ty)&&type_is_integer(cmp->lhs->ty))cmp->lhs=coerce(cmp->lhs,cmp->rhs->ty,cmp->lhs->tok,QMSG_0161);
    if(error_common_code(cmp->lhs->ty)&&error_code_domain(cmp->rhs->ty)>=0)
        cmp->rhs=new_cast(cmp->rhs,cmp->lhs->ty);
    else if(error_common_code(cmp->rhs->ty)&&error_code_domain(cmp->lhs->ty)>=0)
        cmp->lhs=new_cast(cmp->lhs,cmp->rhs->ty);
    l = cmp->lhs->ty;
    r = cmp->rhs->ty;
    kind = (CmpKind)cmp->val;
    cmp->ty = TY_BOOL;
    if (type_is_set(l) || type_is_set(r)) {
        if (l != r) error_tok(cmp->tok, QMSG_1025, type_name(l), type_name(r));
        if (kind != CMP_EQ && kind != CMP_NE) error_tok(cmp->tok, QMSG_1026);
        cmp->cmp_ty = l;
        return;
    }
    if (contains_hash_collection(l, 0) || contains_hash_collection(r, 0)) error_tok(cmp->tok, QMSG_1017);
    if(type_is_function(l)||type_is_function(r)){if(l!=r||(kind!=CMP_EQ&&kind!=CMP_NE))error_tok(cmp->tok,QMSG_0902,type_name(l));cmp->cmp_ty=l;return;}
    if(type_is_enum(l)||type_is_enum(r)){if(l!=r||(kind!=CMP_EQ&&kind!=CMP_NE))error_tok(cmp->tok,QMSG_0163);cmp->cmp_ty=l;return;}
    if (type_is_model(l) || type_is_model(r)) {
        if (l != r || (kind != CMP_EQ && kind != CMP_NE)) error_tok(cmp->tok, QMSG_0457);
        cmp->cmp_ty = l; return;
    }
    if (type_is_array(l) || type_is_array(r)) {
        if (l != r || (kind != CMP_EQ && kind != CMP_NE)) {
            error_tok(cmp->tok, QMSG_0770);
        }
        cmp->cmp_ty = l;
        return;
    }

    if ((type_is_complex(l) || type_is_complex(r)) && is_number(l) && is_number(r)) {
        if (kind != CMP_EQ && kind != CMP_NE) error_tok(cmp->tok, QMSG_0735);
        cmp->cmp_ty = binary_type(cmp->lhs, cmp->rhs); return;
    }
    if (is_numeric(l) && is_numeric(r)) {
        cmp->cmp_ty = binary_type(cmp->lhs, cmp->rhs);
        return;
    }
    if (l == TY_ADDR && r == TY_ADDR) {
        if (kind != CMP_EQ && kind != CMP_NE) {
            error_tok(cmp->tok, QMSG_0602, cmp_name(kind));
        }
        if (cmp->lhs->cmp_ty != TY_NONE && cmp->rhs->cmp_ty != TY_NONE && cmp->lhs->cmp_ty != cmp->rhs->cmp_ty) {
            error_tok(cmp->tok, QMSG_0033,
                     type_name(cmp->lhs->cmp_ty), type_name(cmp->rhs->cmp_ty));
        }
        cmp->cmp_ty = TY_ADDR;
        return;
    }
    if ((l == r && (l == TY_BOOL || l == TY_HWND || l == TY_FILE || l == TY_VOID)) || (type_is_text(l) && type_is_text(r))) {
        if (kind != CMP_EQ && kind != CMP_NE) {
            error_tok(cmp->tok, QMSG_0042,
                     type_name(l), cmp_name(kind));
        }
        cmp->cmp_ty = type_is_text(l) ? TY_STR : l;
        return;
    }
    error_tok(cmp->tok, QMSG_0018, type_name(l), type_name(r));
}

static void require_bool(Node *node, const char *what)
{
    if (node->ty != TY_BOOL) {
        error_tok(node->tok, QMSG_0061,
                 what, type_name(node->ty));
    }
}

#include "../features/interfaces/interfaces_type.inc"
#include "readonly_type.inc"
#include "../features/arrays/arrays_type.inc"
#include "../features/maps/map_type.inc"
static int check_random_method(Node *node);
static int check_table_method(Node *node);
#include "../features/text/text_type.inc"
static void prepare_model_builder(Ast *,Model *);
static void finish_model_builder(Model *);
#include "../features/json/json_type.inc"
#include "../features/sqlite/type.inc"
#include "../features/models/models_type.inc"
#include "initialization_type.inc"
#include "../features/tagged-values/tagged_type.inc"
#include "../features/numeric/integer_bases_type.inc"
#include "../features/numeric/complex_type.inc"

static long long round_integer(Node *node, long long x, long long digits, Builtin mode);
static void check_pow_domain(Node *node);

#include "builtin_options.inc"
#include "../features/tabular/table_runtime.h"
#include "../features/file-io/file_bulk_type.inc"
#include "../features/file-io/file_mutation_type.inc"
#include "../features/tabular/table_type.inc"
#include "../features/filesystem/path_info_type.inc"

static void check_file_builtin(Node *node)
{
    Builtin b = (Builtin)node->val;
    Node *first = node->lhs;
    Node *second = first != NULL ? first->next : NULL;
    int expected = b == BI_FILE_READ_LINE || b == BI_FILE_WRITE || b == BI_FILE_READ_BYTES || b == BI_FILE_WRITE_BYTES ? 2 : 1;
    allow_void = 0;
    if(builtin_table_operation(b)){check_table_builtin(node);return;}
    if(b==BI_PATH_INFO){check_path_info_builtin(node);return;}
    if(b>=BI_FILE_REMOVE&&b<=BI_FILE_MOVE){check_file_mutation_builtin(node);return;}
    if(file_bulk_builtin(b)){check_file_bulk_builtin(node);return;}
    if(b==BI_FILE_TRY_OPEN){check_try_open(node);return;}
    if(b>=BI_FILE_TELL){
        Node *offset=second,*origin=offset?offset->next:NULL;
        if((b==BI_FILE_SEEK&&(node->nargs<2||node->nargs>3))||(b!=BI_FILE_SEEK&&node->nargs!=1))error_tok(node->tok,QMSG_0273,builtin_name(b));
        check_expr(first);if(first->ty!=TY_FILE)error_tok(first->tok,QMSG_0184);
        if(b==BI_FILE_SEEK){Type e=standard_type(cur_ast,"io.file","SeekOrigin");
            if(readonly_place(first))error_tok(first->tok,QMSG_0321);
            check_expected(offset,TY_I64);if(!type_is_integer(offset->ty))error_tok(offset->tok,QMSG_0330);offset=coerce(offset,TY_I64,offset->tok,QMSG_0852);first->next=offset;
            if(!origin){origin=calloc(1,sizeof(*origin));if(!origin)fatal(QMSG_0090);origin->kind=ND_NUM;origin->ty=e;origin->tok=node->tok;offset->next=origin;node->nargs=3;}
            check_expected(origin,e);origin=coerce(origin,e,origin->tok,"SeekOrigin");offset->next=origin;
            if(is_const_expr(origin)&&eval_const(origin).i==0&&is_const_expr(offset)&&eval_const(offset).i<0)error_tok(offset->tok,QMSG_0103);
        }
        node->ty=b==BI_FILE_MODIFIED_AT?TY_QUAD:TY_I64;return;
    }
    if (node->nargs != expected && !(b == BI_FILE_OPEN && node->nargs == 2))
        error_tok(node->tok, QMSG_0272, builtin_name(b), node->nargs);
    if ((b == BI_FILE_READ_BYTES || b == BI_FILE_WRITE_BYTES) && first->kind == ND_REFARG)
        error_tok(first->tok, QMSG_0404);
    check_expr(first);
    if (b == BI_FILE_OPEN || b == BI_FILE_EXISTS) {
        if (!type_is_text(first->ty)) error_tok(first->tok, QMSG_0410);
    } else {
        if (first->ty != TY_FILE) error_tok(first->tok, QMSG_0271, builtin_name(b));
        if (b != BI_FILE_IS_OPEN && readonly_place(first) && place_root(first)->var->is_readonly)
            error_tok(first->tok, QMSG_0317, builtin_name(b));
    }
    if (b == BI_FILE_OPEN) {
        if (second == NULL) {
            second = calloc(1, sizeof(*second));
            if (!second) fatal(QMSG_0692);
            second->kind = ND_STRLIT; second->ty = TY_STR; second->tok = node->tok;
            second->str = "r"; second->str_len = 1; first->next = second; node->nargs = 2;
        }
        check_expr(second);
        if (!type_is_text(second->ty)) error_tok(second->tok, QMSG_0412);
        if (is_const_expr(second)) {
            Value mode = eval_const(second);
            if ((mode.len != 1 && (mode.len != 2 || mode.s[1] != 'b')) || (mode.s[0] != 'r' && mode.s[0] != 'w' && mode.s[0] != 'a'))
                error_tok(second->tok, QMSG_0411);
        }
        node->ty = TY_FILE;
    } else if (b == BI_FILE_READ_BYTES || b == BI_FILE_WRITE_BYTES) {
        if (second->kind == ND_REFARG) error_tok(second->tok, QMSG_0404);
        if (b == BI_FILE_READ_BYTES) {
            check_expected(second, TY_I64);
            if (!type_is_integer(second->ty)) error_tok(second->tok, QMSG_0315);
            second = coerce(second, TY_I64, second->tok, QMSG_0313); first->next = second;
            if (is_const_expr(second) && eval_const(second).i < 0) error_tok(second->tok, QMSG_0314);
            node->ty = array_type(TY_U8);
        } else {
            check_expected(second, array_type(TY_U8));
            if (second->ty != array_type(TY_U8)) error_tok(second->tok, QMSG_0373);
            node->ty = TY_I64;
        }
    } else if (b == BI_FILE_READ_LINE) {
        Var target = {0};
        target.ty = TY_STR;
        if (second->kind != ND_REFARG) error_tok(second->tok, QMSG_0316);
        check_ref_arg(second, &target, 2);
        node->ty = TY_BOOL;
    } else if (b == BI_FILE_WRITE) {
        if (second->kind == ND_FORMAT) {
            Node *part;
            check_print_parts(second->lhs);
            for (part = second->lhs; part; part = part->next)
                if (part->kind != ND_STR && !is_number(part->ty) && !type_is_enum(part->ty) && part->ty != TY_BOOL && part->ty != TY_VOID && !type_is_text(part->ty))
                    error_tok(part->tok, QMSG_0372);
        }
        else {
            check_expr(second);
            if (!is_number(second->ty) && !type_is_enum(second->ty) && second->ty != TY_BOOL && second->ty != TY_VOID && !type_is_text(second->ty))
                error_tok(second->tok, QMSG_0370);
        }
        node->ty = TY_I64;
    } else if (b == BI_FILE_CLOSE) {
        node->ty = TY_VOID;
    } else node->ty = b == BI_FILE_READ ? TY_STR : TY_BOOL;
}

/* int(x) に渡せる値か（NaN でなく、int の範囲に収まる） */
/*
 * 組み込み関数の引数の数と型を確かめ、戻り値の型を決める
 *   math.sqrt(x)                 x は数値。int は double に変換する。戻り値は x の型
 *   math.abs(x)                  x は数値。戻り値は x の型
 *   math.round・ceil・floor(x, 桁数?)  x は数値、桁数は int。戻り値は x の型
 *   int(x)・float(x)・double(x)  x は数値
 */
static void check_sampling(Node*);
#include "range_type.inc"
#include "../features/random/random_type.inc"
#include "../features/filesystem/directory_type.inc"
#include "../modules/library_type.inc"
#include "../features/time/time_type.inc"

#include "standard_calls.inc"

static int compare_values(Value l, Value r, CmpKind kind);
#include "../features/numeric/math_type.inc"
#include "../features/network/socket_type.inc"
#include "../features/network/network_type.inc"
#include "../features/numeric/math_sampling_type.inc"

/* A comparison chain normally short circuits. Clamp evaluates all three
 * operands once, left to right, including the shared middle expression. */
static void check_clamp(Node *node)
{
    Node *args[3];
    unsigned char *slot = node->clamp_slots;
    if (node->nargs == 1 && node->lhs->kind == ND_CHAIN)
        error_tok(node->tok, Q37("BOUNDS", "Use math.clamp(value, low, high)", "math.clamp(値, 下限, 上限) と記述してください"));
    if (node->nargs == 3) {
        args[0] = node->lhs;
        args[1] = args[0]->next;
        args[2] = args[1]->next;
        for (int i = 0; i < 3; i++) slot[i] = i;
    } else error_tok(node->tok, QMSG_1099);
    for (int i = 0; i < 3; i++) {
        args[i]->next = NULL;
        check_expr(args[i]);
        if (!is_numeric(i==slot[CLAMP_VALUE]?array_base(args[i]->ty):args[i]->ty)) error_tok(args[i]->tok, QMSG_1100);
    }
    node->ty = args[slot[CLAMP_VALUE]]->ty;
    for (int i = 0; i < 3; i++) {
        if(i!=slot[CLAMP_VALUE])args[i] = coerce(args[i], array_base(node->ty), args[i]->tok, "math.clamp");
        if (type_is_real(node->ty) && is_const_expr(args[i])) {
            Value v = eval_const(args[i]);
            if (type_is_wide(v.ty) ? !wide_finite(v) : !isfinite(v.d))
                error_tok(args[i]->tok, QMSG_1102);
        }
    }
    Node *lo = args[slot[CLAMP_LOW]], *hi = args[slot[CLAMP_HIGH]];
    if (is_const_expr(lo) && is_const_expr(hi) && compare_values(eval_const(lo), eval_const(hi), CMP_GT))
        error_tok(lo->tok, QMSG_1101);
    if(type_is_array(node->ty)){
        node->val=BI_MATH_SIGN;node->numeric_operation=NM_ECLAMP;
        for(int j=0;j<3;j++)node->numeric_slots[slot[j]]=j;
    }
    node->lhs = args[0];
    args[0]->next = args[1];
    args[1]->next = args[2];
    node->nargs = 3;
}

#include "../features/plot/plot_runtime.h"
#include "../features/plot/plot_type.inc"
static void check_desktop(Node *node);
static void check_builtin(Node *node)
{
    Builtin b;
    Node *x;
    Node *digits;
    int min_args;
    int max_args;
    Value v;

    b = (Builtin)node->val;
    if (b != BI_MATH_ARANGE) reject_range_update(node);
    if(b>=BI_PLOT_LINE&&b<BI_GUI_OPEN){check_plot(node);return;}
    if (b > BI_GUI_OPEN && b < BI_FILE_OPEN) { check_desktop(node); return; }
    if (b == BI_GUI_OPEN) error_tok(node->tok, QMSG_1059);
    if (b == BI_IO_PRINT) {
        allow_void = 0;
        lower_print_call(node);
        check_print(node);
        node->ty = TY_VOID;
        return;
    }
    if (b == BI_IO_INPUT) {
        allow_void = 0;
        lower_input_call(node);
        check_input(node);
        return;
    }
    if (builtin_network(b)) { check_network(node); return; }
    if (numeric_builtin(b)) { check_numeric(node); return; }
    if(builtin_is_random(b)&&random_operation(b)>=6){check_sampling(node);return;}
    check_builtin_arguments(node, b);
    if (b == BI_CLAMP) { check_clamp(node); return; }
    if(builtin_is_file_async(b)){
        Node probe=*node;
        if(!cur_func||!cur_func->is_async)error_tok(node->tok,QMSG_0861);
        check_file_bulk_builtin(&probe);node->lhs=probe.lhs;node->nargs=probe.nargs;
        restore_builtin_option_order(node);
        node->ty=task_type(probe.ty);return;
    }
    if(b==BI_TASK_GROUP){
        if(!allow_group_factory || !cur_func || !cur_func->is_async || node->nargs)
            error_tok(node->tok,QMSG_0882);
        node->ty=TY_GROUP;return;
    }
    if(b==BI_TASK_ALL || b==BI_TASK_FIRST || b==BI_TASK_TIMEOUT){
        Node *a=node->lhs;Type result;int count=0;
        if(!cur_func || !cur_func->is_async)error_tok(node->tok,QMSG_0861);
        if(b==BI_TASK_TIMEOUT && node->nargs!=2)error_tok(node->tok,QMSG_0883);
        if(!a || (a->kind==ND_ARRAY_LITERAL && !a->nargs))
            error_tok(node->tok,Q37("TASK-ARGS", "Pass one or more tasks with the same result type, or one 1D task array", "同じ完了型のタスクを1件以上、または1次元のタスク配列を1つ指定してください"));
        check_expr(a);
        if(b==BI_TASK_TIMEOUT){
            Node probe=*node;Node *seconds=a->next;Node *next=seconds->next;
            if(!type_is_task(a->ty))error_tok(a->tok,QMSG_0884);
            probe.val=BI_TIME_SLEEP;probe.lhs=seconds;probe.nargs=1;seconds->next=NULL;
            check_time_builtin(&probe);probe.lhs->next=next;a->next=probe.lhs;
            if(is_const_expr(probe.lhs)){
                WideBits seconds=value_bits(eval_const(probe.lhs));
                if(!(seconds.lo || (seconds.hi<<1)) || (seconds.hi>>48)==0x7fff)
                    error_tok(probe.lhs->tok, Q37("TASK-ARGS", "Timeout must be finite and positive", "制限時間は正の有限値で指定してください"));
            }
            node->ty=a->ty;return;
        }
        if(node->nargs==1 && type_is_array(a->ty) && type_is_task(array_element(a->ty))){
            node->random_flags=1;result=task_result(array_element(a->ty));
        }else{
            result=TY_NONE;
            for(;a;a=a->next){check_expr(a);if(!type_is_task(a->ty))error_tok(a->tok,Q37("TASK-ARGS", "Pass one or more tasks with the same result type, or one 1D task array", "同じ完了型のタスクを1件以上、または1次元のタスク配列を1つ指定してください"));
                if(count && task_result(a->ty)!=result)error_tok(a->tok,Q37("TASK-ARGS", "Pass one or more tasks with the same result type, or one 1D task array", "同じ完了型のタスクを1件以上、または1次元のタスク配列を1つ指定してください"));
                result=task_result(a->ty);count++;}
        }
        node->ty=task_type(b==BI_TASK_FIRST?result:array_type(result));return;
    }
    if (b==BI_TASK_YIELD || b==BI_TIME_SLEEP_ASYNC) {
        if (!cur_func || !cur_func->is_async) error_tok(node->tok,QMSG_0861);
        if (node->nargs != (b==BI_TASK_YIELD?0:1)) error_tok(node->tok,QMSG_0862);
        if (b==BI_TIME_SLEEP_ASYNC) {
            Node probe=*node; probe.val=BI_TIME_SLEEP;
            check_time_builtin(&probe); node->lhs=probe.lhs;
        }
        node->ty=task_type(TY_VOID); return;
    }
    if(node->lhs&&(b==BI_INT||b==BI_STR)){
        check_expr(node->lhs);
        if(type_is_enum(node->lhs->ty)){
            if(node->nargs!=1)error_tok(node->tok,QMSG_0156);
            if(node->lhs->arg_name)error_tok(node->lhs->arg_name,QMSG_0140);
            if(b==BI_INT&&error_common_code(node->lhs->ty))
                error_tok(node->tok,QMSG_0853);
            node->kind=ND_CAST;node->ty=b==BI_STR?TY_STR:node->cmp_ty?node->cmp_ty:TY_INT;
            if(is_const_expr(node))(void)eval_const(node);
            return;
        }
    }
    if(builtin_is_random(b)){check_random_builtin(node);return;}
    if(builtin_is_directory(b)){check_directory_builtin(node);restore_builtin_option_order(node);return;}
    if(builtin_is_time(b)){check_time_builtin(node);return;}
    if (b>=BI_LIB_SIZE && b<BI_FILE_OPEN) { check_library_builtin(node); return; }
    if (b >= BI_FILE_OPEN) { check_file_builtin(node); restore_builtin_option_order(node); return; }
    if (b == BI_COMPLEX) {
        check_complex_constructor(node);
        if (is_const_expr(node)) (void)eval_const(node);
        return;
    }
    if ((b==BI_HALF || b==BI_QUAD) && node->lhs) check_expected(node->lhs,b==BI_HALF?TY_HALF:TY_QUAD);
    if (b == BI_INT && node->lhs && integer_unsigned(node->cmp_ty)) check_expected(node->lhs, node->cmp_ty);
    if ((b == BI_INT || b == BI_STR) && check_integer_conversion(node)) return;
    min_args = 1;
    max_args = (b == BI_ROUND || b == BI_CEIL || b == BI_FLOOR) ? 2 : 1;
    if (node->nargs < min_args || node->nargs > max_args) {
        if (max_args == 2) {
            error_tok(node->tok, QMSG_0035,
                     builtin_name(b), node->nargs);
        }
        error_tok(node->tok, QMSG_0036, builtin_name(b), node->nargs);
    }
    x = node->lhs;
    if (x->arg_name) error_tok(x->arg_name, QMSG_0607);
    digits = x->next;
    check_expr(x);
    if ((b==BI_HALF || b==BI_QUAD) && type_is_text(x->ty)) { node->ty=b==BI_HALF?TY_HALF:TY_QUAD;if(is_const_expr(x))(void)wide_read_value(node,eval_const(x),node->ty,0);return; }
    if(b==BI_STR&&type_is_wide(x->ty)&&type_is_real(x->ty)){node->kind=ND_INT_FORMAT;node->ty=TY_STR;x->option_index=0;return;}
    if(b==BI_STR&&x->ty==TY_VOID){node->ty=TY_STR;return;}
    if (b == BI_CHAR || b == BI_STR) {
        if (!type_is_text(x->ty)) {
            error_tok(x->tok, QMSG_0052, builtin_name(b));
        }
        node->ty = b == BI_CHAR ? TY_CHAR : TY_STR;
        if (b == BI_CHAR && is_const_expr(x)) {
            (void)eval_const(node);
        }
        return;
    }
    if ((b==BI_SQRT||b==BI_ABS)&&check_elementwise(node,b==BI_SQRT?NM_ESQRT:NM_EABS))return;
    if (b == BI_SQRT && type_is_complex(x->ty)) { node->ty = x->ty; return; }
    if (b == BI_ABS && type_is_complex(x->ty)) { node->ty = complex_component(x->ty); return; }
    if (!is_numeric(x->ty)) {
        error_tok(x->tok, QMSG_0029,
                 builtin_name(b), type_name(x->ty));
    }
    if (digits != NULL) {
        check_expr(digits);
        if (!type_is_integer(digits->ty)) {
            error_tok(digits->tok, QMSG_0039,
                     builtin_name(b), type_name(digits->ty));
        }
    }

    if (digits != NULL) { x->next = digits = new_cast(digits, TY_I64); }
    switch (b) {
    case BI_SQRT:
        if (type_is_integer(x->ty)) {
            node->lhs = new_cast(x, type_is_wide(x->ty)?TY_QUAD:TY_DOUBLE);
        }
        node->ty = node->lhs->ty;
        return;
    case BI_INT:
        node->ty = node->cmp_ty ? node->cmp_ty : TY_INT;
        /* 値がコンパイル時に分かるなら、範囲外や NaN はここでエラーにする */
        if (is_const_expr(x)) {
            v = eval_const(x);
            if ((type_is_wide(x->ty)||type_is_wide(node->ty)) ? !wide_fits(v,node->ty) : type_is_integer(x->ty) ? !integer_fits(v.i, x->ty, node->ty) : !real_fits_integer(v.d, node->ty)) {
                error_tok(node->tok, QMSG_0243);
            }
        }
        return;
    case BI_HALF: case BI_QUAD:
        node->ty=b==BI_HALF?TY_HALF:TY_QUAD; return;
    case BI_FLOAT:
        node->ty = TY_FLOAT;
        return;
    case BI_DOUBLE:
        node->ty = TY_DOUBLE;
        return;
    case BI_ROUND:
    case BI_CEIL:
    case BI_FLOOR:
        node->ty = x->ty;
        if (type_is_integer(x->ty) && !type_is_wide(x->ty) && is_const_expr(x) &&
            (digits == NULL || is_const_expr(digits))) {
            v = eval_const(x);
            round_integer(node, v.i, digits != NULL ? eval_const(digits).i : 0, b);
        }
        return;
    default:
        node->ty = x->ty;
        return;
    }
}

/*
 * input の型検査
 *   値の形            プロンプトはスカラー値。結果は str で、代入先があればその型で読む（coerce）
 *   直接・形式指定    入力先は変更可能なスカラー変数または要素。結果は bool
 */
static void check_input(Node *node)
{
    InputField *f;
    if (!node->input_pattern) {
        if (node->lhs != NULL) {
            Type ty;
            check_expr(node->lhs);
            ty = node->lhs->ty;
            if (!is_number(ty) && !type_is_enum(ty) && ty != TY_BOOL && ty != TY_VOID && !type_is_text(ty))
                error_tok(node->lhs->tok, QMSG_0237);
        }
        node->ty = TY_STR;
        return;
    }
    for (f = node->fields; f != NULL; f = f->next) {
        Type ty;
        check_expr(f->var);
        check_place(f->var);
        ty = f->var->ty;
        if(error_common_code(ty))error_tok(f->var->tok,QMSG_0857);
        if (f->base && !type_is_integer(ty)) error_tok(f->var->tok, QMSG_0597);
        if (!is_number(ty) && !type_is_enum(ty) && ty != TY_BOOL && ty != TY_VOID && !type_is_text(ty))
            error_tok(f->var->tok, QMSG_0024, type_name(ty));
        /* 文字列内の1文字への入力も1スカラー値に制限する。 */
        f->temp->ty = f->var->kind == ND_INDEX && type_is_text(f->var->lhs->ty) ? TY_CHAR : ty;
    }
    node->ty = TY_BOOL;
}

/*
 * ref の変数 v に、場所の式 e を入れてよいか確かめる（初期値・p.addr = e・ref の引数）
 *   e は x.addr か none（ほかの ref の変数 q の q.addr も可）。指す先の型は v の型と同じ。
 *   指す先の変数は、v と同じか外側のブロックで宣言されていること（v より先に消えないため）。
 */
static void check_ref_target(Var *v, Node *e, const char *what)
{
    Var *target;

    check_expr(e);
    if (e->ty != TY_ADDR) {
        error_tok(e->tok, QMSG_0065,
                 what, type_name(e->ty));
    }
    if (e->kind == ND_NONE) {
        return;
    }
    if (e->cmp_ty != v->ty) {
        error_tok(e->tok, QMSG_0062,
                 what, type_name(v->ty), type_name(v->ty), type_name(e->cmp_ty));
    }
    if (e->kind == ND_ADDR) {
        target = e->lhs->var;
        check_ref_limits(v, target, e->tok);
        if (target->depth > v->depth) {
            error_tok(e->tok, QMSG_0066,
                     what, target->name_len, target->name);
        }
    }
}

/* ref の引数に渡す変数を確かめる（ND_REFARG の lhs） */
static void check_ref_arg(Node *arg, Var *param, int index)
{
    Var *v;
    Node *root;
    int rank = 0;
    Node *saved_interface_use = allowed_interface_use;
    allowed_interface_use = arg->lhs;
    if (arg->explicit_ref && param->is_readonly) error_tok(arg->tok, Q37("MODE", "Pass a read-only argument with view", "読み取り専用の引数には view を使用してください"));
    if (arg->arg_view && !param->is_readonly) error_tok(arg->tok, QMSG_0921);
    check_expr(arg->lhs);
    v = param->is_readonly ? check_read_place(arg->lhs) : check_place(arg->lhs);
    root = arg->lhs;
    while (root->kind == ND_INDEX) {
        if (!type_is_array(root->lhs->ty) && !type_is_model(root->lhs->ty))
            error_tok(root->tok, QMSG_0691);
        rank++;
        root = root->lhs;
    }
    if (v->is_loop) error_tok(arg->tok, QMSG_0015, index);
    if (type_is_interface(param->ty)) {
        if (!implements_type(arg->lhs->ty, param->ty))
            error_tok(arg->tok, QMSG_0044, type_name(arg->lhs->ty), type_name(param->ty));
    } else if (arg->lhs->ty != param->ty)
        error_tok(arg->tok, QMSG_0016,
                  index, type_name(param->ty), type_name(arg->lhs->ty));
    if (rank == 0) check_ref_limits(param, v, arg->tok);
    if (param->is_readonly && v->is_const) materialize_const_ref(arg, v);
    arg->ty = TY_ADDR;
    arg->cmp_ty = arg->lhs->ty;
    allowed_interface_use = saved_interface_use;
}

#include "../features/functions/function_values_type.inc"
#include "../features/arrays/collection_queries_type.inc"

/* 関数呼び出し：呼び出し先を探し、引数の数と型を確かめて、引数を引数の型に変換する */
static void check_call(Node *node)
{
    Function *fn;
    Var *param;
    Node head;
    Node *cur;
    Node *arg;
    Node *next;
    int allow;
    char what[64];
    int i;

    allow = allow_void;
    allow_void = 0;
    if(node->kind==ND_CALL&&node->var){
        if(node->var->is_const&&node->var->ty==TY_NONE)ensure_const(node->var);
        if (type_is_function(node->var->ty)) {
            reject_range_update(node);
            Node *callee=calloc(1,sizeof(*callee));if(!callee)fatal(QMSG_0437);
            callee->kind=ND_VAR;callee->var=node->var;callee->tok=node->tok;
            node->kind=ND_INVOKE;node->rhs=callee;allow_void=allow;check_invoke(node);return;
        }
        if (node->fallback_builtin) error_tok(node->tok, QMSG_0901);
    }
    if (!node->func && node->name && !strcmp(node->name,"lib.length") && node->nargs==1) {
        check_expr(node->lhs);
        if (is_numeric(node->lhs->ty))
            error_tok(node->tok,Q39("LENGTH","Use math.digits(number)","数値には math.digits を使用してください"));
        error_tok(node->tok,Q39("LENGTH","Use the .length property","要素数は .length で取得してください"));
    }
    if (!node->func) resolve_module_name(node);
    if (node->kind != ND_BUILTIN) reject_range_update(node);
    if(node->kind==ND_INVOKE&&!node->func){allow_void=allow;check_invoke(node);return;}
    if (node->kind != ND_BUILTIN && node->kind != ND_MODEL_METHOD) reject_named_arguments(node->lhs);
    if(node->kind==ND_ENUM_CONVERT){check_enum_conversion(node);return;}
    if (node->kind == ND_MODEL_METHOD) {
        allow_void = allow; check_model_method(node); allow_void = 0; return;
    }
    if (node->kind == ND_MODEL_INIT) { check_model_init(node, node->cmp_ty); return; }
    if (node->kind == ND_BUILTIN) {
        allow_void = allow;
        check_builtin(node);
        allow_void = 0;
        return;
    }
    fn = node->func;
    if (node->nargs != fn->param_count) {
        error_tok(node->tok, QMSG_0779,
                 fn->name_len, fn->name, fn->param_count, node->nargs);
    }
    if(node->kind==ND_CALL)check_collection_query(node,fn);
    if (fn->is_generic) fn = node->func = specialize_generic_call(node);
    if (fn->infer_return || (fn->generic_origin && fn->check_state != 1)) ensure_function(fn, node->tok);

    memset(&head, 0, sizeof(head));
    cur = &head;
    param = fn->params;
    i = 1;
    for (arg = node->lhs; arg != NULL; arg = next) {
        next = arg->next;
        arg->next = NULL;
        if (arg->arg_view && (!param->is_ref || !param->is_readonly)) error_tok(arg->tok, QMSG_0921);
        if (param->is_ref) {
            if (arg->kind != ND_REFARG) {
                error_tok(arg->tok, QMSG_0013, i);
            }
            check_ref_arg(arg, param, i);
            cur = cur->next = arg;
        } else {
            if (arg->kind == ND_REFARG) {
                error_tok(arg->tok, QMSG_0014, i);
            }
            check_expected(arg, param->ty);
            check_value_transfer(arg);
            snprintf(what, sizeof(what), QMSG_0012, i);
            cur = cur->next = coerce(arg, param->ty, arg->tok, what);
            if (type_is_model(param->ty)) {
                Node *converted = copy_model(cur); Node *before = &head;
                while (before->next != cur) before = before->next;
                before->next = converted; cur = converted;
            }
            if (type_is_array(param->ty)) {
                Node *converted = copy_array(cur, param->dims, 0);
                /* cur の直前を探索し、変換ノードを引数リストへ入れる。 */
                Node *before = &head;
                while (before->next != cur) before = before->next;
                before->next = converted;
                cur = converted;
            }
        }
        if (param->is_ref && type_is_array(param->ty)) cur->dims = param->dims;
        param = param->next;
        i++;
    }
    node->lhs = head.next;
    /* ref は変数の別名。同じ場所を複数の引数に渡しても、通常の実行順で読み書きする。 */
    node->func = fn;
    if (fn->is_async && (!cur_func || !cur_func->is_async))
        error_tok(node->tok,QMSG_0861);
    node->ty = fn->is_async ? task_type(fn->ret) : fn->ret;

}

#include "../features/gui/gui_type.inc"

static void check_expr(Node *node)
{
    Type ty;
    Node *cmp;

    if (node->kind == ND_VAR && !node->var && node->tok->len == 1 && node->tok->loc[0] == '_')
        error_tok(node->tok, Q37("DISCARD", "_ is a discarded binding and has no value", "_ は値として参照できません"));
    if(node->kind==ND_VAR&&node->var&&node->var->ty==TY_FIGURE)plot_bad(node);
    if(node->kind==ND_MODEL_METHOD&&node->lhs->kind==ND_VAR&&node->lhs->var&&node->lhs->var->ty==TY_CANVAS&&!strcmp(node->name,"plot")){
        Node *fig=node->rhs;
        if(!fig||fig->arg_name||fig->kind!=ND_VAR||!fig->var||fig->var->ty!=TY_FIGURE)plot_bad(node);
        node->var=fig->var;node->lhs=fig->next;node->rhs=NULL;
        node->kind=ND_BUILTIN;node->val=BI_PLOT_CANVAS;check_plot(node);return;
    }
    if(node->kind==ND_MODEL_METHOD&&node->lhs->kind==ND_VAR&&node->lhs->var&&node->lhs->var->ty==TY_FIGURE){
        int op=BI_PLOT_LINE;
        while(op<BI_GUI_OPEN&&strcmp(node->name,builtin_name(op)))op++;
        if(op==BI_GUI_OPEN||op==BI_PLOT_FIGURE)plot_bad(node);
        node->var=node->lhs->var;node->lhs=node->rhs;node->rhs=NULL;
        node->kind=ND_BUILTIN;node->val=op;check_plot(node);return;
    }
    if(node->kind==ND_VAR && node->var && net_owned(node->var->ty))
        error_tok(node->tok,QMSG_1122);
    if (node->kind==ND_VAR && node->var && is_widget(node->var->ty))
        error_tok_with_note(node->tok,node->var->tok,diagnostic_japanese?"部品の宣言位置":"Control declared here",
            Q38("OWNER","A control cannot be copied or captured","部品はコピーまたは取り込みできません"));
    if (node->kind == ND_VAR && node->var && node->var->ty == TY_IMAGE)
        error_tok(node->tok, QMSG_1078);
    if (node->kind == ND_VAR && node->var && node->var->ty == TY_CANVAS)
        error_tok(node->tok, QMSG_1071);
    if (node->kind == ND_VAR && node->var && node->var->ty == TY_WINDOW)
        error_tok(node->tok, QMSG_1060);
    if (node->kind == ND_VAR && node->var && type_is_interface(node->var->ty) &&
        (allowed_interface_use != node))
        error_tok(node->tok, QMSG_0269);

    /* 比較の連鎖では同じ式を2つの比較から参照するので、確認済みなら何もしない */
    if (node->ty != TY_NONE) {
        return;
    }

    if(node->kind==ND_VAR&&!node->var&&enum_initial_owner)enum_context_name(node,enum_initial_owner->ty);
    if (node->kind == ND_VAR && node->var == NULL) {
        resolve_module_name(node);
        if (node->kind==ND_COMPLEX && node->tok->len==1 && *node->tok->loc=='i' && !implicit_unit_use)
            implicit_unit_use=node->tok;
    }
    switch (node->kind) {
    case ND_GUI: check_gui(node); return;
    case ND_AWAIT:
        if (!cur_func || !cur_func->is_async) error_tok(node->tok,QMSG_0863);
        node->lhs->net_direct=1;node->lhs->net_bind=node->net_bind;
        check_expr(node->lhs);
        if (!type_is_task(node->lhs->ty)) {
            if (type_is_task(array_base(node->lhs->ty)))
                error_tok(node->tok, array_rank(node->lhs->ty) == 1 ? QMSG_0927 : QMSG_0928);
            error_tok(node->tok,QMSG_0864);
        }
        node->ty=task_result(node->lhs->ty); return;
    case ND_ENUM_CONVERT:check_enum_conversion(node);return;
    case ND_COMPLEX:
        if (node->ty==TY_NONE) wide_literal_context(node,TY_C128);
        return;
    case ND_UNIT: node->ty=TY_VOID;return;
    case ND_WIDE: return;
    case ND_NUM:
        node->ty = node->val >= INT32_MIN && node->val <= INT32_MAX ? TY_INT : TY_I64;
        return;
    case ND_FNUM:
        node->ty = TY_DOUBLE;
        return;
    case ND_BOOL:
        node->ty = TY_BOOL;
        return;
    case ND_STRLIT:
        node->ty = TY_STR;
        return;
    case ND_INT_PARSE:
    case ND_INT_FORMAT:
        return;
    case ND_MODEL_INIT:
        check_model_init(node, node->cmp_ty);
        return;
    case ND_MODEL_COPY:
        check_expr(node->lhs); node->ty = node->lhs->ty; return;
    case ND_FIELD:
        if (math_type_info(node)) return;
        if (socket_member(node) || check_window_member(node)) return;
        check_expr(node->lhs);
        if (type_is_task(node->lhs->ty)) {
            if (!strcmp(node->name,"done")) {node->kind=ND_TASK_DONE;node->ty=TY_BOOL;return;}
            if (!strcmp(node->name,"state")) {node->kind=ND_TASK_STATE;node->ty=standard_type(cur_ast,"task","State");return;}
            error_tok(node->tok,QMSG_0865);
        }
        if (type_is_complex(node->lhs->ty)) {
            if (!strcmp(node->name, "real")) node->kind = ND_CREAL;
            else if (!strcmp(node->name, "imag")) node->kind = ND_CIMAG;
            else error_tok(node->tok, QMSG_0734);
            node->ty = complex_component(node->lhs->ty); return;
        }
        if (tagged_value_type(node->lhs->ty)) {
            check_tagged_field(node);
            return;
        }
        if (!strcmp(node->name, "value") &&
            !(type_is_model(node->lhs->ty) && find_model_field(type_model(node->lhs->ty), "value"))) {
            error_tok(node->tok,Q39("VALUE","Use the variable directly without .value",
                    ".value を外し、変数を直接使用してください"));
        }
        check_model_field(node); return;
    case ND_MODEL_METHOD:
        reject_range_update(node);
        if (socket_member(node) || check_window_member(node)) return;
        if(node->lhs){
            check_interface_receiver(node->lhs);
            if(type_is_task(node->lhs->ty) || node->lhs->ty==TY_GROUP){
                if(strcmp(node->name,"cancel") || node->nargs)error_tok(node->tok,QMSG_0886);
                node->kind=node->lhs->ty==TY_GROUP?ND_GROUP_CANCEL:ND_TASK_CANCEL;node->ty=TY_BOOL;return;
            }
        }
        check_model_method(node); return;
    case ND_TEXT_METHOD:return;
    case ND_ARRAY_LITERAL:
        check_array_literal(node, TY_NONE);
        return;
    case ND_METHOD:
        { int allow = allow_void; allow_void = 0; check_interface_receiver(node->lhs); allow_void = allow;
          if (type_is_model(node->lhs->ty) || type_is_interface(node->lhs->ty)) { check_model_method(node); return; } }
        check_method(node);
        return;
    case ND_SLICE:
        check_slice(node, TY_NONE);
        return;
    case ND_LENGTH:
    case ND_INDEX:
        check_expr(node->lhs);
        if(node->kind==ND_LENGTH&&(standard_type_named(node->lhs->ty,"net.http","Response")||standard_type_named(node->lhs->ty,"net.http","Request"))){
            json_member(node,HR_LENGTH,TY_I64);return;
        }
        if(node->kind==ND_LENGTH&&standard_type_named(node->lhs->ty,"json","Value")){
            json_member(node,JV_KIND_LENGTH,TY_INT);return;
        }
        if (type_is_hash_collection(node->lhs->ty)) {
            Model *map = type_model(node->lhs->ty);
            if (node->kind == ND_INDEX) {
                if (map->map_value == TY_NONE) error_tok(node->tok, QMSG_1022);
                node->rhs = check_map_argument(node->rhs, map->map_key, QMSG_1018);
                node->kind = ND_MAP_OP;
                node->val = MAP_INDEX;
                node->ty = map->map_value;
            } else node->ty = TY_I64;
            return;
        }
        if (!type_is_text(node->lhs->ty) && !type_is_array(node->lhs->ty)) {
            error_tok(node->tok, QMSG_0710, type_name(node->lhs->ty));
        }
        node->ty = node->kind == ND_LENGTH ? TY_I64 :
            type_is_array(node->lhs->ty) ? array_element(node->lhs->ty) : TY_STR;
        if (node->kind == ND_INDEX) {
            check_expr(node->rhs);
            if (!type_is_integer(node->rhs->ty)) error_tok(node->rhs->tok, QMSG_0712);
            node->rhs = new_cast(node->rhs, TY_I64);
            if (is_const_expr(node->rhs)) {
                long long index = eval_const(node->rhs).i;
                long long maximum = expression_max_length(node->lhs);
                int array = type_is_array(node->lhs->ty);
                if ((!array && index < 0) ||
                    (maximum >= 0 && (index >= maximum || index < -maximum))) {
                    error_tok(node->rhs->tok, QMSG_0060, type_is_array(node->lhs->ty) ? QMSG_0748 : QMSG_0670);
                }
            }
        }
        if (is_const_expr(node)) {
            (void)eval_const(node);
        }
        return;
    case ND_VAR:
        if(node->var->enum_member)ensure_enum_member(node->var->enum_member);
        if (node->var->is_const && node->var->is_inferred && node->var->ty == TY_NONE)
            ensure_const(node->var);
        node->ty = node->var->ty;
        return;
    case ND_LAMBDA:check_lambda(node,TY_NONE);return;
    case ND_FUNCTION_REF:check_function_value(node,TY_NONE);return;
    case ND_INVOKE:reject_range_update(node);check_invoke(node);return;
    case ND_CALL:
        check_call(node);
        return;
    case ND_BUILTIN:
        check_builtin(node);
        return;
    case ND_FORMAT:
        error_tok(node->tok, QMSG_0672);
        return;
    case ND_INPUT:
        check_input(node);
        return;
    case ND_ADDR:
        check_expr(node->lhs);
        if (node->lhs->ty == TY_HWND) error_tok(node->tok, QMSG_1056);
        if(type_is_task(array_base(node->lhs->ty)))error_tok(node->tok,QMSG_0866);
        if (node->lhs->var->is_iteration_ref) error_tok(node->tok, QMSG_0939);
        if (node->lhs->var->is_readonly)
            error_tok(node->tok, QMSG_0319);
        if (node->lhs->var->is_const) {
            error_tok(node->tok, QMSG_0613,
                     node->lhs->var->name_len, node->lhs->var->name);
        }
        node->ty = TY_ADDR;
        node->cmp_ty = node->lhs->var->ty;
        return;
    case ND_NONE:
        if (node->ty == TY_HWND) return;
        node->ty = TY_ADDR;
        node->cmp_ty = TY_NONE;
        return;
    case ND_REFARG:
        error_tok(node->tok, QMSG_0325);
        return;
    case ND_ABS:
        check_expr(node->lhs);
        if(check_elementwise(node,NM_EABS))return;
        if (!is_number(node->lhs->ty)) {
            error_tok(node->tok, QMSG_0727,
                     type_name(node->lhs->ty));
        }
        node->ty = type_is_complex(node->lhs->ty) ? complex_component(node->lhs->ty) : node->lhs->ty;
        return;
    case ND_CAST:
        return;
    case ND_CHAIN:
        for (cmp = node->lhs; cmp != NULL; cmp = cmp->next) {
            check_cmp(cmp);
        }
        node->ty = TY_BOOL;
        return;
    case ND_AND:
    case ND_OR:
    case ND_XOR:
        check_expr(node->lhs); check_expr(node->rhs);
        if (check_set_operation(node)) return;
        if (type_is_integer(node->lhs->ty) || type_is_integer(node->rhs->ty)) {
            const char *op = node->kind==ND_AND?"band":node->kind==ND_OR?"bor":"bxor";
            error_tok(node->tok,Q37("BITS","Use %s with integers. Compare the result as (bits %s mask) == 0",
                                   "整数には %s を使用してください。比較例 (bits %s mask) == 0"),op,op);
        }
        if (node->lhs->ty != TY_BOOL || node->rhs->ty != TY_BOOL) error_tok(node->tok,QMSG_0093);
        node->ty = TY_BOOL;
        return;
    case ND_BIT_AND: case ND_BIT_OR: case ND_BIT_XOR:
        check_expr(node->lhs); check_expr(node->rhs);
        if (!type_is_integer(node->lhs->ty) || !type_is_integer(node->rhs->ty))
            error_tok(node->tok, Q37("BITS", "Bitwise operators require two integers", "ビット演算には整数を2つ指定してください"));
        if (!integer_common(node->lhs->ty,node->rhs->ty) &&
            !(integer_literal(node->rhs) && integer_constant_fits(node->rhs,node->lhs->ty)) &&
            !(integer_literal(node->lhs) && integer_constant_fits(node->lhs,node->rhs->ty)))
            error_tok(node->tok, Q37("BITS-WIDTH", "No common integer width for these operands", "両方の整数を表せる共通の型がありません"));
        ty = binary_type(node->lhs,node->rhs);
        node->lhs = coerce(node->lhs,ty,node->tok,QMSG_0409);
        node->rhs = coerce(node->rhs,ty,node->tok,QMSG_0409);
        node->ty = ty;
        return;
    case ND_BIT_NOT:
        check_expr(node->lhs);
        if (!type_is_integer(node->lhs->ty)) error_tok(node->tok, QMSG_0104);
        node->ty = node->lhs->ty; return;
    case ND_SHL:
    case ND_SHR:
        check_expr(node->lhs); check_expr(node->rhs);
        if (!type_is_integer(node->lhs->ty) || !type_is_integer(node->rhs->ty)) error_tok(node->tok, QMSG_0397);
        node->ty = node->lhs->ty;
        node->rhs = new_cast(node->rhs,TY_I64);
        if (is_const_expr(node->rhs)) {
            long long amount = eval_const(node->rhs).i;
            if ((uint64_t)amount >= (unsigned)integer_width(node->ty)) error_tok(node->tok, QMSG_0398, integer_width(node->ty) - 1);
        }
        return;
    case ND_NOT:
        check_expr(node->lhs);
        if (node->tok->len == 3 && !memcmp(node->tok->loc,"not",3)) {
            if (type_is_integer(node->lhs->ty)) {
                error_tok(node->tok, Q37("BITS", "Use bnot to invert integer bits", "整数のビット反転には bnot を使用してください"));
            }
            if (node->lhs->ty != TY_BOOL) error_tok(node->tok,QMSG_0920);
        } else require_bool(node->lhs, QMSG_0305);
        node->ty = TY_BOOL;
        return;
    case ND_MOD:
        check_expr(node->lhs);
        check_expr(node->rhs);
        if (!type_is_integer(node->lhs->ty) || !type_is_integer(node->rhs->ty)) {
            error_tok(node->tok, QMSG_0008,
                     type_name(node->lhs->ty), type_name(node->rhs->ty));
        }
        node->ty = binary_type(node->lhs, node->rhs);
        node->lhs = coerce(node->lhs, node->ty, node->tok, QMSG_0510);
        node->rhs = coerce(node->rhs, node->ty, node->tok, QMSG_0510);
        return;
    case ND_POW:
        check_expr(node->lhs);
        check_expr(node->rhs);
        if(check_elementwise(node,NM_EPOW))return;
        if (!is_number(node->lhs->ty)) {
            error_tok(node->tok, QMSG_0091,
                     type_name(node->lhs->ty));
        }
        if (is_numeric(node->lhs->ty) && type_is_real(node->rhs->ty)) {
            node->kind=ND_BUILTIN;
            node->val=BI_MATH_SIGN;
            node->numeric_operation=NM_POW_REAL;
            node->ty=math_precision(math_precision(TY_HALF,node->lhs->ty),node->rhs->ty);
            node->lhs->next=node->rhs;
            node->rhs=NULL;
            node->nargs=2;
            node->numeric_slots[1]=1;
            if(is_const_expr(node)) (void)eval_numeric(node);
            return;
        }
        if (!type_is_integer(node->rhs->ty)) {
            error_tok(node->tok, QMSG_0092,
                     type_name(node->rhs->ty));
        }
        node->rhs = new_cast(node->rhs, TY_I64);
        node->ty = node->lhs->ty;
        check_pow_domain(node);
        return;
    case ND_NEG:
        check_expr(node->lhs);
        if(check_elementwise(node,NM_ENEG))return;
        if (!is_number(node->lhs->ty)) {
            error_tok(node->tok, QMSG_0582,
                     type_name(node->lhs->ty));
        }
        node->ty = node->lhs->ty;
        return;
    case ND_ADD:
    case ND_SUB:
    case ND_MUL:
    case ND_DIV:
        check_expr(node->lhs);
        check_expr(node->rhs);
        if (node->kind == ND_SUB && check_set_operation(node)) return;
        if(check_elementwise(node,node->kind==ND_ADD?NM_EADD:node->kind==ND_SUB?NM_ESUB:node->kind==ND_MUL?NM_EMUL:NM_EDIV))return;
        if (type_is_text(node->lhs->ty) || type_is_text(node->rhs->ty)) {
            if (node->kind == ND_ADD && type_is_text(node->lhs->ty) && type_is_text(node->rhs->ty)) {
                node->ty = TY_STR;
                return;
            }
            error_tok(node->tok, QMSG_0679,
                     type_name(node->lhs->ty), type_name(node->rhs->ty));
        }
        if (!is_number(node->lhs->ty) || !is_number(node->rhs->ty)) {
            error_tok(node->tok, QMSG_0019,
                     type_name(node->lhs->ty), type_name(node->rhs->ty));
        }
        ty = binary_type(node->lhs, node->rhs);
        node->lhs = coerce(node->lhs, ty, node->tok, QMSG_0739);
        node->rhs = coerce(node->rhs, ty, node->tok, QMSG_0739);
        node->ty = ty;
        if (node->kind == ND_DIV && type_is_complex(ty) && is_const_expr(node->rhs)) {
            Value divisor = eval_const(node->rhs);
            if (pair_const(node,PAIR_EQUAL,divisor,(Value){.ty=divisor.ty},TY_BOOL).i) error_tok(node->tok, QMSG_0077);
        }
        return;
    default:
        fatal(QMSG_0554);
    }
}

/* ---------- const の値の計算 ---------- */

static void const_error(Node *node, const char *msg)
{
    error_tok(node->tok, "%s", msg);
}

/* 全体を検証し、文字数と指定添字のバイト範囲を得る。index < 0 は文字数だけ。 */
static long long string_info(Node *node, Value v, long long index, int *offset, int *length)
{
    uint64_t off,width,count;
    if(grapheme_scan((const unsigned char *)v.s,(uint64_t)v.len,index,&off,&width,&count))const_error(node,QMSG_0486);
    *offset=off==UINT64_MAX?-1:(int)off;*length=(int)width;return (long long)count;
}

#include "../features/enums/enums_const.inc"

/* 値 v を to 型に変換する（型検査で許した変換のみ） */
static Value convert_value(Node *node, Value v, Type to)
{
    int offset;
    int length;

    if (v.ty == to) {
        return v;
    }
    if(type_is_enum(v.ty)||type_is_enum(to))return enum_convert_value(node,v,to);
    if ((type_is_wide(v.ty)||type_is_wide(to)) && is_numeric(v.ty) && is_numeric(to)) return wide_calculate(node,W_CONVERT,v,(Value){0},to,0);
    if(v.ty==TY_VOID&&to==TY_STR){v.ty=TY_STR;v.s="()";v.len=2;return v;}
    if (type_is_complex(to)) {
        return pair_const(node,PAIR_CAST,v,(Value){0},to);
    }
    if (type_is_text(v.ty) && type_is_text(to)) {
        if (to == TY_CHAR && string_info(node, v, -1, &offset, &length) != 1) {
            const_error(node, QMSG_0112);
        }
        v.ty = to;
        return v;
    }
    if (type_is_integer(to)) {
        if (type_is_integer(v.ty)) {
            if (!integer_fits(v.i, v.ty, to)) const_error(node, QMSG_0665);
        } else {
            if (!real_fits_integer(v.d, to)) const_error(node, QMSG_0665);
            v.i = integer_unsigned(to) ? integer_bits((uint64_t)v.d) : (long long)v.d;
        }
    } else if (type_is_integer(v.ty)) {
        if (to == TY_FLOAT) v.d = integer_unsigned(v.ty) ? (double)(float)(uint64_t)v.i : (double)(float)v.i;
        else v.d = integer_unsigned(v.ty) ? (double)(uint64_t)v.i : (double)v.i;
    } else if (to == TY_FLOAT) {
        v.d = (double)(float)v.d;
    }
    v.ty = to;
    return v;
}

static int compare_values(Value l, Value r, CmpKind kind)
{
    int eq;
    Node *a;
    Node *b;

    if(type_is_wide(l.ty)) { WideRequest request={0};request.op=W_CMP;request.ty=wide_tag(l.ty);request.a=value_bits(l);request.b=value_bits(r);request.aux=kind;wide_execute(&request);return (int)request.out.lo; }
    if(type_is_function(l.ty))return kind==CMP_EQ?l.function==r.function:l.function!=r.function;
    if(l.ty==TY_VOID)return kind==CMP_EQ;
    if (type_is_complex(l.ty)) {
        eq = pair_const(NULL,PAIR_EQUAL,l,r,TY_BOOL).i;
        return kind == CMP_EQ ? eq : !eq;
    }
    if (type_is_array(l.ty) || type_is_model(l.ty)) {
        eq = l.len == r.len;
        for (a = l.items, b = r.items; eq && a != NULL; a = a->next, b = b->next) {
            eq = compare_values(eval_const(type_is_model(l.ty) ? a->lhs : a),
                                eval_const(type_is_model(l.ty) ? b->lhs : b), CMP_EQ);
        }
        return kind == CMP_EQ ? eq : !eq;
    }

    if (type_is_text(l.ty)) {
        eq = l.len == r.len && (l.len == 0 || memcmp(l.s, r.s, (size_t)l.len) == 0);
        return kind == CMP_EQ ? eq : !eq;
    }
    if (integer_unsigned(l.ty)) {
        uint64_t a = (uint64_t)l.i, b = (uint64_t)r.i;
        return kind == CMP_EQ ? a == b : kind == CMP_NE ? a != b : kind == CMP_LT ? a < b : kind == CMP_LE ? a <= b : kind == CMP_GT ? a > b : a >= b;
    }
    if (type_is_enum(l.ty) || type_is_integer(l.ty) || l.ty == TY_BOOL || l.ty == TY_HWND || l.ty == TY_FILE) {
        switch (kind) {
        case CMP_EQ:
            return l.i == r.i;
        case CMP_NE:
            return l.i != r.i;
        case CMP_LT:
            return l.i < r.i;
        case CMP_LE:
            return l.i <= r.i;
        case CMP_GT:
            return l.i > r.i;
        default:
            return l.i >= r.i;
        }
    }
    switch (kind) {
    case CMP_EQ:
        return l.d == r.d;
    case CMP_NE:
        return l.d != r.d;
    case CMP_LT:
        return l.d < r.d;
    case CMP_LE:
        return l.d <= r.d;
    case CMP_GT:
        return l.d > r.d;
    default:
        return l.d >= r.d;
    }
}

/* 累乗の定義域。0^0 は 1、0 の負の累乗と int で非整数になる結果はエラー。 */
static void validate_pow(Node *node, Value base, long long exponent)
{
    if(type_is_wide(base.ty)) { Value b={0};b.ty=TY_I64;b.i=exponent;(void)wide_calculate(node,W_POW,base,b,base.ty,0);return; }
    if (exponent >= 0) {
        return;
    }
    if (type_is_complex(base.ty)) {
        if (pair_const(node,PAIR_EQUAL,base,(Value){.ty=base.ty},TY_BOOL).i) const_error(node, QMSG_0079);
        return;
    }
    if ((type_is_integer(base.ty) && base.i == 0) ||
        (!type_is_integer(base.ty) && base.d == 0.0)) {
        const_error(node, QMSG_0079);
    }
    if (type_is_integer(base.ty) && base.i != 1 && (integer_unsigned(base.ty) || base.i != -1)) {
        const_error(node, QMSG_0744);
    }
}

/* リテラル・const・組み込み関数などで判明する不正は、通常の式でもコンパイル時に検出する。 */
static void check_pow_domain(Node *node)
{
    Value exponent;

    if (!is_const_expr(node->rhs)) {
        return;
    }
    exponent = eval_const(node->rhs);
    if (exponent.i < 0 && is_const_expr(node->lhs)) {
        validate_pow(node, eval_const(node->lhs), exponent.i);
    }
}

/*
 * 累乗（実行時ルーチンと同じ手順で計算し、結果を一致させる）
 * 指数の絶対値を2進数で見て、1のビットのところで掛ける。小数の負の指数は最後に逆数にする。
 * int の負の指数は、整数で表せる底 1 と -1 だけを受け付ける。
 */
static Value eval_pow(Node *node, Value base, long long e)
{
    Value v;
    unsigned long long n;
    unsigned long long ir;
    unsigned long long ib;
    double dr;
    double db;
    float fr;
    float fb;

    if(type_is_wide(base.ty)) { Value b={0};b.ty=TY_I64;b.i=e;return wide_calculate(node,W_POW,base,b,base.ty,0); }
    v = base;
    validate_pow(node, base, e);
    n = e < 0 ? 0ULL - (unsigned long long)e : (unsigned long long)e;
    if (type_is_complex(base.ty)) {
        return pair_const(node,NM_EPOW,base,(Value){.ty=TY_I64,.i=e},base.ty);
    }
    if (type_is_integer(base.ty)) {
        if (e < 0) {
            v.i = base.i == 1 ? 1 : ((n & 1) ? -1 : 1);
            return v;
        }
        ir = 1;
        ib = (unsigned long long)base.i;
        while (n != 0) {
            if (n & 1) {
                ir *= ib;
            }
            ib *= ib;
            n >>= 1;
        }
        v.i = (long long)ir;
        return v;
    }
    if (base.ty == TY_FLOAT) {
        fr = 1.0f;
        fb = (float)base.d;
        while (n != 0) {
            if (n & 1) {
                fr = fr * fb;
            }
            fb = fb * fb;
            n >>= 1;
        }
        if (e < 0) {
            fr = 1.0f / fr;
        }
        v.d = (double)fr;
        return v;
    }
    dr = 1.0;
    db = base.d;
    while (n != 0) {
        if (n & 1) {
            dr = dr * db;
        }
        db = db * db;
        n >>= 1;
    }
    if (e < 0) {
        dr = 1.0 / dr;
    }
    v.d = dr;
    return v;
}

static Value eval_binary(Node *node, Value l, Value r)
{
    Value v;
    float fl;
    float fr;

    if(type_is_wide(node->ty)) return wide_calculate(node,wide_operation(node->kind),l,r,node->ty,0);
    v = l;
    v.ty = node->ty;
    if (type_is_complex(node->ty)) return pair_const(node,node->kind==ND_ADD?NM_EADD:node->kind==ND_SUB?NM_ESUB:node->kind==ND_MUL?NM_EMUL:NM_EDIV,l,r,node->ty);
    if (node->ty == TY_STR) {
        v.len = l.len + r.len;
        v.s = malloc((size_t)v.len + 1);
        if (v.s == NULL) {
            fatal(QMSG_0437);
        }
        if (l.len != 0) {
            memcpy(v.s, l.s, (size_t)l.len);
        }
        if (r.len != 0) {
            memcpy(v.s + l.len, r.s, (size_t)r.len);
        }
        return v;
    }
    if (type_is_integer(node->ty)) {
        switch (node->kind) {
        case ND_ADD:
            v.i = (long long)((unsigned long long)l.i + (unsigned long long)r.i);
            break;
        case ND_SUB:
            v.i = (long long)((unsigned long long)l.i - (unsigned long long)r.i);
            break;
        case ND_MUL:
            v.i = (long long)((unsigned long long)l.i * (unsigned long long)r.i);
            break;
        case ND_MOD:
            if (r.i == 0) {
                const_error(node, QMSG_0132);
            }
            v.i = integer_unsigned(node->ty) ? integer_bits((uint64_t)l.i % (uint64_t)r.i) : r.i == -1 ? 0 : l.i % r.i;
            break;
        default:
            if (r.i == 0) {
                const_error(node, QMSG_0133);
            }
            if (!integer_unsigned(node->ty) && l.i == -(INT64_C(1) << (integer_width(node->ty) - 2)) * 2 && r.i == -1) {
                const_error(node, QMSG_0131);
            }
            v.i = integer_unsigned(node->ty) ? integer_bits((uint64_t)l.i / (uint64_t)r.i) : l.i / r.i;
            break;
        }
        return v;
    }
    if (node->ty == TY_FLOAT) {
        fl = (float)l.d;
        fr = (float)r.d;
        switch (node->kind) {
        case ND_ADD:
            fl = fl + fr;
            break;
        case ND_SUB:
            fl = fl - fr;
            break;
        case ND_MUL:
            fl = fl * fr;
            break;
        default:
            fl = fl / fr;
            break;
        }
        v.d = (double)fl;
        return v;
    }
    switch (node->kind) {
    case ND_ADD:
        v.d = l.d + r.d;
        break;
    case ND_SUB:
        v.d = l.d - r.d;
        break;
    case ND_MUL:
        v.d = l.d * r.d;
        break;
    default:
        v.d = l.d / r.d;
        break;
    }
    return v;
}

/* 10 の n 乗（実行時の累乗ルーチンと同じ手順で計算する） */
static double pow10_same_as_runtime(long long n)
{
    double r;
    double b;
    unsigned long long k;

    r = 1.0;
    b = 10.0;
    k = n < 0 ? 0ULL - (unsigned long long)n : (unsigned long long)n;
    while (k != 0) {
        if (k & 1) {
            r = r * b;
        }
        b = b * b;
        k >>= 1;
    }
    return r;
}

/* 整数への丸め（実行時ルーチンと同じ手順）。絶対値が 2^52 以上や NaN・無限大はそのまま */
static double round_integral(double x, Builtin mode)
{
    double t;
    double diff;

    if (x != x || x >= 4503599627370496.0 || x <= -4503599627370496.0) {
        return x;
    }
    t = (double)(long long)x;
    switch (mode) {
    case BI_ROUND:
        diff = x - t;
        if (diff >= 0.5) {
            t += 1.0;
        } else if (diff <= -0.5) {
            t -= 1.0;
        }
        break;
    case BI_CEIL:
        if (t < x) {
            t += 1.0;
        }
        break;
    default:
        if (t > x) {
            t -= 1.0;
        }
        break;
    }
    return t;
}

/* 桁数付きの丸め。桁数が負なら 10 の |桁数| で割ってから丸めて掛け戻す */
static double round_digits(double x, long long n, Builtin mode)
{
    double s;

    s = pow10_same_as_runtime(n);
    if (n >= 0) {
        return round_integral(x * s, mode) / s;
    }
    return round_integral(x / s, mode) * s;
}

/*
 * int の丸めは浮動小数点へ変換せず、絶対値の商と余りで求める。
 * 負の桁数 -k は 10^k の倍数への丸め。半分ちょうどは 0 から離す。
 * 10^19 と |LLONG_MIN| も扱えるよう、途中の計算は符号なしにする。
 */
static long long round_integer(Node *node, long long x, long long digits, Builtin mode)
{
    unsigned long long magnitude;
    unsigned long long scale;
    unsigned long long quotient;
    unsigned long long remainder;
    unsigned long long limit;
    unsigned long long result;
    long long k;
    int increment;

    int unsign = integer_unsigned(node->ty);
    if (digits >= 0 || x == 0) {
        return x;
    }
    if (digits < -19) {
        /* 10^20 以上では、四捨五入は必ず 0。非0方向の天井・床は範囲外。 */
        if ((mode == BI_CEIL && (unsign || x > 0)) || (mode == BI_FLOOR && !unsign && x < 0)) {
            const_error(node, QMSG_0658);
        }
        return 0;
    }
    magnitude = !unsign && x < 0 ? 0ULL - (unsigned long long)x : (unsigned long long)x;
    scale = 1;
    for (k = 0; k < -digits; k++) {
        scale *= 10;
    }
    quotient = magnitude / scale;
    remainder = magnitude % scale;
    increment = mode == BI_ROUND ? remainder >= scale / 2 :
                remainder != 0 && (mode == BI_CEIL ? unsign || x > 0 : !unsign && x < 0);
    quotient += increment;
    limit = integer_width(node->ty) == 64 ? UINT64_MAX : (UINT64_C(1) << integer_width(node->ty)) - 1;
    if (!unsign) limit = (limit >> 1) + (x < 0);
    if (quotient > limit / scale) {
        const_error(node, QMSG_0658);
    }
    result = quotient * scale;
    if (unsign || x >= 0) {
        return integer_bits(result);
    }
    return result == (unsigned long long)LLONG_MAX + 1 ? LLONG_MIN : -(long long)result;
}

#include "../modules/library_const.inc"
#include "../features/text/text_const.inc"
#include "../features/time/time_const.inc"

/* 組み込み関数の値をコンパイル時に計算する */
static Value eval_builtin(Node *node)
{
    Value v;
    Value x;
    long long digits;
    Builtin b;

    b = (Builtin)node->val;
    if (numeric_builtin(b)) return eval_numeric(node);
    if (b == BI_CLAMP) {
        Value args[3];
        Node *arg = node->lhs;
        for (int i = 0; i < 3; i++, arg = arg->next) args[i] = eval_const(arg);
        Value value = args[node->clamp_slots[CLAMP_VALUE]];
        Value lo = args[node->clamp_slots[CLAMP_LOW]], hi = args[node->clamp_slots[CLAMP_HIGH]];
        if (compare_values(value, lo, CMP_LT)) return lo;
        if (compare_values(value, hi, CMP_GT)) return hi;
        return value;
    }
    if(builtin_is_random(b))const_error(node,QMSG_0503);
    if(builtin_is_directory(b))const_error(node,QMSG_0517);
    if(builtin_is_time(b))return eval_time_builtin(node);
    if(b>=BI_LIB_SIZE&&b<BI_FILE_OPEN)return eval_library_builtin(node);
    if (b >= BI_FILE_OPEN) const_error(node, QMSG_0419);
    if (b == BI_COMPLEX) {
        Type component=TY_QUAD;
        Value parts[2]={{.ty=component},{.ty=component}};
        for (Node *arg=node->lhs;arg;arg=arg->next)
            parts[arg->option_index]=convert_value(node,eval_const(arg),component);
        Value result=pair_const(node,PAIR_MAKE,parts[0],parts[1],node->ty);
        return result;
    }
    x = eval_const(node->lhs);
    if(b==BI_HALF||b==BI_QUAD) return type_is_text(x.ty)?wide_read_value(node,x,node->ty,0):wide_calculate(node,W_CONVERT,x,(Value){0},node->ty,0);
    if(type_is_wide(x.ty) && b<=BI_FLOOR) { Value amount={0};amount.ty=TY_I64;amount.i=node->lhs->next?eval_const(node->lhs->next).i:0;return wide_calculate(node,b==BI_SQRT?W_SQRT:b==BI_ABS?W_ABS:W_ROUND,x,amount,node->ty,b-BI_ROUND); }
    v = x;
    v.ty = node->ty;
    digits = node->lhs->next != NULL ? eval_const(node->lhs->next).i : 0;
    switch (b) {
    case BI_SQRT:
        if (type_is_complex(x.ty)) return pair_const(node,NM_ESQRT,x,(Value){0},node->ty);
        v.d = x.ty == TY_FLOAT ? (double)(float)sqrt(x.d) : sqrt(x.d);
        return v;
    case BI_ABS:
        if (type_is_complex(x.ty)) return pair_const(node,NM_EABS,x,(Value){0},node->ty);
        if (type_is_integer(x.ty)) {
            v.i = !integer_unsigned(x.ty) && x.i < 0 ? (long long)(0ULL - (unsigned long long)x.i) : x.i;
        } else {
            v.d = x.d < 0 || (x.d == 0 && 1.0 / x.d < 0) ? -x.d : x.d;
        }
        return v;
    case BI_ROUND:
    case BI_CEIL:
    case BI_FLOOR:
        if (type_is_integer(x.ty)) {
            v.i = round_integer(node, x.i, digits, b);
            return v;
        }
        v.d = round_digits(x.d, digits, b);
        if (x.ty == TY_FLOAT) {
            v.d = (double)(float)v.d;
        }
        return v;
    case BI_INT:
        return convert_value(node, x, node->ty);
    case BI_CHAR:
    case BI_STR:
        return convert_value(node, x, node->ty);
    default:
        /* float(x)・double(x) */
        return convert_value(node, x, node->ty == TY_FLOAT ? TY_FLOAT : TY_DOUBLE);
    }
}

#include "../features/models/const_models.inc"

/* 式の値をコンパイル時に計算する（リテラル・他の const・演算のみ） */
static Value eval_const_inner(Node *node)
{
    Value v;
    Value l;
    Value r;
    Node *cmp;
    int offset;
    int length;

    memset(&v, 0, sizeof(v));
    v.ty = node->ty;
    switch (node->kind) {
    case ND_LAMBDA:
        if(node->lhs)const_error(node,QMSG_0129);
        /* A capture-free helper uses the same constant descriptor as a named function. */
        v.function=node->func;v.i=(long long)(uintptr_t)node->func;return v;
    case ND_FUNCTION_REF:v.function=node->func;v.i=(long long)(uintptr_t)node->func;return v;
    case ND_NONE:return v;
    case ND_UNIT: return v;
    case ND_WIDE: v.wide=node->wide;return v;
    case ND_COMPLEX: memcpy(v.pair,node->pair,sizeof v.pair); return v;
    case ND_CREAL: case ND_CIMAG:
        l = eval_const(node->lhs); return pair_const(node,node->kind==ND_CREAL?PAIR_REAL:PAIR_IMAG,l,(Value){0},node->ty);
    case ND_INT_PARSE:
    case ND_INT_FORMAT:
        return eval_integer_conversion(node);
    case ND_BIT_NOT:
        if(type_is_wide(node->ty)) return wide_calculate(node,W_NOT,eval_const(node->lhs),(Value){0},node->ty,0);
        v.i = integer_normalize(integer_bits(~(uint64_t)eval_const(node->lhs).i),node->ty); return v;
    case ND_BIT_AND:
    case ND_BIT_OR:
    case ND_BIT_XOR:
    case ND_XOR:
    case ND_SHL:
    case ND_SHR:
        l = eval_const(node->lhs); r = eval_const(node->rhs);
        if(type_is_wide(node->ty))return wide_calculate(node,wide_operation(node->kind),l,r,node->ty,0);
        if (node->kind == ND_BIT_AND) v.i = integer_bits((uint64_t)l.i & (uint64_t)r.i);
        else if (node->kind == ND_BIT_OR) v.i = integer_bits((uint64_t)l.i | (uint64_t)r.i);
        else if (node->kind == ND_BIT_XOR || node->kind == ND_XOR) v.i = integer_bits((uint64_t)l.i ^ (uint64_t)r.i);
        else {
            uint64_t bits = (uint64_t)l.i; int amount = (int)r.i;
            if ((uint64_t)r.i >= (unsigned)integer_width(node->ty)) const_error(node, QMSG_0399);
            if (node->kind == ND_SHL) bits <<= amount;
            else if (amount) { bits >>= amount; if (!integer_unsigned(l.ty) && l.i < 0) bits |= UINT64_MAX << (64 - amount); }
            v.i = integer_bits(bits);
        }
        if(type_is_integer(v.ty)) v.i=integer_normalize(v.i,v.ty);
        return v;
    case ND_TAGGED_ACCESS: {
        l = eval_const(node->lhs);
        int present = l.items && eval_const(l.items->lhs).i;
        if (node->val == TAGGED_STATUS) {
            v.i = present;
            return v;
        }
        if (node->rhs) r = eval_const(node->rhs);
        if (present != (node->val == TAGGED_ERROR)) return eval_const(l.items->next->lhs);
        if (!node->rhs) const_error(node, tagged_access_message(node));
        return r;
    }
    case ND_MODEL_INIT:
    case ND_MODEL_NEW:
        return constant_model(node);
    case ND_MODEL_COPY:
        return eval_const(node->lhs);
    case ND_ARRAY_LITERAL:
        {
            if (node->constant_value) { v.items = node->lhs; v.len = node->nargs; return v; }
            Node head = {0};
            Node *tail = &head;
            for (cmp = node->lhs; cmp != NULL; cmp = cmp->next) {
                tail = tail->next = value_node(eval_const(cmp), cmp->tok);
            }
            v.items = head.next;
            v.len = node->nargs;
            return v;
        }
    case ND_ARRAY_COPY:
        return constant_array(node, eval_const(node->lhs), node->ty, node->dims, (int)node->val);
    case ND_ARRAY_NEW:
        memset(&l, 0, sizeof(l));
        l.ty = node->ty;
        return constant_array(node, l, node->ty, node->dims, 1);
    case ND_NUM:
    case ND_BOOL:
        v.i = node->val;
        return v;
    case ND_FNUM:
        v.d = node->ty == TY_FLOAT ? (double)(float)node->fval : node->fval;
        return v;
    case ND_STRLIT:
        v.s = node->str;
        v.len = node->str_len;
        return v;
    case ND_VAR:
        if (!node->var->is_const) {
            const_error(node, QMSG_0127);
        }
        ensure_const(node->var);
        return eval_const(node->var->const_val);
    case ND_ENUM_CONVERT:
    case ND_CAST:
        return convert_value(node, eval_const(node->lhs), node->ty);
    case ND_LENGTH:
        l = eval_const(node->lhs);
        /* Constant Map and Set initializers contain no entries. */
        if (!type_is_hash_collection(l.ty))
            v.i = type_is_array(l.ty) ? l.len : string_info(node, l, -1, &offset, &length);
        return v;
    case ND_INDEX:
        l = eval_const(node->lhs);
        r = eval_const(node->rhs);
        if (type_is_model(l.ty)) {
            if (r.i < 0 || r.i >= l.len) const_error(node, QMSG_0451);
            cmp = l.items;
            while (r.i-- > 0) cmp = cmp->next;
            return eval_const(cmp->lhs);
        }
        if (type_is_array(l.ty)) {
            if (r.i < 0) r.i += l.len;
            if (r.i < 0 || r.i >= l.len) const_error(node, QMSG_0761);
            cmp = l.items;
            while (r.i-- > 0) cmp = cmp->next;
            return eval_const(cmp);
        }
        string_info(node, l, r.i, &offset, &length);
        if (r.i < 0 || offset < 0) {
            const_error(node, QMSG_0675);
        }
        v.s = l.s + offset;
        v.len = length;
        return v;
    case ND_NEG:
        v = eval_const(node->lhs);
        if(type_is_wide(v.ty))return wide_calculate(node,W_NEG,v,(Value){0},v.ty,0);
        if (type_is_integer(v.ty)) {
            v.i = (long long)(0ULL - (unsigned long long)v.i);
        } else {
            if (type_is_complex(v.ty)) return pair_const(node,NM_ENEG,v,(Value){0},v.ty);
            v.d = -v.d;
        }
        return v;
    case ND_ADD:
    case ND_SUB:
    case ND_MUL:
    case ND_DIV:
    case ND_MOD:
        l = eval_const(node->lhs);
        r = eval_const(node->rhs);
        return eval_binary(node, l, r);
    case ND_SET_OP:
        /* Both operands can only be empty in constant expressions. */
        l = eval_const(node->lhs);
        (void)eval_const(node->rhs);
        return l;
    case ND_POW:
        l = eval_const(node->lhs);
        r = eval_const(node->rhs);
        return eval_pow(node, l, r.i);
    case ND_TEXT_METHOD:return eval_text_method(node);
    case ND_BUILTIN:
        return eval_builtin(node);
    case ND_ABS:
        l = eval_const(node->lhs);
        if(type_is_wide(l.ty))return wide_calculate(node,W_ABS,l,(Value){0},l.ty,0);
        if (type_is_complex(l.ty)) return pair_const(node,NM_EABS,l,(Value){0},node->ty);
        if (type_is_integer(l.ty)) {
            l.i = !integer_unsigned(l.ty) && l.i < 0 ? (long long)(0ULL - (unsigned long long)l.i) : l.i;
        } else if (l.d < 0 || (l.d == 0 && 1.0 / l.d < 0)) {
            l.d = -l.d;
        }
        return l;
    case ND_CHAIN:
        v.i = 1;
        for (cmp = node->lhs; cmp != NULL; cmp = cmp->next) {
            l = convert_value(cmp, eval_const(cmp->lhs), cmp->cmp_ty);
            r = convert_value(cmp, eval_const(cmp->rhs), cmp->cmp_ty);
            if (!compare_values(l, r, (CmpKind)cmp->val)) {
                v.i = 0;
                break;
            }
        }
        return v;
    case ND_AND:
        v.i = eval_const(node->lhs).i && eval_const(node->rhs).i;
        return v;
    case ND_OR:
        v.i = eval_const(node->lhs).i || eval_const(node->rhs).i;
        return v;
    case ND_NOT:
        v.i = !eval_const(node->lhs).i;
        return v;
    default:
        const_error(node, QMSG_0129);
        return v;
    }
}

/* コンパイル時に値を計算できる式か（リテラルと const だけでできているか） */
static int is_const_expr(Node *node)
{
    Node *cmp;
    if (contains_initializer(node->ty)) return 0;
    if (type_is_model(array_base(node->ty)) && contains_file(node->ty)) return 0;

    switch (node->kind) {
    case ND_TEXT_METHOD:
        if(!is_const_expr(node->lhs))return 0;
        for(cmp=node->rhs;cmp;cmp=cmp->next)if(!is_const_expr(cmp))return 0;
        return 1;
    case ND_MODEL_NEW:
        return 1;
    case ND_MODEL_INIT:
        for (cmp = node->lhs; cmp; cmp = cmp->next)
            if (!is_const_expr(cmp->lhs)) return 0;
        return 1;
    case ND_MODEL_COPY:
        return is_const_expr(node->lhs);
    case ND_ARRAY_NEW:
        return 1;
    case ND_ARRAY_LITERAL:
        for (cmp = node->lhs; cmp != NULL; cmp = cmp->next) {
            if (!is_const_expr(cmp)) return 0;
        }
        return 1;
    case ND_TAGGED_ACCESS:
        return is_const_expr(node->lhs) && (!node->rhs || is_const_expr(node->rhs));
    case ND_ARRAY_COPY:
        return is_const_expr(node->lhs);
    case ND_NONE:return type_is_function(node->ty) || node->ty == TY_HWND;
    case ND_LAMBDA:return !node->lhs;
    case ND_FUNCTION_REF:
    case ND_UNIT:
    case ND_WIDE:
    case ND_COMPLEX:
    case ND_NUM:
    case ND_FNUM:
    case ND_BOOL:
    case ND_STRLIT:
        return 1;
    case ND_VAR:
        return node->var->is_const;
    case ND_ENUM_CONVERT:
    case ND_CREAL: case ND_CIMAG:
    case ND_CAST:
    case ND_NEG:
    case ND_BIT_NOT:
    case ND_NOT:
    case ND_ABS:
    case ND_LENGTH:
        return is_const_expr(node->lhs);
    case ND_INT_PARSE:
    case ND_INT_FORMAT:
    case ND_BUILTIN:
        if (node->kind==ND_BUILTIN && node->val==BI_MATH_DIGITS && type_is_real(node->lhs->ty)) return 0;
        if(node->kind==ND_BUILTIN&&(builtin_network(node->val)||type_is_array(node->ty)||(node->val>=BI_MATH_ARANGE&&node->val<BI_INT)||node->val==BI_TASK_YIELD||node->val==BI_TIME_SLEEP_ASYNC||node->val==BI_TASK_GROUP||node->val==BI_TASK_ALL||node->val==BI_TASK_FIRST||node->val==BI_TASK_TIMEOUT||builtin_is_file_async((int)node->val)||node->val>=BI_FILE_OPEN||builtin_is_aggregate((int)node->val)||builtin_is_random((int)node->val)||builtin_is_directory((int)node->val)||(builtin_is_time((int)node->val)&&!time_pure_builtin((int)node->val))))return 0;
        for (cmp = node->lhs; cmp != NULL; cmp = cmp->next) {
            if (!is_const_expr(cmp)) {
                return 0;
            }
        }
        return 1;
    case ND_ADD:
    case ND_SUB:
    case ND_MUL:
    case ND_DIV:
    case ND_MOD:
    case ND_POW:
    case ND_INDEX:
    case ND_SET_OP:
    case ND_AND:
    case ND_OR:
    case ND_XOR:
    case ND_BIT_AND:
    case ND_BIT_OR:
    case ND_BIT_XOR:
    case ND_SHL:
    case ND_SHR:
        return is_const_expr(node->lhs) && is_const_expr(node->rhs);
    case ND_CHAIN:
        for (cmp = node->lhs; cmp != NULL; cmp = cmp->next) {
            if (!is_const_expr(cmp->lhs) || !is_const_expr(cmp->rhs)) {
                return 0;
            }
        }
        return 1;
    default:
        return 0;           /* 関数呼び出しなど */
    }
}

/* 計算した値をリテラルのノードにする */
static Node *value_node(Value v, Token *tok)
{
    Node *node;

    node = calloc(1, sizeof(Node));
    if (node == NULL) {
        fatal(QMSG_0437);
    }
    node->ty = v.ty;
    node->tok = tok;
    if(type_is_function(v.ty)){node->kind=v.function?ND_FUNCTION_REF:ND_NONE;node->func=v.function;return node;}
    if(v.ty==TY_VOID){node->kind=ND_UNIT;return node;}
    if (type_is_model(v.ty)) {
        node->kind = ND_MODEL_INIT; node->lhs = v.items; node->nargs = v.len; node->constant_value = 1;
        return node;
    }
    if (type_is_array(v.ty)) {
        node->constant_value = 1;
        node->kind = ND_ARRAY_LITERAL;
        node->lhs = v.items;
        node->nargs = v.len;
        return node;
    }
    if(type_is_wide(v.ty)){node->kind=ND_WIDE;node->wide=v.wide;return node;}
    if (type_is_complex(v.ty)) { node->kind = ND_COMPLEX; memcpy(node->pair,v.pair,sizeof v.pair); return node; }
    if (type_is_enum(v.ty) || type_is_integer(v.ty)) { node->kind = ND_NUM; node->val = v.i; return node; }
    switch (v.ty) {
    case TY_INT:
    case TY_HWND:
    case TY_FILE:
        node->kind = ND_NUM;
        node->val = v.i;
        break;
    case TY_BOOL:
        node->kind = ND_BOOL;
        node->val = v.i;
        break;
    case TY_FLOAT:
    case TY_DOUBLE:
        node->kind = ND_FNUM;
        node->fval = v.d;
        break;
    default:
        node->kind = ND_STRLIT;
        node->str = v.s;
        node->str_len = v.len;
        break;
    }
    return node;
}

/* ---------- 文 ---------- */

static void check_stmts(Node *list);

/* 定数のヘッダーも、実行時の比較・代入と同じ型へ変換して有限性を調べる。 */
static void check_for_finite_constant(Node *expr, Type ty, const char *part)
{
    Value v;
    if (type_is_integer(ty) || !is_const_expr(expr)) return;
    v = convert_value(expr, eval_const(expr), ty);
    if (type_is_wide(ty)?!wide_finite(v):!isfinite(v.d)) error_tok(expr->tok, QMSG_0187, part);
}

/* 増分はループ変数の型でも有限・非0の定数で、方向が一致すること。 */
static void check_range_step(Node *node, Type ty, int direction)
{
    Value v;
    if (node->inc_sign != direction) error_tok(node->inc->tok, QMSG_0605);

    if (!is_const_expr(node->inc)) {
        error_tok(node->inc->tok,
                 QMSG_0195);
    }
    v = convert_value(node->inc, eval_const(node->inc), ty);
    if (type_is_wide(ty)) {
        int sign=wide_sign(v);
        if(!wide_finite(v))error_tok(node->inc->tok,QMSG_0197);
        if(!sign)error_tok(node->inc->tok,QMSG_0191);
        if(sign < 0) error_tok(node->inc->tok, Q37("STEP", "Range step must be positive", "範囲の刻み幅には正の値を指定してください"));
        node->for_amount=value_node(v,node->inc->tok);return;
    }
    if (!type_is_integer(ty) && !isfinite(v.d)) {
        error_tok(node->inc->tok, QMSG_0197);
    }
    if (type_is_integer(ty) ? v.i == 0 : v.d == 0) {
        error_tok(node->inc->tok, QMSG_0192);
    }
    if (type_is_integer(ty) ? (!integer_unsigned(ty) && v.i < 0) : v.d < 0)
        error_tok(node->inc->tok, Q37("STEP", "Range step must be positive", "範囲の刻み幅には正の値を指定してください"));
    node->for_amount = value_node(v, node->inc->tok);
}

static Type inferred_range_type(Type start)
{
    Type common = integer_common(start, TY_INT);
    return common == TY_NONE ? start : common;
}

static void check_slice(Node *node, Type expected)
{
    Type counter = node->cmp_ty;
    int direction = node->val == CMP_LT || node->val == CMP_LE ? 1 : -1;
    Node counter_value = {0};

    if (node->ty != TY_NONE) return;
    check_range_binding(node->range_name, NULL, node->usings);
    check_expected(node->lhs, expected);
    if (!type_is_array(node->lhs->ty))
        error_tok(node->tok, QMSG_1007, type_name(node->lhs->ty));
    check_value_transfer(node->lhs);

    check_expr(node->rhs);
    check_expr(node->cond);
    check_expr(node->inc);
    if (!type_is_integer(node->rhs->ty)) error_tok(node->rhs->tok, QMSG_1008);
    if (!type_is_integer(node->cond->ty)) error_tok(node->cond->tok, QMSG_1008);
    if (!type_is_integer(node->inc->ty)) error_tok(node->inc->tok, QMSG_1008);

    if (node->for_infer) counter = inferred_range_type(node->rhs->ty);
    node->rhs = coerce(node->rhs, counter, node->rhs->tok, QMSG_0776);
    counter_value.kind = ND_SAVED;
    counter_value.ty = counter;
    counter_value.tok = node->tok;
    node->cmp_ty = binary_type(&counter_value, node->cond);
    check_range_step(node, counter, direction);
    node->ty = node->lhs->ty;
}

static void check_for_header(Node *node)
{
    Type ty = node->init->var->ty;
    Node *limit = node->cond->lhs->rhs;
    if (node->for_open && type_is_integer(ty) && (!type_is_integer(limit->ty) || !type_is_integer(node->inc->ty))) {
        error_tok(limit->tok, QMSG_0777);
    }
    check_for_finite_constant(node->init->lhs, ty, QMSG_0776);
    check_for_finite_constant(limit, node->cond->lhs->cmp_ty, QMSG_0726);
    if (node->for_open && !type_is_integer(ty) && is_const_expr(node->init->lhs)) {
        Value start = eval_const(node->init->lhs);
        Value amount = eval_const(node->for_amount);
        double next;
        if(type_is_wide(ty)){Value candidate=wide_calculate(node,node->inc_sign>0?W_ADD:W_SUB,start,amount,ty,0);
            if(!wide_finite(candidate))error_tok(node->inc->tok,QMSG_0190);
            if(!compare_values(candidate,start,node->val>0?CMP_GT:CMP_LT))error_tok(node->inc->tok,QMSG_0193);
            return;}
        if (ty == TY_FLOAT) {
            next = node->inc_sign > 0 ? (float)((float)start.d + (float)amount.d) :
                                        (float)((float)start.d - (float)amount.d);
        } else {
            next = node->inc_sign > 0 ? start.d + amount.d : start.d - amount.d;
        }
        if (!isfinite(next)) error_tok(node->inc->tok, QMSG_0190);
        if (node->val > 0 ? !(next > start.d) : !(next < start.d)) {
            error_tok(node->inc->tok, QMSG_0194);
        }
    }
}

static int function_display(Type ty,Type *seen,int count)
{
    int i;ModelField *f;
    if(type_is_function(ty))return 1;
    for(i=0;i<count;i++)if(seen[i]==ty)return 0;
    if(count>=MAX_PLACE_DEPTH)return 1;
    seen[count++]=ty;
    if(type_is_array(ty))return function_display(array_element(ty),seen,count);
    if (tagged_value_type(ty))
        return function_display(tagged_value_type(ty),seen,count) ||
            (result_error_type(ty) && function_display(result_error_type(ty),seen,count));
    if(type_is_model(ty))for(f=type_model(ty)->fields;f;f=f->next)if(!f->is_private&&function_display(f->ty,seen,count))return 1;
    return 0;
}
#include "../features/text/presentation_type.inc"

/* Print values and interpolation fragments. */
static void check_print_parts(Node *list)
{
    Node *part;

    for (part = list; part != NULL; part = part->next) {
        if (part->kind == ND_STR) {
            continue;
        }
        check_expr(part);
        {Type seen[MAX_PLACE_DEPTH];if(function_display(part->ty,seen,0))error_tok(part->tok,QMSG_0906);}
        if(part->ty==TY_GROUP || type_is_task(array_base(part->ty)))error_tok(part->tok,QMSG_0877);
        check_presentation(part);
        if (part->format_base && !type_is_integer(part->ty)) error_tok(part->tok, QMSG_0598);
        if (part->ty == TY_FILE || (type_is_array(part->ty) && array_base(part->ty) == TY_FILE))
            error_tok(part->tok, QMSG_0180);
    }
}

static void check_print(Node *node)
{
    check_print_parts(node->lhs);
    check_print_parts(node->end);
    {Node *arg;for(arg=node->rhs;arg;arg=arg->next)check_print_parts(arg->lhs);}
    if(node->cond){
        check_print_parts(node->cond->lhs);
        if(!node->cond->val&&node->cond->lhs->ty!=TY_STR)error_tok(node->cond->tok,QMSG_0913);
    }
}

/* ---------- すべての道筋で return するか ---------- */

static int stmts_return(Node *list);

/* ループの本体（入れ子のループの中は除く）に break() があるか */
static int has_break(Node *list)
{
    Node *node;

    for (node = list; node != NULL; node = node->next) {
        if (node->kind == ND_BREAK) {
            return 1;
        }
        if(node->kind==ND_TRY){Node *arm;if(has_break(node->then)||has_break(node->rhs))return 1;for(arm=node->els;arm;arm=arm->next)if(has_break(arm->then))return 1;}
        if (node->kind == ND_IF && (has_break(node->then) || has_break(node->els))) {
            return 1;
        }
    }
    return 0;
}

static int stmt_returns(Node *node)
{
    switch (node->kind) {
    case ND_THROW:return 1;
    case ND_TRY: {
        Node *arm;
        if(!stmts_return(node->then) &&
           !(node->els && node->els->try_success && stmts_return(node->els->then)))return 0;
        for(arm=node->els;arm;arm=arm->next)if(!arm->try_success && !stmts_return(arm->then))return 0;
        return 1;
    }
    case ND_GROUP:return stmts_return(node->then);
    case ND_RETURN:
        return 1;
    case ND_IF:
        return node->els != NULL && stmts_return(node->then) && stmts_return(node->els);
    case ND_WHILE:
        /* while(true) で break() しないループは抜けない */
        return node->cond->kind == ND_BOOL && node->cond->val == 1 && !has_break(node->then);
    default:
        return 0;
    }
}

static int stmts_return(Node *list)
{
    Node *node;

    for (node = list; node != NULL; node = node->next) {
        if (stmt_returns(node)) {
            return 1;
        }
    }
    return 0;
}

#include "match_type.inc"
#include "../features/error-handling/recoverable_type.inc"

static void check_foreach(Node *node)
{
    Node *source = node->lhs;
    Var *element = node->var;
    ArrayDim *dims;
    check_expr(source);
    if (!type_is_array(source->ty)) error_tok(source->tok, QMSG_0938);
    if (element->is_ref) check_place(source);
    else check_value_transfer(source);
    element->ty = array_element(source->ty);
    dims = type_is_array(element->ty) ? expression_dims(source) : NULL;
    element->dims = dims ? dims->next : NULL;
    node->foreach_source = hidden_local(source->ty, NULL, 1, node->tok);
    node->foreach_length = hidden_local(TY_I64, NULL, 1, node->tok);
    check_stmts(node->then);
}

static void check_stmt(Node *node)
{
    switch (node->kind) {
    case ND_GROUP:
        {int old=checking_explicit_group;
         allow_group_factory=1;check_expr(node->lhs);allow_group_factory=0;
         if(node->lhs->kind!=ND_BUILTIN || node->lhs->val!=BI_TASK_GROUP)error_tok(node->tok,QMSG_0887);
         checking_explicit_group=old+1;check_stmts(node->then);checking_explicit_group=old;return;}
    case ND_TRANSACTION:
        check_expr(node->cond);
        if (node->cond->ty!=TY_BOOL) error_tok(node->cond->tok,QMSG_0989);
        cur_func->has_transaction=1;
        /* Lower to the shared cleanup path before flow analysis. */
        node->kind=ND_TRY;
        check_stmts(node->then);
        return;
    case ND_TRY:check_try(node);return;
    case ND_THROW:return;
    case ND_MATCH:check_match(node);return;
    case ND_DECL:
        if (type_is_task(array_base(node->var->ty)) && !node->lhs &&
            (!node->var->dims || node->var->dims->bound)) error_tok(node->tok,QMSG_0867);
        if (node->var->is_const) {
            if (node->var->const_state == 2) return;
            if (node->var->const_state == 1)
                error_tok(node->var->tok, QMSG_0121,
                    node->var->name_len, node->var->name);
            if (++const_check_depth > MAX_CONST_DEPTH)
                error_tok(node->var->tok, QMSG_0126, MAX_CONST_DEPTH);
            node->var->const_state = 1;
        }
        if (node->var->is_inferred && node->var->ty == TY_NONE) {
            check_expr(node->lhs);
            if (node->lhs->ty == TY_NONE || node->lhs->ty == TY_ADDR) {
                error_tok(node->lhs->tok, QMSG_0098);
            }
            concrete_only(node->lhs->ty, node->lhs->tok);
            node->var->ty = node->lhs->ty;
        }
        if (is_widget(node->var->ty)) {
            if (!node->lhs || node->var->is_const || node->var->is_global || node->var->is_ref)
                error_tok(node->tok,Q38("OWNER","A control needs a local owner","部品はローカル変数で管理してください"));
            check_expr(node->lhs);
            if (node->lhs->kind!=ND_GUI || node->lhs->ty!=node->var->ty || !node->lhs->var)
                error_tok(node->tok,Q38("OWNER","Use a control constructor","部品の生成式が必要です"));
            node->var->ui_kind=node->lhs->val;
            if (node->lhs->val==UI_GRID) {
                node->var->ui_rows=ui_known(node->lhs,0,0);
                node->var->ui_cols=ui_known(node->lhs,1,0);
            }
            node->var->ui_root=node->lhs->var->ui_root;
            node->var->is_readonly=1;
            return;
        }
        if (type_is_task(array_base(node->var->ty))) {
            if(node->var->is_const || node->var->is_global || node->var->is_ref || !cur_func || (!cur_func->is_async && !node->lhs))
                error_tok(node->tok,QMSG_0868);
        }
        if (node->var->is_ref) {
            check_dims(node->var->dims);
            if (node->lhs != NULL) {
                check_ref_target(node->var, node->lhs, QMSG_0576);
            }
            return;
        }
        if (node->var->is_const) {
            if (contains_initializer(node->var->ty)) error_tok(node->tok, QMSG_0231);
            if (type_is_model(array_base(node->var->ty)) && contains_file(node->var->ty))
                error_tok(node->tok, QMSG_0182);
        }
        check_dims(node->var->dims);
        if (node->lhs != NULL) {
            check_expected(node->lhs, node->var->ty);
            check_value_transfer(node->lhs);
            node->lhs = coerce(node->lhs, node->var->ty, node->lhs->tok, QMSG_0576);
            if (type_is_array(node->var->ty)) node->lhs = copy_array(node->lhs, node->var->dims, 1);
            if (type_is_model(node->var->ty)) node->lhs = copy_model(node->lhs);
        } else if (type_is_model(node->var->ty)) {
            node->lhs = model_default(node->var->ty, NULL, node->tok);
        } else if (type_is_array(node->var->ty)) {
            node->lhs = model_default(node->var->ty, node->var->dims, node->tok);
        }
        if (node->var->is_const) {
            long long budget = 1000000;
            node->var->const_val = value_node(eval_const(node->lhs), node->lhs->tok);
            constant_size(node, node->var->const_val, &budget);
            node->var->const_state = 2;
            const_check_depth--;
        }
        return;
    case ND_USING:
    case ND_PASS:
        return;
    case ND_ADDR_ASSIGN:
        if (node->var->is_iteration_ref) error_tok(node->tok, QMSG_0939);
        if (!node->var->is_ref) {
            error_tok(node->tok, QMSG_0010,
                     node->var->name_len, node->var->name);
        }
        if (node->var->is_param) {
            error_tok(node->tok, QMSG_0323,
                     node->var->name_len, node->var->name);
        }
        check_ref_target(node->var, node->lhs, QMSG_0601);
        return;
    case ND_EXPR_STMT:
        allow_void = 1;
        check_expr(node->lhs);
        allow_void = 0;
        if (node->lhs->kind == ND_PRINT) {
            Node *next = node->next;
            *node = *node->lhs;
            node->next = next;
            return;
        }
        if (type_is_task(node->lhs->ty) && !checking_explicit_group)
            error_tok(node->tok, Q37("DISCARD", "Await the task, assign it, or start it inside with task.group()", "タスクは await、代入、または with task.group() 内で使用してください"));
        return;
    case ND_IF:
        check_expr(node->cond);
        require_bool(node->cond, QMSG_0206);
        check_stmts(node->then);
        check_stmts(node->els);
        return;
    case ND_WHILE:
        check_expr(node->cond);
        require_bool(node->cond, QMSG_0368);
        check_stmts(node->then);
        return;
    case ND_FOREACH:
        check_foreach(node);
        return;
    case ND_FOR:
        if (node->for_infer) {
            Type start;
            check_expr(node->init->lhs); start = node->init->lhs->ty;
            if (type_is_integer(start)) {
                node->init->var->ty = inferred_range_type(start);
            } else if (type_is_real(start)) error_tok(node->init->lhs->tok, Q37("STEP", "A real counter requires an explicit type and update", "小数の走査では型と更新式を明示してください"));
        }
        if (node->for_unit_step && !type_is_integer(node->init->var->ty))
            error_tok(node->init->var->tok, QMSG_0937);
        if (!is_numeric(node->init->var->ty)) {
            error_tok(node->init->var->tok, QMSG_0188,
                      type_name(node->init->var->ty));
        }
        check_stmt(node->init);
        check_expr(node->cond);
        check_stmt(node->step);
        check_range_step(node, node->init->var->ty, (int)node->val);
        check_for_header(node);
        check_stmts(node->then);
        return;
    case ND_BREAK:
    case ND_CONTINUE:
        return;
    case ND_ASSIGN:
        if (type_is_interface(node->var->ty)) error_tok(node->tok, QMSG_0270);
        if (node->var->is_const || node->var->is_readonly)
            error_tok(node->tok, QMSG_0124);
        check_expected(node->lhs, node->var->ty);
        check_value_transfer(node->lhs);
        node->lhs = coerce(node->lhs, node->var->ty, node->lhs->tok, QMSG_0507);
        if (type_is_array(node->var->ty) && type_is_task(array_base(node->var->ty)))
            check_array_capacity(node->lhs,node->var->ty,node->var->dims);
        if (type_is_array(node->var->ty) && is_const_expr(node->lhs)) {
            validate_const_array(node, eval_const(node->lhs), node->var->dims);
        }
        return;
    case ND_STORE:
        if (check_fullscreen_store(node)) return;
        check_store(node);
        return;
    case ND_RETURN:
        if (cur_func->infer_return && cur_func->ret == TY_NONE) {
            if (node->lhs) {
                check_expr(node->lhs);
                check_value_transfer(node->lhs);
                concrete_only(node->lhs->ty, node->lhs->tok);
                if (node->lhs->ty == TY_NONE || array_base(node->lhs->ty) == TY_ADDR)
                    error_tok(node->lhs->tok, QMSG_0647);
            }
            return;
        }
        if (cur_func->ret == TY_VOID) {
            if(node->lhs){check_expr(node->lhs);if(node->lhs->ty!=TY_VOID)error_tok(node->lhs->tok,QMSG_0366);}
            return;
        }
        if (node->lhs == NULL) {
            error_tok(node->tok, QMSG_0328,
                     cur_func->name_len, cur_func->name, type_name(cur_func->ret));
        }
        check_expected(node->lhs, cur_func->ret);
        check_value_transfer(node->lhs);
        node->lhs = coerce(node->lhs, cur_func->ret, node->lhs->tok, QMSG_0636);
        if (type_is_array(cur_func->ret)) node->lhs = copy_array(node->lhs, cur_func->return_dims, 0);
        if (type_is_model(cur_func->ret)) node->lhs = copy_model(node->lhs);
        return;
    case ND_PRINT:
        check_print(node);
        return;
    default:
        fatal(QMSG_0555);
    }
}

static void check_stmts(Node *list)
{
    Node *node;

    Token *outer_unit_use=implicit_unit_use;
    implicit_unit_use=NULL;
    for (node = list; node != NULL; node = node->next) {
        if(node->kind==ND_DECL && node->lhs && cur_func && !node->var->is_const && !node->var->is_global && !node->var->is_ref)
            node->lhs->net_bind=node->net_bind==2?2:1;
        if (node->kind==ND_DECL && implicit_unit_use && node->var->name_len==1 && *node->var->name=='i')
            error_tok(node->var->tok,Q37("I-CONFLICT","i already denotes math.i on line %d. Qualify it or use an alias",
                                         "%d 行目で i を虚数単位として使用しています。math.i または別名を使用してください"),
                      implicit_unit_use->line);
        check_stmt(node);
        if(node->kind==ND_DECL&&node->var->ty==TY_FIGURE)node->var->is_readonly=1;
        else if(node->kind==ND_DECL && net_owned(node->var->ty)){
            node->var->is_readonly=1;
            if(node->var->ty==TY_DB||node->var->ty==TY_DB_TX){
                int scoped=node->net_bind==2;
                int state=db_flow(node->next,node->var,1,scoped,0);
                if(!scoped&&(state&1))error_tok(node->tok,"%s",diagnostic_japanese?
                    "SQLite 接続を close() するか with を使ってください":"Close the SQLite connection or use with");
            }
            node->next=resource_guard(node);
        }else if(node->kind==ND_DECL && node->net_bind==2 && node->var->ty==TY_FILE){
            if (node->lhs->kind!=ND_BUILTIN || node->lhs->val!=BI_FILE_OPEN)
                error_tok(node->tok,Q39("ESCAPE","Acquire the file with io.file.open",
                        "with では io.file.open でファイルを取得してください"));
            node->next=resource_guard(node);
        }else if(node->kind==ND_DECL && node->net_bind==2)error_tok(node->tok,QMSG_1122);
        if(node->kind==ND_EXPR_STMT && node->lhs && node->lhs->net_method==SO_CLOSE && !node->lhs->net_cleanup)
            socket_after_close(node->next,node->lhs->lhs->var);
    }
    implicit_unit_use=outer_unit_use;
}

#include "../features/functions/generic_functions.inc"
#include "../features/functions/lambda_type.inc"
#include "../modules/module_visibility_type.inc"
#include "return_inference.inc"
#include "../features/tasks/blocking.inc"
#include "../features/tasks/async_type.inc"

static void ensure_const(Var *v)
{
    EnumDef *saved_enum=enum_initial_owner;
    if(v->enum_member){ensure_enum_member(v->enum_member);return;}
    if (v->const_state == 2) return;
    enum_initial_owner=NULL;
    Function *saved_func = cur_func;
    int saved_allow = allow_void;
    if (v->is_global) cur_func = NULL;
    allow_void = 0;
    check_stmt(v->decl);
    cur_func = saved_func;
    allow_void = saved_allow;enum_initial_owner=saved_enum;
}

#include "../core/entry_type.inc"

/* 名前の重なりと main を確かめる */
static void check_names(Ast *ast)
{
    Function *fn;
    Function *other;
    Var *v;
    Var *g;

    check_enum_names(ast);
    validate_module_names(ast);

    for (fn = ast->funcs; fn != NULL; fn = fn->next) {
        if (fn->dll) continue;
        for (other = ast->funcs; other != fn; other = other->next) {
            if (!other->dll && fn->model == other->model && fn->tok->source->module == other->tok->source->module &&
                same_name(fn->name, fn->name_len, other->name, other->name_len)) {
                error_tok(fn->tok, QMSG_0781,
                         fn->name_len, fn->name, other->tok->line);
            }
        }
        g = find_global(fn->tok->source->module, fn->name, fn->name_len);
        if (g != NULL && !fn->model) {
            error_tok(fn->tok, QMSG_0782,
                     fn->name_len, fn->name, g->tok->line);
        }
        for (v = fn->params; v != NULL; v = v->next) {
            g = find_global(fn->tok->source->module, v->name, v->name_len);
            if (g != NULL) {
                error_tok(v->tok, QMSG_0628,
                         v->name_len, v->name, g->tok->line);
            }
        }
        for (v = fn->locals; v != NULL; v = v->next) {
            g = find_global(fn->tok->source->module, v->name, v->name_len);
            if (g != NULL) {
                error_tok(v->tok, QMSG_0009,
                         v->name_len, v->name, g->tok->line);
            }
        }
    }
    select_entry(ast);
}

#include "initialization_flow.inc"
#include "../features/error-handling/recoverable_effects.inc"
#include "../features/file-io/file_close_analysis.inc"
#include "../features/file-io/scoped_file.inc"
#include "../features/interfaces/interfaces_specialize.inc"
#include "recursion_exit.inc"

void typecheck(Ast *ast, Target out_target)
{
    checking_target=out_target;
    Function *fn;

    cur_ast = ast;
    cur_func = NULL;
    allow_void = 0;
    const_check_depth = 0;
    function_check_depth = 0;
    generic_specs = NULL; generic_spec_count = 0;
    check_names(ast);
    resolve_model_types(ast);
    for (Model *m = ast->models; m; m = m->next) {
        if (m->map_key) check_hash_collection_type(m);
        if (m->result_error) check_result_types(m);
        else if (m->tagged_value) check_option_value_type(m->tok, m->tagged_value);
    }
    {Function *f;Var *v;Model *m;ModelField *field;
     for(f=ast->funcs;f;f=f->next){
        if(f->is_lambda&&f->is_template)continue;
        Type base=array_base(f->ret);if(type_is_function(base))check_function_shape(function_signature(base));
        for(v=f->params;v;v=v->next){base=array_base(v->ty);if(type_is_function(base))check_function_shape(function_signature(base));}
        for(v=f->locals;v;v=v->next){base=array_base(v->ty);if(type_is_function(base))check_function_shape(function_signature(base));}
     }
     for(m=ast->models;m;m=m->next)for(field=m->fields;field;field=field->next){Type base=array_base(field->ty);if(type_is_function(base))check_function_shape(function_signature(base));}
     for(v=ast->global_vars;v;v=v->next){Type base=array_base(v->ty);if(type_is_function(base))check_function_shape(function_signature(base));}}
    prepare_builders(ast);
    {EnumDef *e;for(e=ast->enums;e;e=e->next)ensure_enum(e);}
    check_interface_positions(ast);
    { Model *m, *other; Function *f;
      for (m = ast->models; m; m = m->next) {
          if (m->map_key || m->tagged_value) continue;
          for (other = ast->models; other != m; other = other->next)
              if (m->tok->source->module == other->tok->source->module && !strcmp(m->name, other->name)) error_tok(m->tok, QMSG_0444, m->name);
          if (find_global(m->tok->source->module, m->name, (int)strlen(m->name))) error_tok(m->tok, QMSG_0459);
          for (f = ast->funcs; f; f = f->next) if (!f->dll && !f->model && f->tok->source->module == m->tok->source->module && same_name(f->name, f->name_len, m->name, (int)strlen(m->name))) error_tok(m->tok, QMSG_0461);
          check_model_definition(m);
      }
      finish_builders(ast);
      for (m = ast->models; m; m = m->next) visit_default_dependencies(m);
    }

    prepare_model_entry(ast);

    /* ファイル先頭の const（ほかの const から参照されたものは、その時点で計算済み） */
    check_stmts(ast->globals);
    for (Module *mod=ast->modules; mod; mod=mod->next)
        if (mod->ast) for (TypeAlias *a=mod->ast->aliases; a; a=a->all_next)
            check_dims(a->dims);
    check_module_exports(ast);

    for (fn = ast->funcs; fn != NULL; fn = fn->next) {
        Var *param;
        if(fn->is_lambda&&fn->is_template)continue;
        check_dims(fn->return_dims);
        for (param = fn->params; param != NULL; param = param->next) check_dims(param->dims);
    }

    for (fn = ast->funcs; fn != NULL; fn = fn->next) {
        if (fn->is_internal || fn->is_generic) continue;
        ensure_function(fn, fn->tok);
    }
    check_implementations(ast);
    for (fn = ast->funcs; fn; fn = fn->next) if (fn->is_initializer) check_initializer_completion(fn);
    specialize_interfaces(ast);
    check_gui_calls(ast);
    check_scoped_files(ast);
    check_async_program(ast);
    check_transactions(ast);
    check_io_effects(ast);
    check_recursion_exits(ast);
    check_file_closes(ast);
    warn_blocking_calls(ast);
    cur_func = NULL;
}

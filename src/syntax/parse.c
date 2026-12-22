/*
 * 文法（現時点）
 *
 * program  = (import | const_decl | using | function)* EOF
 * import   = "import" path ("of" ident)? ("," path ("of" ident)?)* NEWLINE
 * using    = "using" path ("as" ident)? ("," path ("as" ident)?)* NEWLINE
 * path     = ident ("." ident)*
 * function = (rtype | "auto")? ident "(" params? ")" (";" block | "=" expr NEWLINE)
 * rtype    = type | "void"
 * params   = ("ref" | "view")? (type dimensions | "auto")? ident ("," params)?
 * dimensions = ("[" expr? "]")*
 * block    = NEWLINE INDENT stmt+ DEDENT
 * stmt     = "return" expr? NEWLINE
 *          | "print" "(" print_arg? ("," print_arg)* ("," keyword "=" print_arg)* ")" NEWLINE
 *          | ident "(" args? ")" NEWLINE      （関数呼び出しの文）
 *          | input NEWLINE                    （形に当てはめる input は、失敗すると実行時エラー）
 *          | "if" "(" expr ")" ";" block ("elif" "(" expr ")" ";" block)* ("else" ";" block)?
 *          | "while" "(" expr ")" ";" block
 *          | "for" "(" range_header ")" ";" block
 *          | "break" NEWLINE
 *          | "continue" NEWLINE
 *          | using
 *          | const_decl
 *          | "auto" ident "=" expr NEWLINE
 *          | ident "=" expr NEWLINE          （宣言済みの変数への代入）
 *          | type dimensions ident ("=" expr)? NEWLINE
 *          | postfix update NEWLINE | postfix（配列操作）NEWLINE
 * update   = "=" expr | "+=" expr | "-=" expr | "++" | "--"
 * range_header = shift order type? ident order shift ("," range_step)?
 * range_step   = ident ("++" | "--" | ("+=" | "-=") expr)
 * order        = "<" | "<=" | ">" | ">="
 * const_decl = "const" (type | "auto")? ident "=" expr NEWLINE
 * type     = "int" | "float" | "double" | "bool" | "str" | "char"
 * str      = 文字列リテラル（エスケープと {expr} の埋め込みを含む）
 * expr     = or
 * or       = and ("or" and)*
 * and      = not ("and" not)*
 * not      = ("not" | "!") not | compare
 * compare  = add (cmp_op add)*          （連鎖比較。a < b < c は a < b かつ b < c）
 * cmp_op   = "==" | "!=" | "<" | "<=" | ">" | ">="
 * add      = mul ("+" mul | "-" mul)*
 * mul      = unary ("*" unary | "/" unary | "%" unary)*
 * unary    = ("+" | "-") unary | power
 * power    = postfix ("^" unary)?           （右結合。-2^2 は -(2^2)、2^3^2 は 2^(3^2)）
 * postfix  = primary ("[" (expr | range_header) "]" | "." ("length" | "value" | "addr"))*
 * primary  = num | fnum | "true" | "false" | str | "|" expr "|" | "[" (expr ("," expr)* ","?)? "]"
 *          | ident "." ident "(" args? ")"        （名前空間付きの組み込み関数）
 *          | ("int" | "float" | "double" | "char" | "str") "(" args ")"   （型変換）
 *          | input
 *          | ident "(" args? ")" | ident | "(" expr ")"
 * input    = "input" "(" (str（{入力先} を含む） | ("prompt" "=")? expr)? ")"
 * args     = expr ("," expr)*
 * print_arg = str（{式} の埋め込み可） | expr
 * 標準 io の修飾名・別名も print/input の構文で解析し、参照先を型検査で確認する。
 */

#include "qyc.h"

#include <stdlib.h>
#include <string.h>

static Token *tok;
static Token *statement_start;
static Ast *ast;
static Function *cur_fn;        /* 解析中の関数（ファイル先頭の const の解析中は NULL） */
static Var *visible;        /* 今見えている変数（内側のブロックから外側へ vnext でつながる） */
static int window_depth, canvas_depth, event_loop_depth;
static int loop_depth;      /* 今いるループ（for・while）の深さ */
static int async_group_depth;
static int block_depth;     /* 今いるブロックの深さ（関数の本体が 1） */
static Model *parsing_model;
static Interface *parsing_interface;
static Function *lambda_functions;
static unsigned lambda_sequence;
static Using *local_usings; /* 関数の中で今見えている using */

static Node *expr(void);
static Node *subscript(Node *source, Token *start);
static Node *string_literal(Token *t);
static Node *stmt(void);

/* 変数名などに使えない予約語 */
enum WordKind { ORDINARY, KEYWORD, REMOVED, TYPE };
static const struct { enum WordKind kind; const char *text; } words[] = {
#define WORD(kind, name) {kind, #name},
#include "words.def"
#undef WORD
};

static Node *new_node(NodeKind kind, Token *t)
{
    Node *node;

    node = calloc(1, sizeof(Node));
    if (node == NULL) {
        fatal(QMSG_0437);
    }
    node->async_scope=async_group_depth;
    node->inside_canvas=canvas_depth>0;
    node->kind = kind;
    node->tok = t;
    node->usings = local_usings;
    node->access_model = parsing_model;
    return node;
}

static Node *new_binary(NodeKind kind, Node *lhs, Node *rhs, Token *t)
{
    Node *node;

    node = new_node(kind, t);
    node->lhs = lhs;
    node->rhs = rhs;
    return node;
}

static Node *new_unary(NodeKind kind, Node *operand, Token *t)
{
    Node *node;

    node = new_node(kind, t);
    node->lhs = operand;
    return node;
}

static Node *new_num(long long val, Token *t)
{
    Node *node;

    node = new_node(ND_NUM, t);
    node->val = val;
    return node;
}

/* 現在のトークンが記号・識別子 s と一致するか */
static int equal(Token *t, const char *s)
{
    if (!t || (t->kind != TK_PUNCT && t->kind != TK_IDENT)) {
        return 0;
    }
    return (int)strlen(s) == t->len && strncmp(t->loc, s, (size_t)t->len) == 0;
}

static int consume(const char *s)
{
    if (!equal(tok, s)) {
        return 0;
    }
    tok = tok->next;
    return 1;
}

/* 値の直後に閉じる相手のない | があるときのエラー（|| は 00.21 で廃止） */
static void check_stray_bar(void)
{
    if (!equal(tok, "|")) {
        return;
    }
    if (equal(tok->next, "|") && tok->next->loc == tok->loc + 1) {
        error_tok(tok, QMSG_0379);
    }
    error_tok(tok, QMSG_0387);
}

static void expect(const char *s)
{
    if (!equal(tok, s)) {
        check_stray_bar();
        error_tok(tok, QMSG_0068, s);
    }
    tok = tok->next;
}

static void expect_kind(TokenKind kind, const char *msg)
{
    if (tok->kind != kind) {
        check_stray_bar();
        error_tok(tok, "%s", msg);
    }
    tok = tok->next;
}

/* ---------- 変数 ---------- */

static enum WordKind word_kind(Token *t)
{
    if (t && t->kind == TK_IDENT)
        for (size_t i = 0; i < sizeof(words) / sizeof(*words); ++i)
            if (equal(t, words[i].text)) return words[i].kind;
    return ORDINARY;
}

static int is_keyword(Token *t)
{
    enum WordKind k = word_kind(t);
    return k == KEYWORD || k == REMOVED;
}

static void check_binding(Token *name)
{
    if ((equal(name,"Error") || equal(name,"ErrorCode")) && !name->source->module->builtin)
        error_tok(name, Q39("ERROR-NAME","%.*s is a standard type","%.*s は標準型名です"),name->len,name->loc);
    if (word_kind(name) == TYPE)
        error_tok(name, Q39("NAME", "Cannot declare '%.*s' as a name because it is a type",
                            "%.*s は基本型名のため宣言名に使えません"), name->len, name->loc);
}

static Type parse_function_type(Token *at,Token **end);
static Type parse_parameterized_type(Token *at);
static void skip_type(void);
static int parsing_signature;

/* Look ahead without evaluating a bound or changing the current scope. */
static Token *after_dimensions(Token *t)
{
    while (equal(t, "[")) {
        int depth = 0;
        do {
            if (t->kind == TK_EOF || t->kind == TK_NEWLINE) return t;
            if (equal(t, "[")) depth++;
            else if (equal(t, "]")) depth--;
            t = t->next;
        } while (depth);
    }
    return t;
}
static Type standard_type_name(Token *t)
{
    if (equal(t, "complex_32")) return TY_C32;
    if (equal(t, "complex_64")) return TY_C64;
    if (equal(t, "complex") || equal(t, "complex_128")) return TY_C128;
    if (equal(t, "complex_256")) return TY_C256;
    if (equal(t, "unsigned")) error_tok(t, Q37("TYPE", "Use uint or uint_N", "uint または uint_N を使用してください"));
    if (equal(t,"Void")) error_tok(t, Q37("VOID", "Use void instead of Void", "Void は void と記述してください"));
    if (equal(t, "uint_8")) return TY_U8;
    if (equal(t, "uint_16")) return TY_U16;
    if (equal(t, "uint") || equal(t, "uint_32")) return TY_U32;
    if (equal(t, "uint_64")) return TY_U64;
    if (equal(t, "uint_128")) return TY_U128;
    if (equal(t, "int_8")) return TY_I8;
    if (equal(t, "int_16")) return TY_I16;
    if (equal(t, "int_32")) return TY_I32;
    if (equal(t, "int_64")) return TY_I64;
    if (equal(t, "int_128")) return TY_I128;
    if (equal(t, "half")) return TY_HALF;
    if (equal(t, "quadruple")) return TY_QUAD;
    if (equal(t,"void"))return TY_VOID;
    if (equal(t, "int")) {
        return TY_INT;
    }
    if (equal(t, "float")) {
        return TY_FLOAT;
    }
    if (equal(t, "double")) {
        return TY_DOUBLE;
    }
    if (equal(t, "bool")) {
        return TY_BOOL;
    }
    if (equal(t, "str")) {
        return TY_STR;
    }
    if (equal(t, "char")) {
        return TY_CHAR;
    }
    return TY_NONE;
}

/* Module aliases are visible throughout the source. Local aliases only
 * participate from their declaration to the end of their block. */
static int standard_namespace(Token *name, const char *ns)
{
    if (equal(name, ns)) return 1;
    Using *scope = local_usings;
    int remaining = 0;
    for (Using *u = ast->all_usings; u; u = u->all_next) remaining++;
    while (!equal(name, ns)) {
        if (!remaining--) return 0; /* cyclic aliases are diagnosed by resolve_using */
        Using *u;
        for (u = scope; u; u = u->vnext)
            if (u->alias && u->alias->len == name->len && !memcmp(u->alias->loc, name->loc, name->len)) break;
        if (!u) for (u = ast->usings; u; u = u->next)
            if (u->alias && u->alias->len == name->len && !memcmp(u->alias->loc, name->loc, name->len)) break;
        if (!u || strchr(u->path, '.')) return 0;
        name = u->path_tok;
        scope = u->scope;
    }
    return 1;
}

static int standard_parameterized_head(Token *t)
{
    return t->kind == TK_IDENT && equal(t->next, ".") &&
        (equal(t->next->next, "Map") || equal(t->next->next, "Set") ||
         equal(t->next->next, "Option") || equal(t->next->next, "Result")) &&
        equal(t->next->next->next, "(") && standard_namespace(t, "lib");
}

static const char *parameterized_type_message(Token *name)
{
    if (equal(name, "Map")) return QMSG_1010;
    if (equal(name, "Option")) return QMSG_1027;
    if (equal(name, "Result")) return QMSG_1031;
    return QMSG_1020;
}

static Token *after_parameterized_type(Token *t)
{
    int depth = 1;
    Token *name = t->next->next;
    for (t = t->next->next->next->next; t->kind != TK_EOF; t = t->next) {
        if (equal(t, "(")) depth++;
        if (equal(t, ")") && --depth == 0) return t->next;
    }
    error_tok(t, parameterized_type_message(name));
}

static TypeAlias *type_aliases, *type_groups;
static TypeAlias *type_binding(Token *name);
static ArrayDim *declarator_shape(Token *start);
static ArrayDim *apply_dimensions(Type *ty, const ArrayDim *prefix);
static Type scalar_type(Token *name)
{
    if (name->kind != TK_IDENT) return TY_NONE;
    TypeAlias *a = type_binding(name);
    return a ? (a->dims ? TY_NONE : a->base) : standard_type_name(name);
}

/* Primitive names are contextual, and a qualified path may start with one. */
static int signature_head(Token *at)
{
    Token *end=at->next;
    if (!equal(end,"(")) return 1;
    int depth=0;
    do {
        if (!end || end->kind==TK_EOF || end->kind==TK_NEWLINE) return 0;
        if (equal(end,"(")) depth++;
        if (equal(end,")")) depth--;
        end=end->next;
    } while (depth);
    return equal(after_dimensions(end),"(");
}

static Type type_keyword(Token *t)
{
    TypeAlias *binding = type_binding(t);
    if (binding) return binding->base;
    if (standard_parameterized_head(t)) return parse_parameterized_type(t);
    if (equal(t,"func")) return signature_head(t) ? parse_function_type(t,NULL) : TY_NONE;
    if (!equal(t->next, ".")) {
        Type type = standard_type_name(t);
        if (type != TY_NONE) return type;
    }
    if (t->kind == TK_IDENT && !is_keyword(t)) {
        Token *end = t;
        char *path;
        size_t length;
        while (equal(end->next, ".") && end->next->next->kind == TK_IDENT) end = end->next->next;
        if (!parsing_signature && after_dimensions(end->next)->kind != TK_IDENT) return TY_NONE;
        length = (size_t)(end->loc + end->len - t->loc);
        path = calloc(length + 1, 1);
        if (!path) fatal(QMSG_0592);
        /* Build the path from tokens so spaces around dots are harmless. */
        { Token *part; size_t n = 0;
          for (part = t; ; part = part->next) {
              memcpy(path + n, part->loc, (size_t)part->len); n += (size_t)part->len;
              if (part == end) break;
          }
        }
        { Type ty = named_type(t, path, local_usings); free(path); return ty; }
    }
    return TY_NONE;
}

static Type declaration_type(Token *start)
{
    Token *end = start;
    Type type;
    if (equal(start, "(")) {
        int level = 0;
        do {
            if (end->kind==TK_EOF || end->kind==TK_NEWLINE) return TY_NONE;
            if (equal(end,"(")) level++;
            if (equal(end,")")) level--;
            end=end->next;
        } while (level);
        end=after_dimensions(end);
        return end->kind==TK_IDENT && !is_keyword(end) ? type_keyword(start) : TY_NONE;
    }
    if (start->kind != TK_IDENT) return TY_NONE;
    if (standard_parameterized_head(start)) {
        end = after_dimensions(after_parameterized_type(start));
        return end->kind == TK_IDENT && !is_keyword(end) ? parse_parameterized_type(start) : TY_NONE;
    }
    if (equal(start, "func")) {
        if (!signature_head(start)) return TY_NONE;
        type = parse_function_type(start, &end);
        end = after_dimensions(end);
        return end->kind == TK_IDENT && !is_keyword(end) ? type : TY_NONE;
    }
    if (equal(start, "unsigned")) return standard_type_name(start);
    while (equal(end->next, ".") && end->next->next->kind == TK_IDENT) end = end->next->next;
    end = after_dimensions(end->next);
    if (equal(end, "extern")) error_tok(end, QMSG_0506);
    return end->kind == TK_IDENT && !is_keyword(end) ? type_keyword(start) : TY_NONE;
}

static void skip_type(void)
{
    if (equal(tok, "(")) { tok=type_binding(tok)->end; return; }
    if (standard_parameterized_head(tok)) { tok = after_parameterized_type(tok); return; }
    if(equal(tok,"func")){Token *end;parse_function_type(tok,&end);tok=end;return;}
    if (equal(tok, "unsigned")) standard_type_name(tok);
    tok = tok->next;
    while (equal(tok, ".") && tok->next->kind == TK_IDENT) tok = tok->next->next;
}

static Type type_argument(const char *message)
{
    Token *start = tok;
    Type type = type_keyword(tok);
    if (type == TY_NONE) error_tok(tok, message);
    skip_type();
    for (ArrayDim *dim=declarator_shape(start); dim; dim=dim->next) {
        if (dim->bound) error_tok(dim->tok, message);
        type = array_type(type);
    }
    return type;
}

static Type parse_parameterized_type(Token *at)
{
    Token *saved = tok;
    Type key, value = TY_NONE;
    int option = equal(at->next->next, "Option");
    int result = equal(at->next->next, "Result");
    const char *message = parameterized_type_message(at->next->next);
    tok = at->next->next->next->next;
    if (++parsing_signature > 32) error_tok(at, QMSG_0905);
    key = type_argument(message);
    if (result || equal(at->next->next, "Map")) {
        expect(",");
        value = type_argument(message);
    }
    expect(")");
    parsing_signature--;
    tok = saved;
    if (option || result) return tagged_type_syntax(at, key, value);
    return map_type_syntax(at, key, value);
}

static ArrayDim *read_dimensions(void)
{
    ArrayDim head = {0}, *tail = &head;
    int rank = 0;
    while (equal(tok, "[")) {
        ArrayDim *dim;
        if (++rank > MAX_ARRAY_RANK) error_tok(tok, QMSG_0760, MAX_ARRAY_RANK);
        dim = calloc(1, sizeof(*dim));
        if (!dim) fatal(QMSG_0758);
        dim->tok = tok;
        dim->limit = -1;
        tok = tok->next;
        if (!equal(tok, "]")) dim->bound = expr();
        expect("]");
        tail = tail->next = dim;
    }
    return head.next;
}

/* The shape is part of the type. Each declarator checks its own bounds. */
static ArrayDim *apply_dimensions(Type *ty, const ArrayDim *prefix)
{
    ArrayDim *shape = NULL, **tail = &shape;
    for (; prefix; prefix = prefix->next) {
        ArrayDim *dim = malloc(sizeof(*dim));
        if (!dim) fatal(QMSG_0758);
        *dim = *prefix;
        dim->next = NULL;
        *tail = dim;
        tail = &dim->next;
        *ty = array_type(*ty);
    }
    return shape;
}

static void reject_discard_name(Token *name)
{
    check_binding(name);
    if (equal(name, "_"))
        error_tok(name, Q37("DISCARD", "_ cannot be declared as a name", "_ は名前として宣言できません"));
}

#include "type_aliases.inc"

static ArrayDim *dimensions(Type *ty, const ArrayDim *prefix)
{
    if (equal(tok, "[")) error_tok(tok, Q37("DIMS", "Put array dimensions before the name, e.g. int[] values", "配列の次元は int[] values のように名前の前に記述してください"));
    return apply_dimensions(ty, prefix);
}

static ArrayDim *task_dimensions(Type *type, const ArrayDim *result, const ArrayDim *counts)
{
    for (; result; result = result->next) {
        if (result->bound) error_tok(result->tok, QMSG_0931);
        *type = array_type(*type);
    }
    *type = task_type(*type);
    return dimensions(type, counts);
}

static void parameter_qualifiers(int *ref, int *readonly)
{
    *ref = *readonly = 0;
    if (consume("view")) *ref = *readonly = 1;
    else if (consume("ref")) *ref = 1;
    if (equal(tok,"readonly") || equal(tok,"val")) error_tok(tok, Q37("MODE", "Use view for read-only parameters and omit val", "読み取り専用には view を使い、val は省略してください"));
}

#include "../features/functions/function_values_parse.inc"

static Var *find_var(Token *t)
{
    Var *v;

    for (v = visible; v != NULL; v = v->vnext) {
        if (v->name_len == t->len && strncmp(v->name, t->loc, (size_t)t->len) == 0) {
            return v;
        }
    }
    return NULL;
}

static int similar_local_name(Token *name, Var *candidate)
{
    int i = 0, n = name->len, m = candidate->name_len;
    const char *x = name->loc, *y = candidate->name;
    if (n < 3 || m < 3 || n - m > 1 || m - n > 1) return 0;
    while (i < n && i < m && x[i] == y[i]) i++;
    if (n == m) {
        if (i == n) return 0;
        if (!memcmp(x + i + 1, y + i + 1, (size_t)(n - i - 1))) return 1;
        return i + 1 < n && x[i] == y[i + 1] && x[i + 1] == y[i] &&
            !memcmp(x + i + 2, y + i + 2, (size_t)(n - i - 2));
    }
    if (n > m) return !memcmp(x + i + 1, y + i, (size_t)(m - i));
    return !memcmp(x + i, y + i + 1, (size_t)(n - i));
}

static void undeclared_assignment(Token *name)
{
    Var *candidate;
    for (candidate = visible; candidate; candidate = candidate->vnext) {
        if (similar_local_name(name, candidate)) {
            error_tok_with_note(name, candidate->tok, QMSG_1005, QMSG_1004,
                               name->len, name->loc, candidate->name_len, candidate->name);
        }
    }
    error_tok(name, QMSG_1003, name->len, name->loc);
}

static Var *new_var(Token *t, Type ty)
{
    Var *v;

    if (is_keyword(t)) {
        error_tok(t, QMSG_0506);
    }
    reject_type_collision(t);
    v = calloc(1, sizeof(Var));
    if (v == NULL) {
        fatal(QMSG_0437);
    }
    v->task_scope=async_group_depth;
    v->name = t->loc;
    v->name_len = t->len;
    v->ty = ty;
    v->tok = t;
    v->usings = local_usings;
    return v;
}

static int same_name(Var *v, Token *t)
{
    return v->name_len == t->len && strncmp(v->name, t->loc, (size_t)t->len) == 0;
}

/*
 * 同じブロックの二重宣言は禁止し、明示的な内側の宣言は外側を隠す。
 * const は値をコンパイル時に決めるので、スタックの領域を使わない。
 * 関数の外（cur_fn が NULL）ではファイル先頭の const として登録する。
 * ファイル先頭の const と同じ名前のローカル変数は、型検査で検出する。
 */
static Var *declare_var(Token *t, Type ty, int is_const)
{
    Var *v;
    Var *prev;
    int count;

    if (cur_fn == NULL) {
        for (prev = ast->global_vars; prev != NULL; prev = prev->next) {
            if (same_name(prev, t)) {
                error_tok(t, QMSG_0011, t->len, t->loc, prev->tok->line);
            }
        }
        v = new_var(t, ty);
        v->is_const = 1;
        v->is_global = 1;
        v->next = ast->global_vars;
        ast->global_vars = v;
        return v;
    }

    prev = find_var(t);
    if (prev != NULL && (prev->depth == block_depth ||
        (prev->is_param && (block_depth == (cur_fn->model ? 2 : 1) ||
            (cur_fn->model && equal(t, "this")))))) {
        error_tok(t, QMSG_0011, t->len, t->loc, prev->tok->line);
    }
    v = new_var(t, ty);
    v->is_const = is_const;
    v->depth = block_depth;
    if (!is_const) {
        count = 0;
        for (prev = cur_fn->locals; prev != NULL; prev = prev->next) {
            if (!prev->is_const) {
                count++;
            }
        }
        v->offset = 8 * (count + 1);
    }
    v->next = cur_fn->locals;
    cur_fn->locals = v;
    v->vnext = visible;
    visible = v;
    return v;
}

/* ---------- 式 ---------- */

/* 式の中の文字列リテラル（{式} の埋め込みは print の中だけで使える） */
static Node *string_expr(Token *t)
{
    Node *parts;
    Node *node;

    parts = string_literal(t);
    for (node = parts; node != NULL; node = node->next) {
        if (node->kind != ND_STR) {
            error_tok(t, QMSG_0378);
        }
    }
    node = new_node(ND_STRLIT, t);
    if (parts != NULL) {
        node->str = parts->str;
        node->str_len = parts->str_len;
    }
    return node;
}

/* 隠れたローカル変数（名前を持たないので、ほかの名前と重ならない） */
static Var *hidden_var(Type ty, Token *where)
{
    Var *v;
    Var *prev;
    int count;

    if (cur_fn == NULL) {
        error_tok(where, QMSG_0239);
    }
    v = calloc(1, sizeof(Var));
    if (v == NULL) {
        fatal(QMSG_0437);
    }
    v->name = "";
    v->name_len = 0;
    v->ty = ty;
    v->tok = where;
    count = 0;
    for (prev = cur_fn->locals; prev != NULL; prev = prev->next) {
        if (!prev->is_const) {
            count++;
        }
    }
    v->offset = 8 * (count + 1);
    v->next = cur_fn->locals;
    cur_fn->locals = v;
    return v;
}

/* 文字列リテラルに、\{ でない { があるか */
static int has_placeholder(Token *t)
{
    const char *p;
    const char *end;

    end = t->loc + t->len - 1;
    for (p = t->loc + 1; p < end; p++) {
        if (*p == '\\') {
            p++;
            continue;
        }
        if (*p == '{') {
            return 1;
        }
    }
    return 0;
}

/* ドット区切りの名前。元 Token は診断のために保持する。 */
static char *name_path(void)
{
    char *name = NULL;
    size_t size = 0;
    for (;;) {
        size_t length;
        char *grown;
        if (tok->kind != TK_IDENT || (is_keyword(tok) &&
            !(size != 0 && random_builtin_find(tok->loc, tok->len) >= 0))) {
            error_tok(tok, QMSG_0443);
        }
        length = (size_t)tok->len;
        grown = realloc(name, size + length + 2);
        if (grown == NULL) fatal(QMSG_0587);
        name = grown;
        if (size != 0) name[size++] = '.';
        memcpy(name + size, tok->loc, length);
        size += length;
        name[size] = '\0';
        tok = tok->next;
        if (!consume(".")) break;
    }
    return name;
}

/* A statement can reach io.print through a using alias declared anywhere in
 * the module. Keep the lexical scope for bracket-bearing direct literals and
 * parse them once the call name can be resolved. */
struct PrintLiteral {
    PrintLiteral *next;
    Node *call, *arg;
    Function *function;
    Var *visible;
    TypeAlias *aliases;
    int scope_depth;
};

static Node *defer_print_literal(Node *call, Token *text)
{
    PrintLiteral *literal = calloc(1, sizeof(*literal));
    if (!literal) fatal(QMSG_0437);
    literal->call = call;
    literal->arg = new_node(ND_STRLIT, text);
    literal->function = cur_fn;
    literal->visible = visible;
    literal->aliases = type_aliases;
    literal->scope_depth = block_depth;
    literal->next = ast->print_literals;
    ast->print_literals = literal;
    return literal->arg;
}

/* "(" の後の引数を読み、")" まで進める */
static int same_identifier(Token*,Token*);
static Token *range_step(Node *,Token *,const char *,int);
static void call_args(Node *node)
{
    Node head;
    Node *cur;
    const char *member = node->name ? strrchr(node->name, '.') : NULL;
    int type_option = (node->kind == ND_MODEL_METHOD && (equal(node->tok, "column") || equal(node->tok, "sort") || equal(node->tok, "sort_by"))) ||
        (node->kind == ND_CALL && member && (!strcmp(member + 1, "column") || !strcmp(member + 1, "sort_by")));

    memset(&head, 0, sizeof(head));
    cur = &head;
    if (!equal(tok, ")")) {
        for (;;) {
            Token *name = NULL, *mark;
            Node *arg;
            if (tok->kind == TK_IDENT && equal(tok->next, "=")) {
                name = tok;
                tok = tok->next->next;
            }
            mark = tok;
            if (!name && !node->nargs && node->kind==ND_CALL && scalar_type(tok)!=TY_NONE &&
                equal(tok->next,")") && equal(tok->next->next,".")) {
                /* A type operand is consumed only by the resolved type-info builtin. */
                arg = new_node(ND_VAR,tok);
                arg->numeric_hint=scalar_type(tok);
                arg->name=calloc((size_t)tok->len+1,1);
                if(!arg->name)fatal(QMSG_0835);
                memcpy(arg->name,tok->loc,(size_t)tok->len);
                tok=tok->next;
            } else if (name && equal(name, "type") && type_option) {
                Type type = scalar_type(tok);
                if (type == TY_NONE) error_tok(tok, QMSG_0961);
                arg = new_num(type, tok);
                if (equal(tok, "unsigned")) standard_type_name(tok);
                tok = tok->next;
            } else if (name && equal(name,"type") && ((tok->kind==TK_IDENT && (type_binding(tok) || standard_type_name(tok)!=TY_NONE) && !equal(tok->next,"(")) ||
                       standard_parameterized_head(tok) || (tok->kind==TK_IDENT && equal(tok->next,"[") && equal(tok->next->next,"]")))) {
                parsing_signature++;
                arg=new_num(0,tok);arg->numeric_hint=type_argument(QMSG_0961);
                parsing_signature--;
            } else if (consume("ref") || consume("view")) {
                arg = new_node(ND_REFARG, mark);
                arg->arg_view = equal(mark, "view");
                arg->explicit_ref = !arg->arg_view;
                arg->lhs = expr();
            } else if (consume("val")) {
                error_tok(mark, Q37("MODE", "Omit val for a value argument", "値渡しでは val を省略してください"));
            } else if (!name && node->kind == ND_CALL && node->tok == statement_start && tok->kind == TK_STR &&
                       (equal(tok->next, ")") || equal(tok->next, ",")) &&
                       (memchr(tok->loc, '[', (size_t)tok->len) || memchr(tok->loc, ']', (size_t)tok->len))) {
                arg = defer_print_literal(node, tok);
                tok = tok->next;
            } else if (tok->kind == TK_STR && has_placeholder(tok)) {
                arg = new_node(ND_FORMAT, tok);
                arg->lhs = string_literal(tok);
                tok = tok->next;
            } else {
                arg = expr();
            }
            arg->arg_literal = mark->kind == TK_STR && (equal(mark->next, ")") || equal(mark->next, ","));
            arg->arg_name = name;
            cur = cur->next = arg;
            node->nargs++;
            if(node->nargs==1&&arg->kind==ND_CHAIN&&equal(tok,",")&&tok->next->kind==TK_IDENT){
                Token *op=tok->next->next;
                Node *mid=arg->lhs->rhs;
                /* A plain '=' always starts a named argument, even after a comparison. */
                if (mid->kind == ND_VAR && (equal(op,"++") || equal(op,"--") ||
                                            equal(op,"+=") || equal(op,"-="))) {
                    node->range_update = range_step(node, mid->tok, ")", 1);
                    if(!equal(tok,")"))error_tok(tok,QMSG_0201);
                    break;
                }
            }
            if (!consume(",")) {
                break;
            }
        }
    }
    expect(")");
    node->lhs = head.next;
}

/* x.value・x.addr のような変数の要素か（直後が "(" なら名前空間の関数） */
static int is_member(Token *t)
{
    return t->kind == TK_IDENT && !is_keyword(t) && equal(t->next, ".") &&
           (equal(t->next->next, "value") || equal(t->next->next, "addr")) && !equal(t->next->next->next, "(");
}

/* primary = num | fnum | "true" | "false" | str | ident "(" args? ")" | ident | "(" expr ")" */
#include "../features/functions/lambda_parse.inc"

static Node *primary(void)
{
    Node *node;
    Var *v;
    Token *start;
    char *name;

    if (consume("(")) {
        if(consume(")")){node=new_node(ND_UNIT,tok);node->ty=TY_VOID;return node;}
        node = expr();
        expect(")");
        return node;
    }
    if (consume("{")) {
        Node head = {0}; Node *tail = &head;
        node = new_node(ND_MODEL_INIT, tok);
        while (!equal(tok, "}")) {
            Token *field = tok; Node *item;
            if (field->kind != TK_IDENT || is_keyword(field)) error_tok(field, QMSG_0577);
            tok = tok->next; expect("=");
            item = new_unary(ND_FIELD, expr(), field);
            item->name = calloc((size_t)field->len + 1, 1);
            if (!item->name) fatal(QMSG_0431);
            memcpy(item->name, field->loc, (size_t)field->len);
            tail = tail->next = item; node->nargs++;
            if (!consume(",")) break;
        }
        expect("}"); node->lhs = head.next; return node;
    }
    if (consume("[")) {
        Node head = {0};
        Node *tail = &head;
        node = new_node(ND_ARRAY_LITERAL, tok);
        while (!equal(tok, "]")) {
            tail = tail->next = expr();
            node->nargs++;
            if (!consume(",")) {
                break;
            }
        }
        expect("]");
        node->lhs = head.next;
        return node;
    }
    if(equal(tok,"func")&&equal(tok->next,"("))return lambda_expr();
    if (tok->kind == TK_IMAG) {
        node = new_node(ND_COMPLEX, tok); node->raw_numeric = 1; node->wide = tok->wide;
        tok = tok->next; return node;
    }
    if (tok->kind == TK_NUM) {
        if (tok->wide_ty) { node = new_node(ND_WIDE, tok); node->wide = tok->wide; node->ty = (Type)tok->wide_ty; node->raw_numeric = 1; tok = tok->next; return node; }
        node = new_num(tok->val, tok);
        if (tok->unsigned_literal) node->ty = TY_U64;
        else if (tok->val > INT32_MAX || tok->val < 0) node->ty = TY_I64;
        tok = tok->next;
        return node;
    }
    if (tok->kind == TK_FNUM) {
        node = new_node(ND_FNUM, tok);
        node->fval = tok->fval; node->raw_numeric = 1;
        if (tok->wide_ty) { node->kind = ND_WIDE; node->wide = tok->wide; node->ty = (Type)tok->wide_ty; }
        tok = tok->next;
        return node;
    }
    if (tok->kind == TK_STR) {
        node = string_expr(tok);
        tok = tok->next;
        return node;
    }
    if (equal(tok, "true") || equal(tok, "false")) {
        node = new_node(ND_BOOL, tok);
        node->val = equal(tok, "true");
        tok = tok->next;
        return node;
    }
    if (equal(tok, "none")) {
        node = new_node(ND_NONE, tok);
        tok = tok->next;
        return node;
    }
    if (consume("|")) {
        /* 絶対値：値の位置の | は開き、中の式の後（値の直後）の | は閉じ */
        start = tok;
        node = new_unary(ND_ABS, expr(), start);
        if (!consume("|")) {
            error_tok(tok, QMSG_0728);
        }
        return node;
    }
    if (equal(tok,"unsigned")) standard_type_name(tok);
    if (tok->kind == TK_IDENT && !is_keyword(tok)) {
        start = tok;
        v = find_var(start);
        if(v&&cur_fn&&cur_fn->is_lambda)v=lambda_capture(cur_fn,v);
        if (v != NULL && !equal(start->next, "(")) {
            node = new_node(ND_VAR, start);
            node->var = v;
            tok = tok->next;
            return node;
        }
        name = name_path();
        node = new_node(ND_VAR, start);
        node->name = name;
        if (consume("(")) {
            node->kind = ND_CALL;
            node->var = v;
            if (equal(start->next, "(")) {
                Type type = scalar_type(start);
                int builtin = type_is_integer(type) ? BI_INT : type_is_complex(type) ? BI_COMPLEX :
                    type==TY_FLOAT ? BI_FLOAT : type==TY_DOUBLE ? BI_DOUBLE :
                    type==TY_HALF ? BI_HALF : type==TY_QUAD ? BI_QUAD :
                    type==TY_CHAR ? BI_CHAR : type==TY_STR ? BI_STR : builtin_find(NULL, start);
                if (builtin >= 0) {
                    node->fallback_builtin = builtin + 1;
                    node->cmp_ty = type;
                }
            }
            call_args(node);
        }
        return node;
    }
    error_tok(tok, QMSG_0525);
    return NULL;
}

static Node *unary(void);

/* 後置操作を共通化。受け手を解析した後、添字・length を記述順に連結する。 */
static Node *postfix(void)
{
    Node *node = primary();
    Token *op;
    Token *field;

    for (;;) {
        op = tok;
        if (consume("(")) {
            Node *call=new_node(ND_INVOKE,op);call->rhs=node;call_args(call);node=call;
        } else if (consume("[")) {
            node = subscript(node, op);
            expect("]");
        } else if (consume(".")) {
            field = tok;
            if (field->kind == TK_IDENT && equal(field->next, "(")) {
                Node *method = new_node(ND_MODEL_METHOD, field);
                Node *receiver = node;
                method->name = calloc((size_t)field->len + 1, 1);
                if (!method->name) fatal(QMSG_0835);
                memcpy(method->name, field->loc, (size_t)field->len);
                tok = field->next->next;
                call_args(method);
                method->rhs = method->lhs;
                if (receiver->kind == ND_VAR && receiver->var && receiver->var->ty == TY_WINDOW &&
                    equal(field, "run") && (canvas_depth || event_loop_depth))
                    error_tok(field, QMSG_1081);
                method->lhs = receiver;
                node = method;
            } else if (consume("length")) {
                node = new_unary(ND_LENGTH, node, field);
            } else if (consume("addr")) {
                if (node->kind != ND_VAR) error_tok(field, QMSG_0072);
                node = new_unary(ND_ADDR, node, field);
            } else {
                Node *access;
                if (field->kind != TK_IDENT || is_keyword(field)) error_tok(field, QMSG_0430);
                access = new_unary(ND_FIELD, node, field);
                access->name = calloc((size_t)field->len + 1, 1);
                if (!access->name) fatal(QMSG_0431);
                memcpy(access->name, field->loc, (size_t)field->len);
                tok = tok->next; node = access;
            }
        } else {
            return node;
        }
    }
}

/* power = postfix ("^" unary)? */
static Node *power(void)
{
    Node *node;
    Token *op;

    op = tok;
    if (consume("await")) node = new_unary(ND_AWAIT, postfix(), op);
    else node = postfix();
    op = tok;
    if (consume("^")) {
        return new_binary(ND_POW, node, unary(), op);
    }
    return node;
}

/* unary = ("+" | "-") unary | power */
static Node *unary(void)
{
    Token *start;

    start = tok;
    if (consume("+")) {
        return unary();
    }
    if (consume("bnot")) return new_unary(ND_BIT_NOT, unary(), start);
    if (consume("-")) {

        if (tok->kind == TK_NUM && !tok->wide_ty && (tok->decimal_min || tok->val == INT64_C(2147483648)) && !equal(tok->next, "^")) {
            Node *minimum = new_num(tok->decimal_min ? INT64_MIN : INT32_MIN, start); tok = tok->next; return minimum;
        }
        { Node *operand = unary();
          if ((operand->kind == ND_WIDE && operand->raw_numeric && type_is_integer(operand->ty)) ||
              (operand->kind == ND_NUM && operand->tok->unsigned_literal && !operand->tok->decimal_min)) {
              WideRequest r = {0}; Node *n;
              r.a = operand->kind == ND_WIDE ? operand->wide : (WideBits){(uint64_t)operand->val, 0};
              if (operand->ty == TY_U128 && (r.a.hi > UINT64_C(0x8000000000000000) || (r.a.hi == UINT64_C(0x8000000000000000) && r.a.lo))) error_tok(start, QMSG_0742);
              r.op=W_NEG;r.ty=-128;wide_execute(&r);
              n=new_node(ND_WIDE,start);n->wide=r.out;n->ty=TY_I128;n->raw_numeric=1;return n;
          }
          /* Parentheses and unary + do not change a minimum literal's type. */
          if (operand->kind == ND_NUM && operand->tok->kind == TK_NUM) {
              if (operand->tok->unsigned_literal) {
                  if (!operand->tok->decimal_min) error_tok(operand->tok, QMSG_0743);
                  return new_num(INT64_MIN, start);
              }
              if (operand->val == INT64_C(2147483648)) return new_num(INT32_MIN, start);
          }
          return new_unary(ND_NEG, operand, start);
        }
    }
    return power();
}

/* mul = unary ("*" unary | "/" unary | "%" unary)* */
static Node *mul(void)
{
    Node *node;
    Node *rhs;
    Token *start;

    node = unary();
    for (;;) {
        start = tok;
        if (consume("*")) {
            node = new_binary(ND_MUL, node, unary(), start);
            continue;
        }
        if (consume("/")) {
            rhs = unary();
            if (rhs->kind == ND_NUM && rhs->val == 0) {
                error_tok(start, QMSG_0081);
            }
            node = new_binary(ND_DIV, node, rhs, start);
            continue;
        }
        if (consume("%")) {
            rhs = unary();
            if (rhs->kind == ND_NUM && rhs->val == 0) {
                error_tok(start, QMSG_0080);
            }
            node = new_binary(ND_MOD, node, rhs, start);
            continue;
        }
        return node;
    }
}

/* add = mul ("+" mul | "-" mul)* */
static Node *add(void)
{
    Node *node;
    Token *start;

    node = mul();
    for (;;) {
        start = tok;
        if (consume("+")) {
            node = new_binary(ND_ADD, node, mul(), start);
            continue;
        }
        if (consume("-")) {
            node = new_binary(ND_SUB, node, mul(), start);
            continue;
        }
        return node;
    }
}

static Node *shift(void)
{
    Node *node = add();
    while (equal(tok, "<<") || equal(tok, ">>")) {
        Token *op = tok; NodeKind kind = equal(tok, "<<") ? ND_SHL : ND_SHR;
        tok = tok->next; node = new_binary(kind, node, add(), op);
    }
    return node;
}

static Node *bit_and(void)
{
    Node *node = shift();
    while (equal(tok, "band")) {
        Token *op = tok;
        tok = tok->next;
        node = new_binary(ND_BIT_AND, node, shift(), op);
    }
    return node;
}

static Node *bit_xor(void)
{
    Node *node = bit_and();
    while (equal(tok, "bxor")) {
        Token *op = tok;
        tok = tok->next;
        node = new_binary(ND_BIT_XOR, node, bit_and(), op);
    }
    return node;
}

static Node *bit_or(void)
{
    Node *node = bit_xor();
    while (equal(tok, "bor")) {
        Token *op = tok;
        tok = tok->next;
        node = new_binary(ND_BIT_OR, node, bit_xor(), op);
    }
    return node;
}

static int is_cmp_op(Token *t)
{
    return equal(t, "==") || equal(t, "!=") || equal(t, "<") || equal(t, "<=") || equal(t, ">") || equal(t, ">=");
}

static CmpKind cmp_kind(Token *t)
{
    if (equal(t, "==")) {
        return CMP_EQ;
    }
    if (equal(t, "!=")) {
        return CMP_NE;
    }
    if (equal(t, "<")) {
        return CMP_LT;
    }
    if (equal(t, "<=")) {
        return CMP_LE;
    }
    if (equal(t, ">")) {
        return CMP_GT;
    }
    return CMP_GE;
}

static int order_op(Token *t)
{
    return equal(t, "<") || equal(t, "<=") || equal(t, ">") || equal(t, ">=");
}

static int ascending_op(Token *t)
{
    return equal(t, "<") || equal(t, "<=");
}

static int same_identifier(Token *a, Token *b)
{
    return a->kind == TK_IDENT && a->len == b->len &&
        memcmp(a->loc, b->loc, (size_t)b->len) == 0;
}

/* The increment is constant. The assignment spelling denotes the same step
 * as the corresponding compound assignment. */
static Token *range_step(Node *node, Token *name, const char *end, int ascending)
{
    Token *op;
    if (equal(tok, end)) {
        node->for_unit_step = 1;
        node->inc_sign = ascending ? 1 : -1;
        node->inc = new_num(1, name);
        return name;
    }
    expect(",");
    if (!same_identifier(tok, name)) error_tok(tok, QMSG_1009, name->len, name->loc);
    tok = tok->next;
    op = tok;
    if (consume("++") || consume("--")) {
        node->inc_sign = equal(op, "++") ? 1 : -1;
        node->inc = new_num(1, op);
        return op;
    }
    if (equal(tok, "="))
        error_tok(op, Q37("STEP", "Use += or -= to specify a range step", "範囲の刻みには += または -= を指定してください"));
    if (!consume("+=") && !consume("-="))
        error_tok(op, QMSG_1009, name->len, name->loc);
    node->inc_sign = equal(op, "+=") ? 1 : -1;
    node->inc = expr();
    return op;
}

static Token *slice_counter(Token *t)
{
    int depth = 0, absolute = 0;
    for (; t->kind != TK_EOF && t->kind != TK_NEWLINE; t = t->next) {
        if (equal(t, "(") || equal(t, "[") || equal(t, "{")) depth++;
        else if (equal(t, ")") || equal(t, "]") || equal(t, "}")) {
            if (!depth) return NULL;
            depth--;
        } else if (!depth && equal(t, "|")) absolute = !absolute;
        else if (!depth && !absolute && is_cmp_op(t)) {
            if (!order_op(t)) return NULL;
            t = t->next;
            if (t->kind != TK_IDENT) return NULL;
            if (order_op(t->next)) return t;
            if (t->kind == TK_IDENT && t->next->kind == TK_IDENT && order_op(t->next->next)) return t->next;
            return NULL;
        } else if (!depth && equal(t, ",")) return NULL;
    }
    return NULL;
}

static Node *subscript(Node *source, Token *start)
{
    Token *name = slice_counter(tok), *begin, *end;
    Node *node;
    if (!name) return new_binary(ND_INDEX, source, expr(), start);
    node = new_unary(ND_SLICE, source, start);
    node->rhs = bit_or();
    begin = tok;
    if (!order_op(begin)) error_tok(begin, QMSG_0201);
    tok = tok->next;
    if (tok == name) {
        node->for_infer = 1;
        node->cmp_ty = TY_INT;
    } else {
        node->cmp_ty = type_keyword(tok);
        if (!type_is_integer(node->cmp_ty)) error_tok(tok, QMSG_1008);
    }
    check_binding(name);
    if (is_keyword(name)) error_tok(name, QMSG_0478);
    node->range_name = name;
    Var *outer = find_var(name);
    if (outer) check_range_binding(name, outer, NULL);
    end = name->next;
    if (ascending_op(begin) != ascending_op(end)) error_tok(end, QMSG_0724);
    node->for_open = equal(begin, "<") || equal(begin, ">");
    node->val = cmp_kind(end);
    tok = end->next;
    node->cond = bit_or();
    range_step(node, name, "]", ascending_op(begin));
    return node;
}

/*
 * compare = add (cmp_op add)*
 * 比較は ND_CHAIN にまとめ、比較1つずつを ND_CMP として next でつなぐ。
 * a < b < c では、1つ目の比較の右辺と2つ目の比較の左辺が同じ b を指す（b は1回だけ評価する）。
 */
static Node *compare(void)
{
    Node *first;
    Node *left;
    Node *right;
    Node *chain;
    Node *cmp;
    Node head;
    Node *cur;
    Token *op;

    first = bit_or();
    if (!is_cmp_op(tok)) {
        return first;
    }

    memset(&head, 0, sizeof(head));
    cur = &head;
    left = first;
    chain = new_node(ND_CHAIN, tok);
    while (is_cmp_op(tok)) {
        op = tok;
        tok = tok->next;
        right = bit_or();
        cmp = new_node(ND_CMP, op);
        cmp->val = cmp_kind(op);
        cmp->lhs = left;
        cmp->rhs = right;
        cur = cur->next = cmp;
        left = right;
    }
    chain->lhs = head.next;
    return chain;
}

/* not = ("not" | "!") not | compare */
static Node *logic_not(void)
{
    Token *start;

    start = tok;
    if (consume("not") || consume("!")) {
        return new_unary(ND_NOT, logic_not(), start);
    }
    return compare();
}

/* and = not ("and" not)* */
static Node *logic_and(void)
{
    Node *node;
    Token *start;

    node = logic_not();
    for (;;) {
        start = tok;
        if (consume("and")) {
            node = new_binary(ND_AND, node, logic_not(), start);
            continue;
        }
        return node;
    }
}

static Node *logic_xor(void)
{
    Node *node = logic_and();
    while (equal(tok, "xor")) {
        Token *op = tok; tok = tok->next; node = new_binary(ND_XOR, node, logic_and(), op);
    }
    return node;
}

/* or = xor ("or" xor)* */
static Node *logic_or(void)
{
    Node *node;
    Token *start;

    node = logic_xor();
    for (;;) {
        start = tok;
        if (consume("or")) {
            node = new_binary(ND_OR, node, logic_xor(), start);
            continue;
        }
        return node;
    }
}

/* expr = or */
static Node *expr(void)
{
    return logic_or();
}

/* 文字列の中の位置を列番号に直す */
static int col_in(Token *t, const char *p)
{
    return t->col + (int)(p - t->loc);
}

/* ここまでの固定部分を ND_STR にして list の末尾に追加する */
static Node *flush_literal(Node *cur, Buffer *lit, Token *t)
{
    Node *node;

    if (lit->len == 0) {
        return cur;
    }
    node = new_node(ND_STR, t);
    node->str = malloc(lit->len);
    if (node->str == NULL) {
        fatal(QMSG_0437);
    }
    memcpy(node->str, lit->data, lit->len);
    node->str_len = (int)lit->len;
    lit->len = 0;
    cur->next = node;
    return node;
}

static char escape_char(Token *t, const char *p)
{
    switch (p[1]) {
    case 'n':
        return '\n';
    case 't':
        return '\t';
    case 'r':
        return '\r';
    case '0':
        return '\0';
    case '\\':
    case '"':
    case '\'':
    case '{':
    case '}':
        return p[1];
    default:
        error_at(t->line, col_in(t, p), QMSG_0519);
        return 0;
    }
}

/* {式} の中身を式として解析する */
#include "../features/text/presentation_parse.inc"

static Node *embedded_expr(Token *t, const char *open, const char *close)
{
    Token *saved;
    Node *node;
    const char *line_start;

    const char *p, *colon = NULL; int depth = 0; char quote = 0;
    for (p = open + 1; p < close; p++) {
        if (*p == '\\' && p + 1 < close) { p++; continue; }
        if (quote) { if (*p == quote) quote = 0; continue; }
        if (*p == '\'' || *p == '"') { quote = *p; continue; }
        if (*p == '(' || *p == '[' || *p == '{') depth++;
        else if (*p == ')' || *p == ']' || *p == '}') depth--;
        else if (*p == ':' && !depth) { colon = p; break; }
    }
    Presentation *presentation=NULL;Token *format_tok=NULL;
    if (colon) {
        const char *finish=close;
        p=colon+1;
        while(p<finish&&(*p==' '||*p=='\t'))p++;
        while(finish>p&&(finish[-1]==' '||finish[-1]=='\t'))finish--;
        format_tok=calloc(1,sizeof(*format_tok));if(!format_tok)fatal(QMSG_0450);
        *format_tok=*t;format_tok->loc=colon;format_tok->col=col_in(t,colon);format_tok->len=(int)(finish-colon);
        if(finish-p==2&&p[0]=='0'&&strchr("bodx",p[1]))
            error_tok(format_tok, Q37("BASE", "Use #b, #o, #d or #x", "基数には #b、#o、#d、#x を使用してください"));
        else presentation=parse_presentation(p,finish,format_tok);
    }
    line_start = t->loc - (t->col - 1);
    saved = tok;
    tok = tokenize_fragment(open + 1, colon ? colon : close, t->line, line_start);
    if (tok->kind == TK_EOF) {
        error_at(t->line, col_in(t, open), QMSG_0376);
    }
    node = expr();
    if (tok->kind != TK_EOF) {
        error_tok(tok, QMSG_0594);
    }
    tok = saved;
    node->presentation=presentation;node->format_tok=format_tok;
    return node;
}

/*
 * 文字列リテラルを、固定部分（ND_STR）と埋め込みの式の並びに分解する。
 * 並びは next でつながり、先頭を返す（空文字列なら NULL）。
 */
static Node *string_literal(Token *t)
{
    Node head;
    Node *cur;
    Buffer lit;
    const char *p;
    const char *end;
    const char *close;

    memset(&head, 0, sizeof(head));
    cur = &head;
    buf_init(&lit);
    p = t->loc + 1;
    end = t->loc + t->len - 1;

    while (p < end) {
        if (*p == '\\') {
            buf_add_u8(&lit, (uint8_t)escape_char(t, p));
            p += 2;
            continue;
        }
        if (*p == '{') {
            close = interpolation_close(p, end);
            if (!close) {
                error_at(t->line, col_in(t, p), QMSG_0374);
            }
            cur = flush_literal(cur, &lit, t);
            cur->next = embedded_expr(t, p, close);
            cur = cur->next;
            p = close + 1;
            continue;
        }
        buf_add_u8(&lit, (uint8_t)*p);
        p++;
    }
    flush_literal(cur, &lit, t);
    buf_free(&lit);
    return head.next;
}

#include "../features/text/print_math_parse.inc"

/* type ident ("=" expr)? NEWLINE（is_const なら "const" の後。初期値は必須） */
static Node *declaration_ref(Token *start, int is_const, int is_ref, int try_header);

static Node *declaration(Token *start, int is_const)
{
    return declaration_ref(start, is_const, 0, 0);
}

/* ref 型 名前 (= 場所)?：別の変数の場所を使う変数（初期値を省くと何も指さない） */
static Node *declaration_ref(Token *start, int is_const, int is_ref, int try_header)
{
    Node head = {0}, *tail = &head;
    Type base;
    int task_decl = consume("async");
    ArrayDim *counts = task_decl ? read_dimensions() : NULL;
    ArrayDim *type_dims = NULL;
    int short_const = is_const && tok->kind == TK_IDENT && !is_keyword(tok) && equal(tok->next, "=");
    int infer = short_const || equal(tok, "auto");

    Token *type_start=tok;
    base = infer ? TY_NONE : type_keyword(tok);
    if (infer && is_ref) error_tok(tok, QMSG_0100);
    if (!infer && base == TY_NONE) error_tok(tok, QMSG_0593);
    if (!short_const) skip_type();
    if (!infer) type_dims = declarator_shape(type_start);
    do {
        Node *node;
        Token *name = tok;
        Type ty = base;
        ArrayDim *dims;
        if (tok->kind != TK_IDENT || is_keyword(tok))
            error_tok(tok, QMSG_0059, is_const ? QMSG_0615 : QMSG_0610);
        tok = tok->next;
        if (infer && equal(tok, "[")) error_tok(tok, QMSG_0099);
        if (task_decl) {
            if (infer || is_ref || is_const) error_tok(start, QMSG_0858);
            dims = task_dimensions(&ty, type_dims, counts);
        } else {
            dims = infer ? NULL : dimensions(&ty, type_dims);
        }
        node = new_node(ND_DECL, tail == &head ? start : name);
        if (consume("=")) node->lhs = expr();
        else if (try_header) error_tok(tok, QMSG_0940);
        else if (infer) error_tok(tok, QMSG_0097);
        else if (is_const) error_tok(tok, QMSG_0125);
        /* Publish each binding after its initializer, before the next item. */
        node->var = declare_var(name, ty, is_const);
        node->var->dims = dims; node->var->decl = node;
        node->var->is_ref = is_ref; node->var->is_inferred = infer;
        tail = tail->next = node;
    } while (!try_header && consume(","));
    if (try_header) {
        if (equal(tok, ",")) error_tok(tok, QMSG_0941);
    } else {
        expect_kind(TK_NEWLINE, QMSG_0668);
    }
    return head.next;
}

static int is_update_op(Token *t)
{
    return equal(t,"*=")||equal(t,"/=")||equal(t,"%=")||equal(t, "=") || equal(t, "+=") || equal(t, "-=") || equal(t, "++") || equal(t, "--");
}

/*
 * 変数の更新（改行は読まない）
 *   = expr / += expr / -= expr / ++ / --
 * += などは「変数 = 変数 + 式」の形の ND_ASSIGN にする。
 */
static Node *update(Token *name)
{
    Node *node;
    Node *read;
    Node *amount;
    Token *op;
    Var *v;

    v = find_var(name);
    if (v == NULL) {
        if (name->next == tok && equal(tok, "=")) undeclared_assignment(name);
        error_tok(name, QMSG_0608, name->len, name->loc);
    }
    if (v->is_const) {
        error_tok(name, QMSG_0612, name->len, name->loc);
    }
    node = new_node(ND_ASSIGN, name);
    node->var = v;
    read = new_node(ND_VAR, name);
    read->var = v;
    op = tok;

    if (consume("=")) {
        node->lhs = expr();
    } else if (consume("++")) {
        amount = new_num(1, op);
        node->lhs = new_binary(ND_ADD, read, amount, op);
    } else if (consume("--")) {
        amount = new_num(1, op);
        node->lhs = new_binary(ND_SUB, read, amount, op);
    } else if (consume("+=")) {
        amount = expr();
        node->lhs = new_binary(ND_ADD, read, amount, op);
    } else if (consume("-=")) {
        amount = expr();
        node->lhs = new_binary(ND_SUB, read, amount, op);
    } else if(equal(tok,"*=")||equal(tok,"/=")||equal(tok,"%=")){
        NodeKind kind=equal(tok,"*=")?ND_MUL:equal(tok,"/=")?ND_DIV:ND_MOD;
        tok=tok->next;amount=expr();node->lhs=new_binary(kind,read,amount,op);
    } else {
        error_tok(tok, QMSG_0082);
    }
    return node;
}

/* ident update NEWLINE */
static Node *assignment(void)
{
    Node *node;
    Token *name;

    name = tok;
    tok = tok->next;
    node = update(name);
    expect_kind(TK_NEWLINE, QMSG_0668);
    return node;
}

/* using path [as alias]：対象の解決は全モジュールの解析後に行う。 */
static Using *using_list(Token *start)
{
    Using head = {0};
    Using *tail = &head;
    Using *scope = local_usings;
    for (;;) {
        Using *u = calloc(1, sizeof(Using));
        if (u == NULL) fatal(QMSG_0365);
        u->path_tok = tok;
        u->tok = start;
        u->path = name_path();
        u->target_builtin = -1;
        u->scope = scope;
        u->locals = visible;
        if (consume("as")) {
            if (tok->kind != TK_IDENT || is_keyword(tok)) {
                if (equal(tok,"func")) error_tok(tok,Q37("ALIAS","Write using Type as Name","using 型 as 名前 と記述してください"));
                error_tok(tok, QMSG_0096);
            }
            reject_type_collision(tok);
            u->alias = tok;
            tok = tok->next;
        }
        if (equal(tok, "(")) {
            error_tok(tok, QMSG_0361);
        }
        u->all_next = ast->all_usings;
        ast->all_usings = u;
        tail = tail->next = u;
        u->vnext = scope;
        scope = u;
        if (!consume(",")) break;
    }
    expect_kind(TK_NEWLINE, QMSG_0668);
    return head.next;
}

static void import_list(Token *start)
{
    ModuleImport **tail = &ast->imports;
    while (*tail != NULL) tail = &(*tail)->next;
    for (;;) {
        ModuleImport *item = calloc(1, sizeof(ModuleImport));
        if (item == NULL) fatal(QMSG_0213);
        item->tok = start;
        item->name = name_path();
        size_t length = strlen(item->name);
        if (length > 4 && strcmp(item->name + length - 4, ".dll") == 0) {
            item->dll_name = item->name;
            item->name = calloc(length - 3, 1);
            if (!item->name) fatal(QMSG_0437);
            memcpy(item->name, item->dll_name, length - 4);
        }
        if (consume("of")) {
            if (tok->kind != TK_IDENT || is_keyword(tok)) error_tok(tok, QMSG_1040);
            item->member = tok;
            tok = tok->next;
        }
        *tail = item;
        tail = &item->next;
        if (!consume(",")) break;
    }
    expect_kind(TK_NEWLINE, QMSG_0668);
}

static int window_method(Node *call, const char *name)
{
    return call && call->kind == ND_MODEL_METHOD && !strcmp(call->name, name) &&
           call->lhs->kind == ND_VAR && call->lhs->var && call->lhs->var->ty == TY_WINDOW;
}

/* Recognize the shape early for parsing subsequent event loops. Normal
 * module resolution still checks the actual builtin during type checking. */
static int opens_window(Node *call)
{
    if (!call || call->kind != ND_CALL || call->var) return 0;
    Token *name = call->tok;
    if (equal(name->next, "."))
        return equal(name->next->next, "open") && standard_namespace(name, "gui");
    if (!equal(name,"open")) return 0;
    for (int local = 1; local >= 0; local--) {
        for (Using *u = local ? local_usings : ast->usings; u; u = local ? u->vnext : u->next) {
            Token *module = u->path_tok;
            if (u->alias || !standard_namespace(module, "gui")) continue;
            if (!equal(module->next, ".") || equal(module->next->next, "open")) return 1;
        }
    }
    return 0;
}

static Node *gui_scope(Token *start, Node *call, Var *owner)
{
    Node *scope = new_node(ND_TRY, start);
    Node *open = new_unary(ND_GUI, call, start);
    Node *close = new_node(ND_GUI, start);
    owner->is_readonly = 1;
    open->var = close->var = owner;
    open->val = owner->ty == TY_IMAGE ? GUI_LOAD_IMAGE : owner->ty == TY_CANVAS ? GUI_DRAW : GUI_OPEN;
    close->val = owner->ty == TY_IMAGE ? GUI_RELEASE_IMAGE : owner->ty == TY_CANVAS ? GUI_DISCARD : GUI_CLOSE;
    scope->try_depth = block_depth;
    scope->var = hidden_var(named_type(start, "Error", local_usings), start);
    scope->ref_temp = hidden_var(TY_ADDR, start);
    scope->lhs = new_unary(ND_EXPR_STMT, open, start);
    scope->rhs = new_unary(ND_EXPR_STMT, close, start);
    return scope;
}

/* A local owner guards the remaining statements of its lexical block.
 * No extra indentation or name scope is introduced by the implicit finally. */
static Node *owned_declaration(Node *n)
{
    if (n->kind != ND_DECL || !n->var || n->var->is_ref || n->var->is_const) return NULL;
    Var *v = n->var;
    if (!v->is_inferred && v->ty != TY_IMAGE && v->ty != TY_WINDOW) return NULL;
    if (window_method(n->lhs, "load_image")) {
        if (canvas_depth || v->ty == TY_WINDOW) error_tok(n->tok, QMSG_1079);
        v->ty = TY_IMAGE;
    } else if (opens_window(n->lhs) && v->ty != TY_IMAGE) {
        if (window_depth) error_tok(n->tok, QMSG_1063);
        window_depth++;
        v->ty = TY_WINDOW;
    } else {
        if (!v->is_inferred) error_tok(n->tok, v->ty == TY_IMAGE ? QMSG_1079 : QMSG_1059);
        return NULL;
    }
    v->is_inferred = 0;
    v->decl = NULL;
    return gui_scope(n->tok, n->lhs, v);
}

/*
 * block = NEWLINE INDENT stmt+ DEDENT
 * ブロックの中で宣言した変数は、ブロックの外からは見えない。
 */
static Node *block(const char *indent_msg)
{
    Node *head = NULL, **tail = &head;
    Var *saved = visible;
    TypeAlias *saved_aliases = type_aliases;
    Using *saved_usings = local_usings;
    int windows = window_depth;
    expect_kind(TK_NEWLINE, QMSG_0435);
    expect_kind(TK_INDENT, indent_msg);
    block_depth++;
    while (tok->kind != TK_DEDENT && tok->kind != TK_EOF) {
        for (Node *n = stmt(), *next; n; n = next) {
            next = n->next;
            n->next = NULL;
            Node *scope = owned_declaration(n);
            *tail = scope ? scope : n;
            tail = scope ? &scope->then : &n->next;
        }
    }
    expect_kind(TK_DEDENT, QMSG_0390);
    block_depth--;
    type_aliases = saved_aliases;
    window_depth = windows;
    visible = saved;
    local_usings = saved_usings;
    return head;
}

/* A full header wrapper closes immediately before its terminator/binding.
 * Parenthesized bounds and operands followed by operators remain expressions. */
static int header_wrapped(int binding)
{
    Token *t = tok;
    int depth = 0;
    if (!equal(t, "(")) return 0;
    for (; t->kind != TK_EOF && t->kind != TK_NEWLINE; t = t->next) {
        if (equal(t, "(")) depth++;
        else if (equal(t, ")") && --depth == 0)
            return equal(t->next, ";") || (binding && equal(t->next, "as"));
    }
    return 0;
}

/* "if" expr ";" block ("else" "if" ...)* ("else" ";" block)? */
static Node *if_stmt(Token *start)
{
    Node *node;
    Token *else_if;

    node = new_node(ND_IF, start);
    node->cond = expr();
    expect(";");
    node->then = block(QMSG_0205);

    if (equal(tok, "elif")) {
        else_if = tok; tok = tok->next;
        node->els = if_stmt(else_if);
    } else if (consume("else")) {
        if (equal(tok, "if")) error_tok(tok, Q37("ELIF", "Use elif instead of else if", "else if は elif と記述してください"));
        expect(";");
        node->els = block(QMSG_0138);
    }
    return node;
}

/* "while" "(" expr ")" ";" block */
static Node *while_stmt(Token *start)
{
    Node *node;

    node = new_node(ND_WHILE, start);
    node->cond = expr();
    expect(";");
    loop_depth++;
    node->then = block(QMSG_0367);
    loop_depth--;
    return node;
}

/*
 * "for" "(" 開始値 比較 型? 変数 比較 終了値 "," 増分 ")" ";" block
 *
 * 開始側が < / > なら、開始値をヘッダーの更新で1回進めてから判定する。
 * 左右の比較と更新は同じ方向でなければならない。
 * ループ変数は for の中で新しく宣言する。型省略時は整数の開始値から32bit以上の型を選ぶ。
 * 条件「変数 比較 終了値」は毎周評価する（終了値も毎周評価される）。
 */
static int foreach_header(Token *head)
{
    Token *name = head;
    if (name->kind == TK_IDENT && equal(name->next, ",")) name = name->next->next;
    if (equal(name, "ref")) name = name->next;
    return name->kind == TK_IDENT && equal(name->next, "in");
}

static Var *iteration_var(Token *name, Type type)
{
    return equal(name, "_") ? hidden_var(type, name) : declare_var(name, type, 0);
}

/* in is contextual. Parse the source before introducing either binding. */
static Node *foreach_stmt(Token *start, int wrapped)
{
    Node *node = new_node(ND_FOREACH, start);
    Token *index = NULL, *element;
    Var *saved = visible;
    int ref;

    if (tok->kind == TK_IDENT && equal(tok->next, ",")) {
        index = tok;
        tok = tok->next->next;
    }
    ref = consume("ref");
    element = tok;
    if (is_keyword(element) || (index && is_keyword(index))) error_tok(start, QMSG_0478);
    tok = tok->next;
    expect("in");
    node->lhs = expr();
    if (wrapped) expect(")");
    expect(";");

    block_depth++;
    int frames = window_method(node->lhs, "frames");
    if (frames && node->lhs->nargs) error_tok(start, QMSG_1080);
    if (frames || (node->lhs->kind == ND_VAR && node->lhs->var && node->lhs->var->ty == TY_WINDOW)) {
        if (canvas_depth) error_tok(start, QMSG_1072);
        if (index || ref || event_loop_depth) error_tok(start, QMSG_1061);
        /* Event delivery produces a fresh snapshot on each successful wait. */
        node->kind = ND_WHILE;
        node->cond = new_node(ND_GUI, start);
        node->cond->val = frames ? GUI_FRAMES : GUI_NEXT;
        node->cond->gui_owner=frames?node->lhs->lhs->var:node->lhs->var;
        node->cond->var = iteration_var(element, TY_NONE);
        node->cond->var->is_readonly = 1;
        node->lhs = NULL;
        block_depth--;
        loop_depth++;
        event_loop_depth++;
        node->then = block(QMSG_0200);
        event_loop_depth--;
        loop_depth--;
        visible = saved;
        return node;
    }
    node->foreach_index = index ? iteration_var(index, TY_I64) : hidden_var(TY_I64, start);
    node->foreach_index->is_loop = node->foreach_index->is_readonly = 1;
    node->var = iteration_var(element, TY_NONE);
    node->var->is_readonly = !ref;
    node->var->is_ref = node->var->is_iteration_ref = ref;
    block_depth--;
    loop_depth++;
    node->then = block(QMSG_0200);
    loop_depth--;
    visible = saved;
    return node;
}

static Node *for_stmt(Token *start)
{
    Node *node;
    Node *start_value;
    Node *decl;
    Node *read;
    Node *cmp;
    Node *chain;
    Token *op1;
    Token *op2;
    Token *name;
    Token *step_op;
    Var *saved;
    Var *v;
    Type ty;
    int increasing;
    int explicit_type;
    int wrapped = header_wrapped(0);

    if (wrapped) expect("(");
    if (foreach_header(tok)) return foreach_stmt(start, wrapped);
    node = new_node(ND_FOR, start);
    start_value = bit_or();

    /* 開始側の比較 */
    op1 = tok;
    if (!order_op(op1)) {
        error_tok(op1, QMSG_0201);
    }
    increasing = ascending_op(op1);
    node->for_open = equal(op1, "<") || equal(op1, ">");
    tok = tok->next;

    /* 省略時は一旦 int。型検査で整数の開始値を考慮して確定する。 */
    ty = declaration_type(tok);
    explicit_type = ty != TY_NONE;
    node->for_infer = !explicit_type;
    if (ty != TY_NONE) {
        skip_type();
    } else {
        ty = TY_INT;
    }
    if (tok->kind != TK_IDENT) {
        error_tok(tok, QMSG_0478);
    }
    name = tok;
    Var *outer = find_var(name);
    if (outer) check_range_binding(name, outer, NULL);
    tok = tok->next;

    /* 終了側の比較 */
    op2 = tok;
    if (!order_op(op2)) {
        error_tok(op2, QMSG_0202);
    }
    if (increasing != ascending_op(op2)) {
        error_tok(op2, QMSG_0724);
    }
    tok = tok->next;

    /* Only the body and the update target bind the counter. */
    Node *limit = bit_or();
    step_op = range_step(node, name, wrapped ? ")" : ";", increasing);
    saved = visible;
    block_depth++;                      /* 繰り返しの変数は for 文の中だけで見えるので、1段内側とみなす */
    v = iteration_var(name, ty);
    block_depth--;
    v->is_loop = 1;
    v->depth = block_depth + 1;
    decl = new_node(ND_DECL, name);
    decl->var = v;
    decl->lhs = start_value;

    read = new_node(ND_VAR, name);
    read->var = v;
    cmp = new_node(ND_CMP, op2);
    cmp->val = cmp_kind(op2);
    cmp->lhs = read;
    cmp->rhs = limit;
    chain = new_node(ND_CHAIN, op2);
    chain->lhs = cmp;

    node->step = new_node(ND_ASSIGN, name);
    node->step->var = v;
    read = new_node(ND_VAR, name);
    read->var = v;
    node->step->lhs = new_binary(node->inc_sign > 0 ? ND_ADD : ND_SUB, read, node->inc, step_op);
    if (wrapped) expect(")");
    expect(";");

    node->init = decl;
    node->cond = chain;
    node->val = increasing ? 1 : -1;

    loop_depth++;
    node->then = block(QMSG_0200);
    loop_depth--;
    visible = saved;
    return node;
}

/* "break" NEWLINE ・ "continue" NEWLINE */
static Node *loop_jump(NodeKind kind, Token *start)
{
    const char *name;

    name = kind == ND_BREAK ? "break" : "continue";
    if (loop_depth == 0) {
        error_tok(start, QMSG_0046, name);
    }
    if (equal(tok, "(")) {
        error_tok(tok, QMSG_0023, name, name, name);
    }
    expect_kind(TK_NEWLINE, QMSG_0668);
    return new_node(kind, start);
}

static Node *match_stmt(Token *start)
{
    Node *node=new_node(ND_MATCH,start),**end=&node->then;Var *saved=visible;Using *saved_using=local_usings;
    node->cond=expr();expect(";");
    expect_kind(TK_NEWLINE,QMSG_0295);expect_kind(TK_INDENT,QMSG_0296);
    node->var=hidden_var(TY_NONE,start);
    while(tok->kind!=TK_DEDENT&&tok->kind!=TK_EOF){
        Token *site=tok;
        if(consume("case")){
            Node *arm=new_node(ND_CASE,site),**patterns=&arm->lhs;
            int wrapped = header_wrapped(0);
            if (wrapped) expect("(");
            do{*patterns=expr();patterns=&(*patterns)->next;}while(consume(","));
            if (wrapped) expect(")");
            expect(";");arm->then=block(QMSG_0108);*end=arm;end=&arm->next;
        }else if(consume("else")){
            expect(";");node->els=block(QMSG_0137);
            if(tok->kind!=TK_DEDENT)error_tok(tok,QMSG_0297);
            break;
        }else error_tok(tok,QMSG_0298);
    }
    expect_kind(TK_DEDENT,QMSG_0301);visible=saved;local_usings=saved_using;
    if(!node->then&&!node->els)error_tok(start,QMSG_0302);
    return node;
}

static Node *transaction_stmt(Token *start)
{
    Node *n=new_node(ND_TRANSACTION,start);
    n->try_depth=block_depth;
    n->try_journal=hidden_var(TY_ADDR,start);
    n->try_flag=hidden_var(TY_BOOL,start);
    n->var=hidden_var(named_type(start,"Error",local_usings),start);
    n->ref_temp=hidden_var(TY_ADDR,start);
    if (consume("(")) {
        expect("commit"); expect("="); n->cond=expr(); expect(")");
    } else {
        n->cond=new_node(ND_BOOL,start);
        n->cond->val=1;
    }
    expect(";");
    n->then=block(QMSG_0350);
    return n;
}

static Node *try_stmt(Token *start)
{
    Node *n=new_node(ND_TRY,start), **tail=&n->els;
    Var *entry=visible, *saved;
    int wrapped;
    n->try_depth=block_depth;
    if (!consume("(") || !consume(")") || !equal(tok,";")) {
        if (equal(tok,"true") || equal(tok,"false"))
            error_tok(start,Q39("TRY","Use transaction or transaction(commit=false) inside try()",
                    "try() の中で transaction または transaction(commit=false) を使用してください"));
        error_tok(start,Q39("TRY","Move the operation into the body of try()",
                "処理は try() の本文に記述してください"));
    }
    n->var=hidden_var(named_type(start,"Error",local_usings),start);
    n->ref_temp=hidden_var(TY_ADDR,start);
    expect(";");n->then=block(QMSG_0350);
    visible=entry;
    while(consume("case")) {
        Node *arm=new_node(ND_CASE,start), **values=&arm->lhs;
        arm->tok=tok;
        wrapped = header_wrapped(1);
        if (!wrapped) error_tok(tok,Q39("TRY","Use case(...)","case(...) と記述してください"));
        if (wrapped) expect("(");
        if(!wrapped && equal(tok,"success") && equal(tok->next,";"))
            error_tok(tok,Q37("CASE","Use case(success) for the success branch","成功節は case(success) と記述してください"));
        if(wrapped && equal(tok,"success") && equal(tok->next,")")){
            if(n->els)error_tok(tok,QMSG_0987);
            arm->try_success=1;tok=tok->next;
        }else if(wrapped && equal(tok,"error") && (equal(tok->next,")") || equal(tok->next,"."))){
            error_tok(tok, Q37("CASE", "Use case(code) as error or case() as error", "case(コード) as error または case() as error を使用してください"));
        }else if (!(wrapped && equal(tok,")")) && !equal(tok,";") && !equal(tok,"as"))
            do {*values=expr();values=&(*values)->next;}while(consume(","));
        if (wrapped) expect(")");
        if(arm->try_success && equal(tok,"as"))error_tok(tok,QMSG_0988);
        if(consume("as")){
            Token *name=tok;
            check_binding(name);if(is_keyword(name))error_tok(name,QMSG_0396);
            expect_kind(TK_IDENT,QMSG_0395);
            arm->var=hidden_var(TY_NONE,name);arm->var->name=name->loc;
            arm->var->name_len=name->len;arm->var->is_readonly=1;
        }
        expect(";");saved=visible;
        if(arm->var){arm->var->vnext=visible;visible=arm->var;}
        arm->then=block(QMSG_0108);visible=saved;
        *tail=arm;tail=&arm->next;
    }
    if(consume("finally")){expect(";");n->rhs=block(QMSG_0186);}
    if(!n->els&&!n->rhs)error_tok(start,QMSG_0349);
    return n;
}

static int async_group_header(Token *start)
{
    Token *target = start->next;
    if (equal(target, "with")) return 1;
    if (standard_parameterized_head(target)) return 0;
    if (target->kind != TK_IDENT || is_keyword(target)) return 0;
    while (equal(target->next, ".") && target->next->next->kind == TK_IDENT)
        target = target->next->next;
    return equal(target->next, "(");
}

/* stmt = return 文 | print 文 | if 文 | while 文 | for 文 | break() | continue() | const 定数 | 変数宣言 | 更新 */
/* The owning slot stays zero until the acquisition succeeds. */
static Node *window_scope(Token *start)
{
    Var *saved = visible;
    Node *call = expr();
    int draw = window_method(call, "draw");
    int image = window_method(call, "load_image");
    if ((draw || image) && canvas_depth) error_tok(start, QMSG_1072);
    if (!draw && !image && !opens_window(call)) {
        expect("as");
        Token *name = tok;
        expect_kind(TK_IDENT,QMSG_0395);
        expect(";");
        Node *scope = new_node(ND_TRY,start);
        scope->var=hidden_var(named_type(start,"Error",local_usings),start);
        scope->ref_temp=hidden_var(TY_ADDR,start);
        scope->try_depth=block_depth;
        Node *decl=new_unary(ND_DECL,call,name);
        block_depth++;
        decl->var=declare_var(name,TY_NONE,0);
        block_depth--;
        decl->var->is_inferred=1;
        decl->var->decl=decl;
        decl->net_bind=2;
        scope->then=decl;
        decl->next=block(QMSG_0350);
        visible=saved;
        return scope;
    }
    if (!draw && !image && window_depth) error_tok(start, QMSG_1063);
    if (!consume("as") || is_keyword(tok))
        error_tok(start, draw ? QMSG_1073 : image ? QMSG_1079 : QMSG_1059);
    Token *name = tok;
    expect_kind(TK_IDENT, QMSG_0395);
    expect(";");
    block_depth++;
    Var *owner = declare_var(name, draw ? TY_CANVAS : image ? TY_IMAGE : TY_WINDOW, 0);
    block_depth--;
    Node *scope = gui_scope(start, call, owner);
    if (draw) canvas_depth++;
    else if (!image) window_depth++;
    scope->then = block(QMSG_0350);
    if (draw) {
        Node *present = new_node(ND_GUI, start);
        present->val = GUI_PRESENT;
        present->var = owner;
        Node **tail = &scope->then;
        while (*tail) tail = &(*tail)->next;
        *tail = new_unary(ND_EXPR_STMT, present, start);
        canvas_depth--;
    } else if (!image) window_depth--;
    visible = saved;
    return scope;
}

static Node *stmt(void)
{
    Node *node;
    Token *start;
    Type ty;
    Using *u;

    start = tok;
    if (tok->kind == TK_INDENT) {
        error_tok(tok, QMSG_0511);
    }
    if (equal(tok, "view")) error_tok(tok, QMSG_0922);
    if (consume("pass")) {
        expect_kind(TK_NEWLINE, QMSG_0668);
        return new_node(ND_PASS, start);
    }
    if (consume("return")) {
        node = new_node(ND_RETURN, start);
        if (tok->kind != TK_NEWLINE) {
            node->lhs = expr();         /* void の関数では値を書かない */
        }
        expect_kind(TK_NEWLINE, QMSG_0668);
        return node;
    }
    if (equal(tok, "async") && async_group_header(tok))
        error_tok(tok, Q37("GROUP", "Use with task.group()", "with task.group() を使用してください"));
    if (equal(tok, "with") && async_group_header(tok)) {
        Token *target = tok->next;
        while (equal(target->next,".")) target=target->next->next;
        if (!equal(target,"group")) { tok=tok->next; return window_scope(start); }
        Var *saved=visible;
        tok = tok->next;
        node=new_node(ND_GROUP,start);node->lhs=expr();
        async_group_depth++;
        node->var=hidden_var(TY_GROUP,start);node->var->task_scope=async_group_depth;
        if(consume("as")) {
            Token *name=tok;if(is_keyword(tok))error_tok(tok,QMSG_0396);expect_kind(TK_IDENT,QMSG_0395);
            node->var->name=name->loc;node->var->name_len=name->len;node->var->is_readonly=1;
            node->var->vnext=visible;visible=node->var;
        }
        expect(";");node->then=block(QMSG_0350);visible=saved;async_group_depth--;return node;
    }
    if (consume("with")) return window_scope(start);
    if (consume("try")) return try_stmt(start);
    if (equal(tok,"transaction") && (equal(tok->next,";") ||
        (equal(tok->next,"(") && equal(tok->next->next,"commit") && equal(tok->next->next->next,"=")))) {
        tok=tok->next;
        return transaction_stmt(start);
    }
    if (consume("throw")) {
        node=new_node(ND_THROW,start);expect(";");
        expect_kind(TK_NEWLINE,QMSG_0336);return node;
    }
    if(equal(tok,"case")||equal(tok,"finally"))error_tok(tok,QMSG_0621);
    if (consume("match")) return match_stmt(start);
    if (consume("if")) {
        return if_stmt(start);
    }
    if (consume("while")) {
        return while_stmt(start);
    }
    if (consume("for")) {
        return for_stmt(start);
    }
    if (consume("break")) {
        return loop_jump(ND_BREAK, start);
    }
    if (consume("continue")) {
        return loop_jump(ND_CONTINUE, start);
    }
    if (equal(tok, "elif")) error_tok(tok, QMSG_0919);
    if (equal(tok, "else")) {
        error_tok(tok, QMSG_0136);
    }
    if (consume("const")) {
        return declaration(start, 1);
    }
    if (equal(tok, "ref") && (equal(tok->next, "auto") || declaration_type(tok->next) != TY_NONE)) {
        tok = tok->next;
        return declaration_ref(start, 0, 1, 0);
    }
    if (is_member(tok) && equal(tok->next->next, "addr") && equal(tok->next->next->next, "=")) {
        /* p.addr = 場所：ref の変数の指す先を変える */
        Token *name = tok;
        node = new_node(ND_ADDR_ASSIGN, name);
        node->var = find_var(name);
        if (node->var == NULL) {
            error_tok(name, QMSG_0608, name->len, name->loc);
        }
        tok = tok->next->next->next->next;
        node->lhs = expr();
        expect_kind(TK_NEWLINE, QMSG_0668);
        return node;
    }
    if (consume("using")) {
        /* 関数の中の using：書いた位置から、そのブロックの終わりまで有効 */
        if (alias_declaration(tok)) {
            TypeAlias *a=register_alias(tok);
            resolve_alias(a);
            return new_node(ND_PASS,start);
        }
        node = new_node(ND_USING, start);
        node->using_ref = using_list(start);
        for (u = node->using_ref; u != NULL; u = u->next) {
            u->vnext = local_usings;
            local_usings = u;
        }
        return node;
    }
    if(equal(tok,"io")&&equal(tok->next,".")&&equal(tok->next->next,"sqlite")&&
       equal(tok->next->next->next,".")&&equal(tok->next->next->next->next,"Connection")){
        tok=tok->next->next->next->next->next;Token *name=tok;expect_kind(TK_IDENT,QMSG_0395);expect("=");
        node=new_unary(ND_DECL,expr(),start);expect_kind(TK_NEWLINE,QMSG_0668);
        node->var=declare_var(name,TY_DB,0);node->var->decl=node;return node;
    }
    if(equal(tok,"net") && equal(tok->next,".") && (equal(tok->next->next,"tcp") || equal(tok->next->next,"udp") || equal(tok->next->next,"ws") || equal(tok->next->next,"http")) &&
       equal(tok->next->next->next,".")){
        Token *type=tok->next->next->next->next;
        Type ty=equal(tok->next->next,"http")?(equal(type,"Server")?TY_SERVER:equal(type,"Exchange")?TY_EXCHANGE:TY_NONE):
                equal(tok->next->next,"ws")?(equal(type,"Connection")?TY_WS:TY_NONE):
                equal(tok->next->next,"udp")?(equal(type,"Socket")?TY_UDP:TY_NONE):equal(type,"Stream")?TY_STREAM:equal(type,"Listener")?TY_LISTENER:TY_NONE;
        if(ty){
            tok=type->next;
            Token *name=tok;
            expect_kind(TK_IDENT,QMSG_0395);expect("=");
            node=new_unary(ND_DECL,expr(),start);
            expect_kind(TK_NEWLINE,QMSG_0668);
            node->var=declare_var(name,ty,0);node->var->decl=node;
            return node;
        }
    }
    if (tok->kind==TK_IDENT && equal(tok->next,".") && standard_namespace(tok,"gui")) {
        Type ui=TY_NONE;
#define WIDGET(n) if (equal(tok->next->next,#n)) ui=TY_UI_##n;
#include "../features/gui/gui_types.def"
#undef WIDGET
        if (ui) {
            tok=tok->next->next->next;
            Token *id=tok;
            expect_kind(TK_IDENT,QMSG_0395); expect("=");
            node=new_unary(ND_DECL,expr(),start);
            expect_kind(TK_NEWLINE,QMSG_0668);
            node->var=declare_var(id,ui,0); node->var->decl=node;
            return node;
        }
    }
    if (equal(tok, "auto") || equal(tok, "async")) return declaration(start, 0);
    if (equal(tok, "await")) {
        node = new_unary(ND_EXPR_STMT, expr(), start);
        expect_kind(TK_NEWLINE, QMSG_0668); return node;
    }
    if (tok->kind == TK_IDENT && equal(tok->next, ".") &&
        (equal(tok->next->next, "Window") || equal(tok->next->next, "Image")) &&
        standard_namespace(tok, "gui")) {
        Type owner = equal(tok->next->next, "Image") ? TY_IMAGE : TY_WINDOW;
        tok = tok->next->next->next;
        Token *name = tok;
        expect_kind(TK_IDENT, QMSG_0395);
        expect("=");
        node = new_unary(ND_DECL, expr(), start);
        expect_kind(TK_NEWLINE, QMSG_0668);
        node->var = declare_var(name, owner, 0);
        return node;
    }
    ty = declaration_type(tok);
    if (ty != TY_NONE) {
        return declaration(start, 0);
    }
    if (tok->kind == TK_IDENT && !is_keyword(tok) && is_update_op(tok->next)) {
        return assignment();
    }
    if ((tok->kind == TK_IDENT && !is_keyword(tok)) || equal(tok, "(")) {
        Token *saved_start = statement_start;
        statement_start = tok;
        while (equal(statement_start, "(")) statement_start = statement_start->next;
        Node *target = expr();
        statement_start = saved_start;
        if (is_update_op(tok)) {
            node = new_node(ND_STORE, tok);
            node->lhs = target;
            if (consume("=")) node->val = UPDATE_SET;
            else if (consume("+=")) node->val = UPDATE_ADD;
            else if (consume("-=")) node->val = UPDATE_SUB;
            else if(consume("*="))node->val=UPDATE_MUL;
            else if(consume("/="))node->val=UPDATE_DIV;
            else if(consume("%="))node->val=UPDATE_MOD;
            else if (consume("++")) node->val = UPDATE_INC;
            else { expect("--"); node->val = UPDATE_DEC; }
            node->rhs = node->val == UPDATE_INC || node->val == UPDATE_DEC ? new_num(1, node->tok) : expr();
        } else {
            if (target->kind != ND_INVOKE && target->kind != ND_CALL && target->kind != ND_METHOD && target->kind != ND_MODEL_METHOD && target->kind != ND_INPUT) {
                error_tok(target->tok, QMSG_0388);
            }
            if (target->kind == ND_CALL) target->call_stmt = 1;
            node = new_unary(ND_EXPR_STMT, target, start);
        }
        expect_kind(TK_NEWLINE, QMSG_0668);
        return node;
    }
    error_tok(tok, QMSG_0667);
    return NULL;
}

/* 戻り値の型（void を含む）。型名でなければ TY_NONE */
static Type return_type(Token *t)
{
    return type_keyword(t);
}

/*
 * function = rtype ident "(" params? ")" (";" block | "=" expr NEWLINE)
 * 「= 式」の形（数式形式）は、本体が return 式 だけのブロックと同じ意味になる。
 * 引数は呼び出し側が左から順に積むので、i 番目（0 始まり）は [rbp + 16 + 8 * (n - 1 - i)] にある。
 */
static Function *function_def(int is_readonly, int external)
{
    Function *fn;
    Var head;
    Var *cur;
    Var *v;
    Var *p;
    Token *name;
    Token *start;
    Type ty;
    int i;
    int count;
    if (external && equal(tok, "async")) error_tok(tok, QMSG_1055);
    int async_fn = consume("async");
    ArrayDim *return_shape = NULL;
    int omitted = tok->kind == TK_IDENT && !is_keyword(tok) && equal(tok->next, "(");

    fn = calloc(1, sizeof(Function));
    if (fn == NULL) {
        fatal(QMSG_0437);
    }
    fn->is_async = async_fn;
    if (async_fn && (parsing_interface || (parsing_model && !is_readonly)))
        error_tok(tok, Q37("ASYNC-METHOD", "Only const model methods other than init and main can be async", "非同期メソッドは init と main 以外の const メソッドに限ります"));
    fn->is_readonly = is_readonly;
    fn->infer_return = omitted || equal(tok, "auto");
    Token *return_start=tok;
    fn->ret = fn->infer_return ? TY_NONE : return_type(tok);
    if (fn->ret == TY_NONE && !fn->infer_return) {
        error_tok(tok, QMSG_0413);
    }
    if (!omitted) skip_type();
    if (!fn->infer_return) return_shape = declarator_shape(return_start);
    if (async_fn) for (ArrayDim *d=return_shape; d; d=d->next)
        if (d->bound) error_tok(d->tok, QMSG_0931);
    if (tok->kind != TK_IDENT || is_keyword(tok)) {
        error_tok(tok, QMSG_0790);
    }
    if (!parsing_model && !parsing_interface) reject_type_collision(tok);
    else reject_discard_name(tok);
    if (external) {
        Token *last = tok;
        while (equal(last->next, ".") && last->next->next->kind == TK_IDENT)
            last = last->next->next;
        if (last == tok) error_tok(tok, QMSG_1041);
        char *path = name_path();
        *strrchr(path, '.') = '\0';
        fn->extern_namespace = path;
        tok = last;
    }
    name = tok;
    if (async_fn && parsing_model && (equal(name, "init") || equal(name, "main")))
        error_tok(tok, Q37("ASYNC-METHOD", "Only const model methods other than init and main can be async", "非同期メソッドは init と main 以外の const メソッドに限ります"));
    fn->model = parsing_model;
    fn->contract = parsing_interface;
    if (parsing_interface && fn->infer_return)
        error_tok(name, QMSG_0252);
    if (parsing_interface && equal(name, "init")) error_tok(name, QMSG_0246);
    fn->is_initializer = parsing_model && equal(name, "init");
    if (fn->is_initializer && (is_readonly || (fn->ret != TY_VOID && fn->ret != TY_BOOL)))
        error_tok(name, QMSG_0227);
    fn->name = name->loc;
    fn->name_len = name->len;
    fn->tok = name;
    tok = tok->next;

    cur_fn = fn;
    async_group_depth=0;
    visible = NULL;
    loop_depth = 0;
    block_depth = parsing_model ? 1 : 0;
    local_usings = NULL;

    /* 引数 */
    expect("(");
    memset(&head, 0, sizeof(head));
    cur = &head;
    if (parsing_model || parsing_interface) {
        Token *self = calloc(1, sizeof(*self));
        if (!self) fatal(QMSG_0334);
        *self = *name; self->loc = "this"; self->len = 4;
        v = new_var(self, parsing_model ? parsing_model->ty : parsing_interface->ty); v->is_param = 1; v->is_ref = !async_fn; v->is_readonly = is_readonly;
        cur = cur->next = v; fn->param_count++;
    }
    if (equal(tok,"void")&&equal(tok->next,")")) tok=tok->next;
    if (!equal(tok, ")")) {
        for (;;) {
            int param_ref = 0, param_readonly = 0, param_infer, param_omitted;
            int task_param = consume("async");
            ArrayDim *counts = task_param ? read_dimensions() : NULL;
            ArrayDim *param_shape = NULL;
            parameter_qualifiers(&param_ref, &param_readonly);
            param_omitted = tok->kind == TK_IDENT && !is_keyword(tok) && standard_type_name(tok) == TY_NONE &&
                (equal(tok->next, ",") || equal(tok->next, ")") ||
                 (equal(tok->next, "[") && after_dimensions(tok->next)->kind != TK_IDENT));
            param_infer = param_omitted || equal(tok, "auto");
            if (param_infer && (parsing_interface || fn->is_initializer))
                error_tok(tok, QMSG_0251);
            Token *param_start=tok;
            ty = param_infer ? TY_NONE : type_keyword(tok);
            if (!param_infer && ty == TY_NONE) {
                error_tok(tok, QMSG_0630);
            }
            int dll_utf16 = 0;
            if (!param_omitted) skip_type();
            if (external && ty == TY_STR && consume("(")) {
                if (consume("utf16")) dll_utf16 = 1;
                else if (!consume("utf8")) error_tok(tok, QMSG_1052);
                expect(")");
            }
            if (!param_infer) param_shape = declarator_shape(param_start);
            if (tok->kind != TK_IDENT) {
                error_tok(tok, QMSG_0629);
            }
            for (p = head.next; p != NULL; p = p->next) {
                if (same_name(p, tok)) {
                    error_tok(tok, QMSG_0627, tok->len, tok->loc);
                }
            }
            v = new_var(tok, ty);
            v->is_param = 1;
            v->is_ref = param_ref;
            v->is_readonly = param_readonly;
            v->dll_utf16 = dll_utf16;
            v->is_inferred = param_infer;
            if (param_infer) fn->is_generic = fn->is_template = 1;
            cur = cur->next = v;
            fn->param_count++;
            tok = tok->next;
            if (param_infer && equal(tok, "["))
                error_tok(tok, QMSG_0646);
            if (task_param) {
                if (param_infer || param_ref) error_tok(v->tok, QMSG_0860);
                v->dims = task_dimensions(&v->ty, param_shape, counts);
            } else {
                v->dims = dimensions(&v->ty, param_shape);
            }
            if (consume("=")) {
                if (!fn->is_initializer) error_tok(v->tok, QMSG_0693);
                v->default_arg = expr();
            }
            if (fn->is_initializer && v->is_ref) error_tok(v->tok, QMSG_0220);
            if (!consume(",")) {
                break;
            }
        }
    }
    expect(")");
    fn->params = head.next;
    if (fn->infer_return && equal(tok, "["))
        error_tok(tok, QMSG_0638);
    fn->return_dims = dimensions(&fn->ret, return_shape);
    if (fn->is_initializer && fn->return_dims) error_tok(name, QMSG_0222);
    i = 0;
    for (v = fn->params; v != NULL; v = v->next) {
        v->offset = -(16 + 8 * (fn->param_count - 1 - i));
        v->vnext = visible;
        visible = v;
        i++;
    }

    if (external) {
        expect_kind(TK_NEWLINE, QMSG_0668);
        cur_fn = NULL; visible = NULL;
        return fn;
    }
    if (parsing_interface) {
        expect(";");
        expect_kind(TK_NEWLINE, QMSG_0250);
        cur_fn = NULL; visible = NULL; return fn;
    }

    /* 本体：数式形式（= 式）またはブロック */
    start = tok;
    if (consume("=")) {
        if (fn->is_initializer) error_tok(start, QMSG_0226);
        fn->is_math_form = 1;
        fn->body = new_node(ND_RETURN, start);
        fn->body->lhs = expr();
        expect_kind(TK_NEWLINE, QMSG_0656);
    } else {
        if (!equal(tok, ";")) {
            error_tok(tok, QMSG_0788);
        }
        tok = tok->next;
        fn->body = block(QMSG_0789);
    }

    /* スタックに置くのは const 以外のローカル変数だけ（引数は呼び出し側が積む） */
    count = 0;
    for (v = fn->locals; v != NULL; v = v->next) {
        if (!v->is_const) {
            count++;
        }
    }
    fn->stack_size = (count * 8 + 15) / 16 * 16;
    cur_fn = NULL;
    visible = NULL;
    return fn;
}

static EnumDef *enum_def(void)
{
    EnumDef *e=calloc(1,sizeof(*e));EnumMember **end;Token *name;
    if(!e)fatal(QMSG_0165);
    expect("enum");name=tok;
    if(tok->kind!=TK_IDENT||is_keyword(tok))error_tok(tok,QMSG_0154);
    reject_type_collision(tok);
    if (standard_type_name(tok) != TY_NONE) error_tok(tok, QMSG_0932);
    e->tok=tok;e->name=calloc((size_t)tok->len+1,1);if(!e->name)fatal(QMSG_0169);
    memcpy(e->name,tok->loc,(size_t)tok->len);e->ty=enum_type(e);tok=tok->next;
    expect(";");expect_kind(TK_NEWLINE,QMSG_0175);
    expect_kind(TK_INDENT,QMSG_0145);end=&e->members;
    while(tok->kind!=TK_DEDENT&&tok->kind!=TK_EOF){
        EnumMember *m=calloc(1,sizeof(*m));EnumMember *old;
        if(!m)fatal(QMSG_0167);
        if(tok->kind!=TK_IDENT||is_keyword(tok))error_tok(tok,QMSG_0144);
        reject_discard_name(tok);
        m->owner=e;m->tok=tok;m->index=e->count++;m->name=calloc((size_t)tok->len+1,1);
        if(!m->name)fatal(QMSG_0168);
        memcpy(m->name,tok->loc,(size_t)tok->len);
        for(old=e->members;old;old=old->next)if(!strcmp(old->name,m->name))error_tok(tok,QMSG_0143,m->name);
        tok=tok->next;if(consume("="))m->initial=expr();
        m->symbol=calloc(1,sizeof(*m->symbol));if(!m->symbol)fatal(QMSG_0159);
        m->symbol->name=m->name;m->symbol->name_len=(int)strlen(m->name);m->symbol->ty=e->ty;
        m->symbol->is_const=1;m->symbol->is_global=1;m->symbol->tok=m->tok;m->symbol->enum_member=m;
        *end=m;end=&m->next;expect_kind(TK_NEWLINE,QMSG_0151);
    }
    expect_kind(TK_DEDENT,QMSG_0176);
    if(!e->members)error_tok(name,QMSG_0164);
    return e;
}

static int method_qualifier(void)
{
    if (equal(tok,"readonly")) error_tok(tok, Q37("MODE", "Use const for a read-only method", "読み取り専用メソッドは const にしてください"));
    if (!consume("const")) return 0;
    if (equal(tok, "const") || equal(tok, "readonly")) error_tok(tok, QMSG_0532);
    return 1;
}

static Model *model_def(Function **tail)
{
    Model *m = calloc(1, sizeof(*m)); ModelField **fields;
    Token *start;
    if (!m) fatal(QMSG_0458);
    expect("model"); start = tok;
    if (tok->kind != TK_IDENT || is_keyword(tok)) error_tok(tok, QMSG_0460);
    reject_type_collision(tok);
    if (standard_type_name(tok) != TY_NONE) error_tok(tok, QMSG_0932);
    m->tok = tok; m->name = calloc((size_t)tok->len + 1, 1);
    if (!m->name) fatal(QMSG_0462);
    memcpy(m->name, tok->loc, (size_t)tok->len); m->ty = model_type(m);
    tok = tok->next;
    if (consume("implements")) {
        Implementation **end = &m->implements;
        do {
            Implementation *im = calloc(1, sizeof(*im));
            if (!im) fatal(QMSG_0210);
            im->tok = tok;
            if (tok->kind != TK_IDENT || is_keyword(tok)) error_tok(tok, QMSG_0207);
            { char *path = name_path(); im->ty = named_type(im->tok, path, NULL); free(path); }
            *end = im; end = &im->next;
        } while (consume(","));
    }
    expect(";");
    expect_kind(TK_NEWLINE, QMSG_0466);
    expect_kind(TK_INDENT, QMSG_0452);
    fields = &m->fields;
    parsing_model = m;
    while (tok->kind != TK_DEDENT && tok->kind != TK_EOF) {
        Type ty; Token *name; int is_private = 0, is_readonly, inferred;
        Token *shape_start = NULL;
        if (equal(tok, "public") || equal(tok, "private")) {
            is_private = equal(tok, "private"); tok = tok->next;
            if (equal(tok, "public") || equal(tok, "private"))
                error_tok(tok, QMSG_0531);
        }
        is_readonly = method_qualifier();
        if (equal(tok, "readonly") || equal(tok, "public") || equal(tok, "private"))
            error_tok(tok, QMSG_0532);
        if (equal(tok, "async")) {
            (*tail)->next = function_def(is_readonly, 0);
            *tail = (*tail)->next;
            (*tail)->is_private = is_private;
            continue;
        }
        ty = return_type(tok); name = tok;
        inferred = equal(tok, "auto") || (tok->kind == TK_IDENT && !is_keyword(tok) && equal(tok->next, "("));
        if (!inferred) {
            if (ty == TY_NONE) error_tok(tok, QMSG_0448);
            skip_type();
            shape_start = tok;
            tok = after_dimensions(tok);
            if (tok->kind != TK_IDENT || is_keyword(tok)) error_tok(tok, QMSG_0438);
        } else if (equal(tok, "auto") && !(tok->next->kind == TK_IDENT && equal(tok->next->next, "("))) {
            error_tok(tok, QMSG_0449);
        }
        if (inferred || equal(tok->next, "(")) {
            tok = name;
            (*tail)->next = function_def(is_readonly, 0); *tail = (*tail)->next;
            (*tail)->is_private = is_private;
            if ((*tail)->is_initializer) {
                if (is_private) error_tok((*tail)->tok, QMSG_0228);
                if (m->initializer) error_tok((*tail)->tok, QMSG_0217);
                m->initializer = *tail;
            }
        } else {
            Type base = ty;
            ArrayDim *type_dims;
            if (is_readonly) error_tok(name, QMSG_0320);
            tok = shape_start;
            cur_fn = NULL; visible = NULL; local_usings = NULL;
            type_dims = declarator_shape(name);
            do {
                ModelField *f = calloc(1, sizeof(*f));
                if (!f) fatal(QMSG_0429);
                if (tok->kind != TK_IDENT || is_keyword(tok)) error_tok(tok, QMSG_0438);
                reject_discard_name(tok);
                if (equal(tok, "init")) error_tok(tok, QMSG_0229);
                if (equal(tok, "this") || equal(tok, "addr") || equal(tok, "length"))
                    error_tok(tok, QMSG_0335);
                f->model = m; f->is_private = is_private;
                f->tok = tok; f->name = calloc((size_t)tok->len + 1, 1);
                if (!f->name) fatal(QMSG_0431);
                memcpy(f->name, tok->loc, (size_t)tok->len); f->ty = base; f->index = m->field_count++;
                tok = tok->next; f->dims = dimensions(&f->ty, type_dims);
                cur_fn = NULL; visible = NULL; local_usings = NULL;
                if (consume("=")) f->initial = expr();
                *fields = f; fields = &f->next;
            } while (consume(","));
            expect_kind(TK_NEWLINE, QMSG_0432);
        }
    }
    expect_kind(TK_DEDENT, QMSG_0467);
    parsing_model = NULL; (void)start; return m;
}

static Interface *interface_def(void)
{
    Interface *in = calloc(1, sizeof(*in)); Function **end;
    if (!in) fatal(QMSG_0260);
    expect("interface");
    if (tok->kind != TK_IDENT || is_keyword(tok)) error_tok(tok, QMSG_0264);
    reject_type_collision(tok);
    if (standard_type_name(tok) != TY_NONE) error_tok(tok, QMSG_0932);
    in->tok = tok; in->name = calloc((size_t)tok->len + 1, 1);
    if (!in->name) fatal(QMSG_0266);
    memcpy(in->name, tok->loc, (size_t)tok->len); in->ty = interface_type(in);
    tok = tok->next; expect(";");
    expect_kind(TK_NEWLINE, QMSG_0267);
    expect_kind(TK_INDENT, QMSG_0247);
    parsing_interface = in; end = &in->methods;
    while (tok->kind != TK_DEDENT && tok->kind != TK_EOF) {
        int ro;
        if (equal(tok, "private")) error_tok(tok, QMSG_0249);
        consume("public"); ro = method_qualifier();
        *end = function_def(ro, 0); end = &(*end)->next;
    }
    expect_kind(TK_DEDENT, QMSG_0268);
    if (!in->methods) error_tok(in->tok, QMSG_0720);
    parsing_interface = NULL; return in;
}

/* program = (const_decl | function)* EOF */
Ast *parse(Token *t)
{
    Node head;
    Node *cur;
    Function fhead;
    Function *fcur;
    Function **external_tail;
    Using uhead;
    Using *ucur;
    Token *start;

    ast = calloc(1, sizeof(Ast));
    if (ast == NULL) {
        fatal(QMSG_0437);
    }
    tok = t;
    statement_start = NULL;
    external_tail = &ast->externs;
    cur_fn = NULL;
    visible = NULL;
    loop_depth = 0;

    memset(&head, 0, sizeof(head));
    cur = &head;
    memset(&fhead, 0, sizeof(fhead));
    fcur = &fhead;
    memset(&uhead, 0, sizeof(uhead));
    ucur = &uhead;
    local_usings = NULL;
    parsing_model = NULL; parsing_interface = NULL;

    type_aliases = type_groups = NULL;
    parsing_signature = 0;
    /* Collect top-level using declarations before parsing any type syntax.
     * Name resolution and collision checks still run after all modules load. */
    int depth = 0, line_start = 1;
    while (tok->kind != TK_EOF) {
        if (tok->kind == TK_INDENT) depth++;
        if (tok->kind == TK_DEDENT) depth--;
        if (!depth && line_start && equal(tok, "using")) {
            start = tok;
            tok = tok->next;
            if (alias_declaration(tok)) { register_alias(tok); continue; }
            ucur->next = using_list(start);
            while (ucur->next) ucur = ucur->next;
        } else {
            line_start = tok->kind == TK_NEWLINE || tok->kind == TK_DEDENT;
            tok = tok->next;
        }
    }
    /* Bare aliases may refer to another alias declared later in the file. */
    for (int changed=1; changed;) {
        changed=0;
        for (Using **link=&uhead.next; *link;) {
            Using *u=*link;
            if (u->alias && !strchr(u->path,'.') && lookup_alias(u->path_tok)) {
                tok=u->path_tok;
                register_alias(tok);
                *link=u->next;
                Using **all=&ast->all_usings;
                while (*all!=u) all=&(*all)->all_next;
                *all=u->all_next;
                changed=1;
            } else link=&u->next;
        }
    }
    ast->usings = uhead.next;
    for (TypeAlias *a=type_aliases; a; a=a->next) resolve_alias(a);
    tok = t;
    while (tok->kind != TK_EOF) {
        int is_private=0;Token *visibility=NULL;
        if(equal(tok,"public")||equal(tok,"private")){
            visibility=tok;is_private=equal(tok,"private");tok=tok->next;
            if(equal(tok,"public")||equal(tok,"private"))error_tok(tok,QMSG_0531);
            if(equal(tok,"import")||equal(tok,"using"))error_tok(visibility,QMSG_0211);
        }
        if (tok->kind == TK_INDENT) {
            error_tok(tok, QMSG_0511);
        }
        if (equal(tok, "enum")) {
            EnumDef *e=enum_def(),**end=&ast->enums;e->is_private=is_private;
            while(*end)end=&(*end)->next;
            *end=e;continue;
        }
        if (equal(tok, "interface")) {
            Interface *in = interface_def(), **end = &ast->interfaces;
            in->is_private=is_private;
            while (*end) end = &(*end)->next;
            *end = in; continue;
        }
        if (equal(tok, "model")) {
            Model *m = model_def(&fcur); Model **end = &ast->models;
            m->is_private=is_private;
            while (*end) end = &(*end)->next;
            *end = m; continue;
        }
        if (equal(tok, "import")) {
            start = tok;
            tok = tok->next;
            import_list(start);
            continue;
        }
        if (equal(tok, "const")) {
            start = tok;
            tok = tok->next;
            cur->next = declaration(start, 1);
            while (cur->next) {
                cur = cur->next;
                cur->var->is_private = is_private;
            }
            continue;
        }
        if (equal(tok, "using")) {
            while (tok->kind != TK_NEWLINE && tok->kind != TK_EOF) tok = tok->next;
            expect_kind(TK_NEWLINE, QMSG_0668);
            continue;
        }
        if (consume("extern")) {
            if (visibility) error_tok(visibility,QMSG_0211);
            *external_tail = function_def(0, 1);
            external_tail = &(*external_tail)->next;
            continue;
        }
        fcur = fcur->next = function_def(0, 0);
        fcur->is_private=is_private;
    }
    ast->globals = head.next;
    fcur->next=lambda_functions;lambda_functions=NULL;
    ast->funcs = fhead.next;
    return ast;
}

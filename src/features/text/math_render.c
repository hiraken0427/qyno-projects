#include "qyc.h"

#include <stdlib.h>
#include <string.h>

enum { MATH_DEPTH_LIMIT = 64, MATH_SOURCE_LIMIT = 4096, SCRIPT_LIMIT = 6, BOTH_SCRIPTS_LIMIT = 8 };

typedef enum { MATH_TEXT, MATH_GROUP, MATH_BRACKETS, MATH_ROOT, MATH_FRACTION } MathKind;
typedef struct MathPart MathPart;
struct MathPart {
    MathPart *next, *left, *right, *sub, *sup;
    MathKind kind;
    const char *text;
    size_t length;
};

typedef struct {
    Token *where;
    const char *cursor, *end;
} MathParser;

static void math_error(MathParser *p, const char *at, const char *message)
{
    Token site = *p->where;
    site.loc = at;
    site.col += (int)(at - p->where->loc);
    site.len = 1;
    error_tok(&site, message);
}

static int math_letter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int math_space(char c)
{
    return c == ' ' || c == '\t';
}

static void math_skip_space(MathParser *p)
{
    while (p->cursor < p->end && math_space(*p->cursor)) p->cursor++;
}

static MathPart *math_list(MathParser *p, char closing, int depth);

static MathPart *math_group(MathParser *p, int depth)
{
    math_skip_space(p);
    if (p->cursor == p->end || *p->cursor != '{')
        math_error(p, p->cursor, QMSG_0979);
    p->cursor++;
    return math_list(p, '}', depth + 1);
}

typedef struct { const char *name, *display; } MathSymbol;
static const MathSymbol math_symbols[] = {
    {"alpha","α"}, {"beta","β"}, {"gamma","γ"}, {"delta","δ"}, {"epsilon","ε"},
    {"varepsilon","ϵ"}, {"zeta","ζ"}, {"eta","η"}, {"theta","θ"}, {"vartheta","ϑ"},
    {"iota","ι"}, {"kappa","κ"}, {"lambda","λ"}, {"mu","μ"}, {"nu","ν"},
    {"xi","ξ"}, {"omicron","ο"}, {"pi","π"}, {"varpi","ϖ"}, {"rho","ρ"},
    {"varrho","ϱ"}, {"sigma","σ"}, {"varsigma","ς"}, {"tau","τ"}, {"upsilon","υ"},
    {"phi","ϕ"}, {"varphi","φ"}, {"chi","χ"}, {"psi","ψ"}, {"omega","ω"},
    {"Gamma","Γ"}, {"Delta","Δ"}, {"Theta","Θ"}, {"Lambda","Λ"}, {"Xi","Ξ"},
    {"Pi","Π"}, {"Sigma","Σ"}, {"Upsilon","Υ"}, {"Phi","Φ"}, {"Psi","Ψ"}, {"Omega","Ω"},
    {"times","×"}, {"cdot","·"}, {"div","÷"}, {"pm","±"}, {"mp","∓"},
    {"le","≤"}, {"leq","≤"}, {"ge","≥"}, {"geq","≥"}, {"ne","≠"}, {"neq","≠"},
    {"approx","≈"}, {"equiv","≡"}, {"infty","∞"}, {"sum","∑"}, {"prod","∏"},
    {"int","∫"}, {"partial","∂"}, {"nabla","∇"}, {"in","∈"}, {"notin","∉"},
    {"to","→"}, {"rightarrow","→"}, {"leftarrow","←"}, {"ldots","…"}, {"dots","…"}
};

static MathPart *math_atom(MathParser *p, int depth)
{
    const char *start = p->cursor;
    if (depth >= MATH_DEPTH_LIMIT) math_error(p, start, QMSG_0984);
    if (start == p->end || strchr("]}_^", *start)) math_error(p, start, QMSG_0980);
    MathPart *part = calloc(1, sizeof(*part));
    if (!part) fatal(QMSG_0437);
    part->text = start;
    part->length = 1;
    p->cursor++;
    if (*start == '{' || *start == '[') {
        part->kind = *start == '{' ? MATH_GROUP : MATH_BRACKETS;
        part->left = math_list(p, *start == '{' ? '}' : ']', depth + 1);
    } else if (*start == '\\') {
        const char *name = p->cursor;
        while (p->cursor < p->end && math_letter(*p->cursor)) p->cursor++;
        size_t len = (size_t)(p->cursor - name);
        if (len == 4 && memcmp(name, "sqrt", len) == 0) {
            part->kind = MATH_ROOT;
            part->left = math_group(p, depth);
        } else if (len == 4 && memcmp(name, "frac", len) == 0) {
            part->kind = MATH_FRACTION;
            part->left = math_group(p, depth);
            part->right = math_group(p, depth);
        } else if (!len && name < p->end && strchr("{}[]_^%& ", *name)) {
            part->text = p->cursor++;
        } else {
            size_t i;
            for (i = 0; i < sizeof(math_symbols) / sizeof(*math_symbols); i++) {
                if (strlen(math_symbols[i].name) == len && memcmp(math_symbols[i].name, name, len) == 0) {
                    part->text = math_symbols[i].display;
                    part->length = strlen(part->text);
                    break;
                }
            }
            if (i == sizeof(math_symbols) / sizeof(*math_symbols)) math_error(p, start, QMSG_0981);
        }
    } else {
        uint32_t cp;
        if (!utf8_next((const unsigned char *)start, (size_t)(p->end - start), &cp, &part->length))
            math_error(p, start, QMSG_0985);
        p->cursor = start + part->length;
        if (*start == '\t') part->text = " ";
    }
    return part;
}

static MathPart *math_list(MathParser *p, char closing, int depth)
{
    MathPart *head = NULL, **tail = &head;
    while (p->cursor < p->end && *p->cursor != closing) {
        MathPart *part = math_atom(p, depth);
        *tail = part;
        tail = &part->next;
        if (part->kind == MATH_TEXT && part->length == 1 && math_space(part->text[0])) continue;
        for (;;) {
            const char *after = p->cursor;
            math_skip_space(p);
            if (p->cursor == p->end || (*p->cursor != '_' && *p->cursor != '^')) {
                p->cursor = after;
                break;
            }
            const char *marker = p->cursor++;
            MathPart **slot = *marker == '_' ? &part->sub : &part->sup;
            if (*slot) math_error(p, marker, QMSG_0982);
            math_skip_space(p);
            *slot = math_atom(p, depth + 1);
        }
    }
    if (closing) {
        if (p->cursor == p->end) math_error(p, p->cursor, QMSG_0983);
        p->cursor++;
    }
    return head;
}

static void math_free(MathPart *part)
{
    while (part) {
        MathPart *next = part->next;
        math_free(part->left);
        math_free(part->right);
        math_free(part->sub);
        math_free(part->sup);
        free(part);
        part = next;
    }
}

static void append_text(Buffer *out, const char *text)
{
    buf_add(out, (const unsigned char *)text, strlen(text));
}

static void append_buffer(Buffer *out, const Buffer *value)
{
    buf_add(out, value->data, value->len);
}

static void append_spaces(Buffer *out, size_t width)
{
    while (width--) buf_add_u8(out, ' ');
}

static int enclosing_parentheses(const Buffer *text)
{
    if (text->len < 2 || text->data[0] != '(' || text->data[text->len - 1] != ')') return 0;
    int depth = 0;
    for (size_t i = 0; i < text->len; i++) {
        if (text->data[i] == '(') depth++;
        else if (text->data[i] == ')' && --depth == 0) return i + 1 == text->len;
    }
    return 0;
}

static int integral_text(const Buffer *text)
{
    if (text->len == 0) return 0;
    size_t i = text->data[0] == '+' || text->data[0] == '-';
    if (i == text->len) return 0;
    for (; i < text->len; i++) if (text->data[i] < '0' || text->data[i] > '9') return 0;
    return 1;
}

static void put_group(Buffer *out, const Buffer *text, int parentheses)
{
    if (parentheses) buf_add_u8(out, '(');
    append_buffer(out, text);
    if (parentheses) buf_add_u8(out, ')');
}

typedef struct { unsigned char input; const char *sub, *sup; } ScriptSymbol;
static const ScriptSymbol script_symbols[] = {
    {'0',"₀","⁰"}, {'1',"₁","¹"}, {'2',"₂","²"}, {'3',"₃","³"}, {'4',"₄","⁴"},
    {'5',"₅","⁵"}, {'6',"₆","⁶"}, {'7',"₇","⁷"}, {'8',"₈","⁸"}, {'9',"₉","⁹"},
    {'+',"₊","⁺"}, {'-',"₋","⁻"}, {'=',"₌","⁼"}, {'(',"₍","⁽"}, {')',"₎","⁾"},
    {'a',"ₐ","ᵃ"}, {'e',"ₑ","ᵉ"}, {'h',"ₕ","ʰ"}, {'i',"ᵢ","ⁱ"}, {'j',"ⱼ","ʲ"},
    {'k',"ₖ","ᵏ"}, {'l',"ₗ","ˡ"}, {'m',"ₘ","ᵐ"}, {'n',"ₙ","ⁿ"}, {'o',"ₒ","ᵒ"},
    {'p',"ₚ","ᵖ"}, {'r',"ᵣ","ʳ"}, {'s',"ₛ","ˢ"}, {'t',"ₜ","ᵗ"}, {'u',"ᵤ","ᵘ"},
    {'v',"ᵥ","ᵛ"}, {'x',"ₓ","ˣ"},
    {'b',NULL,"ᵇ"}, {'c',NULL,"ᶜ"}, {'d',NULL,"ᵈ"}, {'f',NULL,"ᶠ"},
    {'g',NULL,"ᵍ"}, {'w',NULL,"ʷ"}, {'y',NULL,"ʸ"}, {'z',NULL,"ᶻ"}
};

static int script_text(const MathPart *part, Buffer *text)
{
    for (; part; part = part->next) {
        if (part->sub || part->sup) return 0;
        if (part->kind == MATH_GROUP) {
            if (!script_text(part->left, text)) return 0;
        } else if (part->kind == MATH_TEXT) {
            if (part->length != 1) return 0;
            if (!math_space(part->text[0])) buf_add_u8(text, (uint8_t)part->text[0]);
            if (text->len > SCRIPT_LIMIT) return 0;
        } else return 0;
    }
    return 1;
}

static int small_script(const MathPart *part, Buffer *out, int upper)
{
    Buffer text;
    buf_init(&text);
    int possible = script_text(part, &text), count = (int)text.len;
    int parentheses = count > 1 && !integral_text(&text) && !enclosing_parentheses(&text);
    if (possible && count && count + parentheses * 2 <= SCRIPT_LIMIT) {
        if (parentheses) append_text(out, upper ? "⁽" : "₍");
        for (int i = 0; i < count; i++) {
            size_t j;
            for (j = 0; j < sizeof(script_symbols) / sizeof(*script_symbols); j++)
                if (script_symbols[j].input == text.data[i]) break;
            if (j == sizeof(script_symbols) / sizeof(*script_symbols)) { possible = 0; break; }
            const char *display = upper ? script_symbols[j].sup : script_symbols[j].sub;
            if (!display) { possible = 0; break; }
            append_text(out, display);
        }
        if (parentheses) append_text(out, upper ? "⁾" : "₎");
    } else possible = 0;
    buf_free(&text);
    return possible ? count + parentheses * 2 : -1;
}

static void math_inline(Buffer *out, const MathPart *list, int compact_scripts);

static uint64_t glyph_count(const Buffer *value)
{
    uint64_t offset, width, count;
    grapheme_scan(value->data, value->len, -1, &offset, &width, &count);
    return count;
}

static void plain_script(Buffer *out, const MathPart *part, char prefix)
{
    if (!part) return;
    Buffer text;
    buf_init(&text);
    math_inline(&text, part, 0);
    buf_add_u8(out, (uint8_t)prefix);
    put_group(out, &text, glyph_count(&text) != 1 && !enclosing_parentheses(&text));
    buf_free(&text);
}

static void math_scripts(Buffer *out, const MathPart *part, int compact)
{
    if (!part->sub && !part->sup) return;
    if (compact) {
        Buffer sub, sup;
        buf_init(&sub);
        buf_init(&sup);
        int a = part->sub ? small_script(part->sub, &sub, 0) : 0;
        int b = part->sup ? small_script(part->sup, &sup, 1) : 0;
        if (a >= 0 && b >= 0 && a + b <= BOTH_SCRIPTS_LIMIT) {
            append_buffer(out, &sub);
            append_buffer(out, &sup);
            buf_free(&sub);
            buf_free(&sup);
            return;
        }
        buf_free(&sub);
        buf_free(&sup);
    }
    plain_script(out, part->sub, '_');
    plain_script(out, part->sup, '^');
}

static void inline_fraction_part(Buffer *out, const MathPart *part, int compact)
{
    Buffer text;
    buf_init(&text);
    math_inline(&text, part, compact);
    int parentheses = glyph_count(&text) > 1 && !integral_text(&text) && !enclosing_parentheses(&text);
    put_group(out, &text, parentheses);
    buf_free(&text);
}

static void math_inline_body(Buffer *out, const MathPart *part, int compact)
{
    switch (part->kind) {
    case MATH_TEXT:
        buf_add(out, (const unsigned char *)part->text, part->length);
        break;
    case MATH_GROUP:
        math_inline(out, part->left, compact);
        break;
    case MATH_BRACKETS:
        buf_add_u8(out, '[');
        math_inline(out, part->left, compact);
        buf_add_u8(out, ']');
        break;
    case MATH_ROOT:
        append_text(out, "√(");
        math_inline(out, part->left, compact);
        buf_add_u8(out, ')');
        break;
    case MATH_FRACTION:
        inline_fraction_part(out, part->left, compact);
        buf_add_u8(out, '/');
        inline_fraction_part(out, part->right, compact);
        break;
    }
}

static void math_inline(Buffer *out, const MathPart *list, int compact)
{
    for (; list; list = list->next) {
        math_inline_body(out, list, compact);
        math_scripts(out, list, compact);
    }
}

typedef struct {
    Buffer *lines;
    size_t width;
    int height, baseline;
} MathBox;

static int wide_cell(uint32_t cp)
{
    return (cp >= 0x1100 && cp <= 0x115f) || cp == 0x2329 || cp == 0x232a ||
        (cp >= 0x2e80 && cp <= 0xa4cf) || (cp >= 0xac00 && cp <= 0xd7a3) ||
        (cp >= 0xf900 && cp <= 0xfaff) || (cp >= 0xfe10 && cp <= 0xfe19) ||
        (cp >= 0xfe30 && cp <= 0xfe6f) || (cp >= 0xff00 && cp <= 0xff60) ||
        (cp >= 0xffe0 && cp <= 0xffe6) || (cp >= 0x1f1e6 && cp <= 0x1f1ff) ||
        (cp >= 0x1f300 && cp <= 0x1faff) || (cp >= 0x20000 && cp <= 0x3fffd);
}

static size_t cell_width(const Buffer *text)
{
    GraphemeIterator iterator;
    uint64_t start, length;
    int white;
    size_t total = 0;
    grapheme_begin(&iterator, text->data, text->len);
    while (grapheme_next(&iterator, &start, &length, &white) > 0) {
        uint32_t scalar;
        size_t size, offset = 0;
        int cells = 1;
        while (offset < length &&
               utf8_next(text->data + start + offset, (size_t)length - offset, &scalar, &size)) {
            if (wide_cell(scalar) || scalar == 0xfe0f || scalar == 0x20e3) cells = 2;
            offset += size;
        }
        total += (size_t)cells;
    }
    return total;
}

static MathBox math_box(int height, int baseline)
{
    MathBox box = {calloc((size_t)height, sizeof(Buffer)), 0, height, baseline};
    if (!box.lines) fatal(QMSG_0437);
    return box;
}

static void math_box_free(MathBox *box)
{
    for (int i = 0; i < box->height; i++) buf_free(&box->lines[i]);
    free(box->lines);
}

static void math_box_join(MathBox *left, const MathBox *right)
{
    int baseline = left->baseline > right->baseline ? left->baseline : right->baseline;
    int left_start = baseline - left->baseline, right_start = baseline - right->baseline;
    int height = left_start + left->height > right_start + right->height
        ? left_start + left->height : right_start + right->height;
    if (height != left->height || left_start) {
        MathBox extended = math_box(height, baseline);
        for (int i = 0; i < height; i++) {
            int from = i - left_start;
            if (from >= 0 && from < left->height) extended.lines[i] = left->lines[from];
            else append_spaces(&extended.lines[i], left->width);
        }
        extended.width = left->width;
        free(left->lines);
        *left = extended;
    }
    for (int i = 0; i < left->height; i++) {
        int from = i - right_start;
        if (from >= 0 && from < right->height) append_buffer(&left->lines[i], &right->lines[from]);
        else append_spaces(&left->lines[i], right->width);
    }
    left->width += right->width;
}

static MathBox math_layout(const MathPart *list);

static void math_box_add_text(MathBox *box, const char *text)
{
    MathBox label = math_box(1, 0);
    append_text(&label.lines[0], text);
    label.width = cell_width(&label.lines[0]);
    math_box_join(box, &label);
    math_box_free(&label);
}

static void center_box(MathBox *out, int line, const MathBox *part)
{
    size_t padding = out->width - part->width;
    for (int i = 0; i < part->height; i++, line++) {
        append_spaces(&out->lines[line], padding / 2);
        append_buffer(&out->lines[line], &part->lines[i]);
        append_spaces(&out->lines[line], padding - padding / 2);
    }
}

static MathBox math_layout_part(const MathPart *part)
{
    MathBox result;
    if (part->kind == MATH_FRACTION) {
        MathBox top = math_layout(part->left), bottom = math_layout(part->right);
        result = math_box(top.height + 1 + bottom.height, top.height);
        result.width = top.width > bottom.width ? top.width : bottom.width;
        if (!result.width) result.width = 1;
        center_box(&result, 0, &top);
        for (size_t i = 0; i < result.width; i++) append_text(&result.lines[result.baseline], "─");
        center_box(&result, result.baseline + 1, &bottom);
        math_box_free(&top);
        math_box_free(&bottom);
    } else if (part->kind == MATH_GROUP) {
        result = math_layout(part->left);
    } else if (part->kind == MATH_ROOT || part->kind == MATH_BRACKETS) {
        MathBox inner = math_layout(part->left);
        result = math_box(1, 0);
        int root = part->kind == MATH_ROOT;
        math_box_add_text(&result, root ? "√(" : "[");
        math_box_join(&result, &inner);
        math_box_add_text(&result, root ? ")" : "]");
        math_box_free(&inner);
    } else {
        result = math_box(1, 0);
        math_inline_body(&result.lines[0], part, 1);
        result.width = cell_width(&result.lines[0]);
    }
    if (part->sub || part->sup) {
        MathBox suffix = math_box(1, 0);
        math_scripts(&suffix.lines[0], part, 1);
        suffix.width = cell_width(&suffix.lines[0]);
        math_box_join(&result, &suffix);
        math_box_free(&suffix);
    }
    return result;
}

static MathBox math_layout(const MathPart *list)
{
    MathBox result = math_box(1, 0);
    while (list) {
        MathBox part;
        if (list->kind == MATH_TEXT && !list->sub && !list->sup) {
            part = math_box(1, 0);
            do {
                math_inline_body(&part.lines[0], list, 1);
                list = list->next;
            } while (list && list->kind == MATH_TEXT && !list->sub && !list->sup);
            part.width = cell_width(&part.lines[0]);
        } else {
            part = math_layout_part(list);
            list = list->next;
        }
        math_box_join(&result, &part);
        math_box_free(&part);
    }
    return result;
}

void render_math(Buffer *out, Token *where, const char *begin, const char *end, int block)
{
    MathParser parser = {where, begin, end};
    if (end - begin > MATH_SOURCE_LIMIT) math_error(&parser, begin, QMSG_0984);
    math_skip_space(&parser);
    while (parser.end > parser.cursor && math_space(parser.end[-1])) parser.end--;
    MathPart *list = math_list(&parser, '\0', 0);
    if (block) {
        MathBox box = math_layout(list);
        for (int i = 0; i < box.height; i++) {
            Buffer *line = &box.lines[i];
            if (i) buf_add_u8(out, '\n');
            if (box.height > 1) while (line->len && line->data[line->len - 1] == ' ') line->len--;
            append_buffer(out, line);
        }
        math_box_free(&box);
    } else math_inline(out, list, 1);
    math_free(list);
}

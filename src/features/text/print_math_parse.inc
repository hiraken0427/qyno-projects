/* The raw spelling distinguishes [, \[ and \\[ before decoding escapes. */
static int print_bracket(const char *p, const char *end, char bracket)
{
    if (p < end && p[0] == bracket) return 1;
    if (end - p >= 2 && p[0] == '\\' && p[1] == bracket) return 2;
    if (end - p >= 3 && p[0] == '\\' && p[1] == '\\' && p[2] == bracket) return 3;
    return 0;
}

static const char *math_close(const char *p, const char *end)
{
    int brackets = 0, groups = 0;
    for (; p < end; p++) {
        if (*p == '\\' && p + 1 < end) { p++; continue; }
        if (*p == '{') groups++;
        else if (*p == '}' && groups) groups--;
        else if (!groups && *p == '[') brackets++;
        else if (!groups && *p == ']') {
            if (!brackets) return p;
            brackets--;
        }
    }
    return NULL;
}

static const char *literal_bracket_close(const char *p, const char *end, int spelling)
{
    int depth = 0;
    while (p < end) {
        if (print_bracket(p, end, '[') == spelling) {
            depth++;
            p += spelling;
        } else if (print_bracket(p, end, ']') == spelling) {
            if (!depth) return p;
            depth--;
            p += spelling;
        } else p += *p == '\\' && p + 1 < end ? 2 : 1;
    }
    return NULL;
}

static void literal_print_bracket(Buffer *text, char bracket, int spelling)
{
    if (spelling == 3) buf_add_u8(text, '\\');
    buf_add_u8(text, (uint8_t)bracket);
}

static int print_space_only(const char *p, const char *end)
{
    for (; p < end; p++) if (*p != ' ' && *p != '\t') return 0;
    return 1;
}

static Node *print_math_literal(Token *where, int block)
{
    Node head = {0}, *tail = &head;
    Buffer text;
    const char *start = where->loc + 1, *end = where->loc + where->len - 1, *p = start;
    buf_init(&text);
    while (p < end) {
        int spelling = print_bracket(p, end, '[');
        if (spelling == 1) {
            const char *close = math_close(p + 1, end);
            if (!close) error_at(where->line, col_in(where, p), QMSG_0978);
            render_math(&text, where, p + 1, close,
                        block && print_space_only(start, p) && print_space_only(close + 1, end));
            p = close + 1;
            continue;
        }
        if (spelling > 1) {
            const char *close = literal_bracket_close(p + spelling, end, spelling);
            literal_print_bracket(&text, '[', spelling);
            p += spelling;
            if (close) {
                buf_add(&text, (const unsigned char *)p, (size_t)(close - p));
                literal_print_bracket(&text, ']', spelling);
                p = close + spelling;
            }
            continue;
        }
        spelling = print_bracket(p, end, ']');
        if (spelling > 1) {
            literal_print_bracket(&text, ']', spelling);
            p += spelling;
        } else if (*p == '\\') {
            buf_add_u8(&text, (uint8_t)escape_char(where, p));
            p += 2;
        } else if (*p == '{') {
            const char *close = interpolation_close(p, end);
            if (!close) error_at(where->line, col_in(where, p), QMSG_0374);
            tail = flush_literal(tail, &text, where);
            tail = tail->next = embedded_expr(where, p, close);
            p = close + 1;
        } else buf_add_u8(&text, (uint8_t)*p++);
    }
    flush_literal(tail, &text, where);
    buf_free(&text);
    return head.next;
}

void finish_print_literals(Ast *module)
{
    PrintLiteral *first = NULL;
    while (module->print_literals) {
        PrintLiteral *literal = module->print_literals;
        module->print_literals = literal->next;
        literal->next = first;
        first = literal;
    }
    ast = module;
    for (PrintLiteral *literal = first; literal;) {
        Node *arg = literal->arg;
        Token *where = arg->tok;
        cur_fn = literal->function;
        visible = literal->visible;
        type_aliases = literal->aliases;
        parsing_model = arg->access_model;
        local_usings = arg->usings;
        block_depth = literal->scope_depth;
        async_group_depth = arg->async_scope;
        Var *locals = cur_fn->locals;
        if (is_standard_print(literal->call)) {
            int block = arg == literal->call->lhs && (!arg->next || arg->next->arg_name);
            arg->kind = ND_FORMAT;
            arg->lhs = print_math_literal(where, block);
        } else if (has_placeholder(where)) {
            arg->kind = ND_FORMAT;
            arg->lhs = string_literal(where);
        } else {
            Node *text = string_expr(where);
            arg->str = text->str;
            arg->str_len = text->str_len;
            free(text);
        }
        if (locals != cur_fn->locals) {
            int count = 0;
            for (Var *v = cur_fn->locals; v; v = v->next) if (!v->is_const) count++;
            cur_fn->stack_size = (count * 8 + 15) / 16 * 16;
        }
        PrintLiteral *next = literal->next;
        free(literal);
        literal = next;
    }
    Function **tail = &module->funcs;
    while (*tail) tail = &(*tail)->next;
    *tail = lambda_functions;
    lambda_functions = NULL;
    cur_fn = NULL;
    visible = NULL;
    type_aliases = NULL;
    parsing_model = NULL;
    local_usings = NULL;
    async_group_depth = block_depth = 0;
}

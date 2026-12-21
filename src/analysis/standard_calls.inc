/* Argument syntax is collected by the parser, then interpreted only after
 * the call target is known. Ordinary functions take positional arguments. */
static int argument_name(Token *tok, const char *name)
{
    return tok && same_name(tok->loc, tok->len, name, (int)strlen(name));
}

static void reject_named_arguments(Node *args)
{
    for (Node *arg = args; arg; arg = arg->next)
        if (arg->arg_name) error_tok(arg->arg_name, QMSG_0933);
}

static void check_builtin_arguments(Node *node, Builtin builtin)
{
    if (bind_builtin_options(node, builtin)) return;
    for (Node *arg = node->lhs; arg; arg = arg->next) {
        Token *name = arg->arg_name;
        if (!name) continue;
        if (builtin == BI_COMPLEX) {
            if (argument_name(name, "real")) arg->option_index = 0;
            else if (argument_name(name, "imag")) arg->option_index = 1;
            else error_tok(name, QMSG_0118);
        } else if (builtin == BI_INT || builtin == BI_STR) {
            if (argument_name(name, "base")) arg->option_index = 1;
            else if (argument_name(name, "prefix")) arg->option_index = 2;
            else error_tok(name, QMSG_0241);
        } else {
            error_tok(name, QMSG_0933);
        }
    }
}

static Node *print_value(Node *arg, int *literal)
{
    *literal = arg->arg_literal;
    if (arg->kind == ND_FORMAT) return arg->lhs;
    if (arg->kind == ND_STRLIT && *literal) arg->kind = ND_STR;
    return arg;
}

static void lower_print_call(Node *node)
{
    Node *args = node->lhs, **tail = &node->rhs;
    int keyword = 0;
    if (!node->call_stmt) error_tok(node->tok, QMSG_0308);
    node->kind = ND_PRINT;
    node->nargs = 0;
    node->val = 0;
    node->lhs = NULL;
    while (args) {
        Node *arg = args, *value;
        Token *name = arg->arg_name;
        int literal;
        args = arg->next;
        arg->next = NULL;
        value = print_value(arg, &literal);
        if (name) {
            keyword = 1;
            if (argument_name(name, "end") && !node->has_end) {
                node->has_end = 1;
                node->end = value;
                node->end_literal = literal;
                node->option_index = node->cond ? 1 : 0;
            } else if (argument_name(name, "sep") && !node->cond) {
                Node *sep = calloc(1, sizeof(*sep));
                if (!sep) fatal(QMSG_0437);
                sep->kind = ND_FORMAT;
                sep->tok = name;
                sep->lhs = value;
                sep->val = literal;
                node->cond = sep;
            } else error_tok(name, QMSG_0912);
        } else {
            if (keyword) error_tok(arg->tok, QMSG_0912);
            if (node->nargs++ == 0) {
                node->lhs = value;
                node->val = literal;
            } else {
                Node *part = calloc(1, sizeof(*part));
                if (!part) fatal(QMSG_0437);
                part->kind = ND_FORMAT;
                part->tok = arg->tok;
                part->lhs = value;
                part->val = literal;
                *tail = part;
                tail = &part->next;
            }
        }
    }
}

static void append_input_text(char **buf, int *length, Node *part)
{
    char *text = realloc(*buf, (size_t)*length + (size_t)part->str_len + 1);
    if (!text) fatal(QMSG_0437);
    memcpy(text + *length, part->str, (size_t)part->str_len);
    *length += part->str_len;
    text[*length] = '\0';
    *buf = text;
}

static int input_place(Node *node)
{
    return node->kind == ND_VAR || node->kind == ND_INDEX || node->kind == ND_FIELD;
}

static InputField *new_input_field(Node *place)
{
    InputField *field = calloc(1, sizeof(*field));
    if (!field) fatal(QMSG_0437);
    field->var = place;
    field->base = place->format_base;
    field->temp = hidden_local(place->var ? place->var->ty : TY_INT, NULL, 0, place->tok);
    return field;
}

static void lower_input_call(Node *node)
{
    Node *arg = node->lhs;
    if (!cur_func) error_tok(node->tok, QMSG_0239);
    if (node->nargs > 1) error_tok(arg->next->tok, QMSG_0238);
    if (arg && arg->arg_name && !argument_name(arg->arg_name, "prompt"))
        error_tok(arg->arg_name, QMSG_0942);
    if (arg && arg->kind == ND_REFARG) error_tok(arg->tok, QMSG_0943);
    node->kind = ND_INPUT;
    node->input_stmt = node->call_stmt;
    if (arg && arg->kind == ND_FORMAT) {
        InputField *last = NULL, **tail = &node->fields;
        if (arg->arg_name) error_tok(arg->tok, QMSG_0944);
        if (!arg->arg_literal) error_tok(arg->tok, QMSG_0378);
        for (Node *part = arg->lhs, *next; part; part = next) {
            next = part->next;
            if (part->kind == ND_STR) {
                if (!part->str_len) continue;
                if (last) append_input_text(&last->sep, &last->sep_len, part);
                else append_input_text(&node->prompt, &node->prompt_len, part);
            } else {
                if (!input_place(part)) error_tok(part->tok, QMSG_0236);
                if (last && !last->sep_len) error_tok(part->tok, QMSG_0375);
                if (part->presentation) {
                    Presentation *s = part->presentation;
                    if (s->flags != PF_PREFIX || s->width || s->align || s->precision >= 0 ||
                        !(part->format_base = integer_prefix((int)s->type)))
                        error_tok(part->format_tok, QMSG_0914);
                    part->presentation = NULL;
                }
                part->next = NULL;
                *tail = last = new_input_field(part);
                tail = &last->next;
            }
        }
        if (last) {
            node->suffix = last->sep;
            node->suffix_len = last->sep_len;
            last->sep = NULL;
            last->sep_len = 0;
        }
    } else if (arg && !arg->arg_name && input_place(arg)) {
        node->fields = new_input_field(arg);
    }
    node->input_pattern = node->fields != NULL;
    if (node->input_pattern) node->lhs = NULL;
    node->in_line = hidden_local(TY_STR, NULL, 0, node->tok);
    node->in_cur = hidden_local(TY_I64, NULL, 0, node->tok);
    node->in_end = hidden_local(TY_I64, NULL, 0, node->tok);
}

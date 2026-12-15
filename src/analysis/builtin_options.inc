typedef struct {
    const char *name;
    Type default_type;
    long long default_value;
    const char *default_text;
} BuiltinOption;

typedef struct {
    int required;
    BuiltinOption options[GUI_ARG_COUNT];
} BuiltinOptionSpec;

static const BuiltinOptionSpec *builtin_options(Builtin builtin)
{
    static const BuiltinOptionSpec window = {1, {
        {"width", TY_INT, 800, NULL}, {"height", TY_INT, 600, NULL}, {"fps", TY_INT, 0, NULL},
        {"scale", TY_INT, 0, NULL}, {"fullscreen", TY_BOOL, 0, NULL}
    }};
    static const BuiltinOptionSpec read_text = {1, {{"max_bytes", TY_I64, 67108864, NULL}}};
    static const BuiltinOptionSpec read_lines = {1, {
        {"max_bytes", TY_I64, 67108864, NULL}, {"max_lines", TY_I64, 1048576, NULL}
    }};
    static const BuiltinOptionSpec write_lines = {2, {
        {"newline", TY_STR, 0, "\n"}, {"final_newline", TY_BOOL, 1, NULL}
    }};
    static const BuiltinOptionSpec list = {1, {
        {"max_entries", TY_I64, 1048576, NULL}, {"max_name_bytes", TY_I64, 67108864, NULL}
    }};
    static const BuiltinOptionSpec info = {1, {{"follow_links", TY_BOOL, 0, NULL}}};
    static const BuiltinOptionSpec mode = {1, {{.name = "mode"}}};
    static const BuiltinOptionSpec try_mode = {3, {{.name = "mode"}}};
    static const BuiltinOptionSpec seek = {2, {{.name = "origin"}}};
    static const BuiltinOptionSpec digits = {1, {{.name = "digits"}}};
    static const BuiltinOptionSpec offset = {1, {{.name = "offset_minutes"}}};
    static const BuiltinOptionSpec format_offset = {2, {{.name = "offset_minutes"}}};
    static const BuiltinOptionSpec char_pool = {0, {{.name = "candidates"}}};
    static const BuiltinOptionSpec str_pool = {1, {{.name = "candidates"}}};

    static const BuiltinOptionSpec read_table = {1, {
        {"header", TY_BOOL, 1, NULL}, {"max_bytes", TY_I64, 67108864, NULL}
    }};
    static const BuiltinOptionSpec format_table = {1, {
        {"newline", TY_STR, 0, "\n"}, {"bom", TY_BOOL, 0, NULL}
    }};
    static const BuiltinOptionSpec write_table = {2, {
        {"newline", TY_STR, 0, "\n"}, {"bom", TY_BOOL, 0, NULL}
    }};
    static const BuiltinOptionSpec read_dsv = {2, {
        {"header", TY_BOOL, 1, NULL}, {"max_bytes", TY_I64, 67108864, NULL}
    }};
    static const BuiltinOptionSpec format_dsv = {2, {
        {"newline", TY_STR, 0, "\n"}, {"bom", TY_BOOL, 0, NULL}
    }};
    static const BuiltinOptionSpec write_dsv = {3, {
        {"newline", TY_STR, 0, "\n"}, {"bom", TY_BOOL, 0, NULL}
    }};

    switch (builtin) {
    case BI_FILE_READ_TEXT: case BI_FILE_READ_TEXT_ASYNC: case BI_FILE_READ_BYTES_ASYNC:
        return &read_text;
    case BI_FILE_READ_LINES: case BI_FILE_READ_LINES_ASYNC:
        return &read_lines;
    case BI_FILE_WRITE_LINES: case BI_FILE_WRITE_LINES_ASYNC:
        return &write_lines;
    case BI_DIR_LIST: return &list;
    case BI_PATH_INFO: return &info;
    case BI_CSV_READ: case BI_TSV_READ: case BI_CSV_PARSE: case BI_TSV_PARSE:
        return &read_table;
    case BI_CSV_FORMAT: case BI_TSV_FORMAT: return &format_table;
    case BI_CSV_WRITE: case BI_TSV_WRITE: return &write_table;
    case BI_DSV_READ: case BI_DSV_PARSE: return &read_dsv;
    case BI_DSV_FORMAT: return &format_dsv;
    case BI_DSV_WRITE: return &write_dsv;
    case BI_GUI_OPEN: return &window;
    case BI_FILE_OPEN: return &mode;
    case BI_FILE_TRY_OPEN: return &try_mode;
    case BI_FILE_SEEK: return &seek;
    case BI_ROUND: case BI_CEIL: case BI_FLOOR: case BI_TIME_FORMAT_DURATION:
        return &digits;
    case BI_TIME_AT_OFFSET: case BI_TIME_TO_DATETIME: case BI_TIME_ISOFORMAT:
        return &offset;
    case BI_TIME_FORMAT: return &format_offset;
    case BI_RANDOM_CHAR: return &char_pool;
    case BI_RANDOM_STR: return &str_pool;
    default: return NULL;
    }
}

static Node *builtin_option_default(Node *node, const BuiltinOptionSpec *spec, int index)
{
    const BuiltinOption *option = &spec->options[index];
    Node *arg = calloc(1, sizeof(*arg));
    if (!arg) fatal(QMSG_0437);
    arg->tok = node->tok;
    arg->ty = option->default_type;
    arg->val = option->default_value;
    arg->kind = arg->ty == TY_BOOL ? ND_BOOL : ND_NUM;
    if (option->default_text) {
        arg->kind = ND_STRLIT;
        arg->str = (char *)option->default_text;
        arg->str_len = (int)strlen(option->default_text);
    }
    return arg;
}

static int bind_option_spec(Node *node, const BuiltinOptionSpec *spec)
{
    Node *options[2] = {NULL, NULL};
    Node **tail = &node->lhs;
    Token *first_name = NULL;
    int positional = 0;
    if (!spec) return 0;

    for (Node *arg = node->lhs; arg; arg = arg->next) {
        Token *name = arg->arg_name;
        int slot;
        if (!name) {
            if (first_name) error_tok(arg->tok, QMSG_0509);
            slot = positional++ - spec->required;
            if (slot < 0) tail = &arg->next;
            else if (slot < 2) options[slot] = arg;
            continue;
        }
        if (!first_name) first_name = name;
        for (slot = 0; slot < 2 && spec->options[slot].name; slot++) {
            const char *expected = spec->options[slot].name;
            if (same_name(name->loc, name->len, expected, (int)strlen(expected))) break;
        }
        if (slot == 2 || !spec->options[slot].name)
            error_tok(name, QMSG_0934, name->len, name->loc);
        if (options[slot]) error_tok(name, QMSG_0935, name->len, name->loc);
        if (slot == 0 && options[1]) node->reversed_options = 1;
        options[slot] = arg;
    }
    if (!first_name) return 1;
    if (positional < spec->required) error_tok(first_name, QMSG_0936);
    if (options[1] && !options[0]) options[0] = builtin_option_default(node, spec, 0);

    /* Existing type and constant checks consume declaration order. */
    node->nargs = spec->required;
    for (int i = 0; i < 2 && options[i]; i++) {
        *tail = options[i];
        tail = &options[i]->next;
        node->nargs++;
    }
    *tail = NULL;
    return 1;
}

static int bind_builtin_options(Node *node, Builtin builtin)
{
    return bind_option_spec(node, builtin_options(builtin));
}

static void restore_builtin_option_order(Node *node)
{
    if (!node->reversed_options) return;
    Node **first = &node->lhs;
    for (int i = 0; i < node->nargs - 2; i++) first = &(*first)->next;
    Node *second = (*first)->next;
    (*first)->next = NULL;
    second->next = *first;
    *first = second;
}

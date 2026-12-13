/* DLL declarations belong to the importing source. Identical bindings share
 * their process-wide handle and symbol slots across source files. */
static int dll_slots;
static Target module_target;

static int same_dll(const char *left, const char *right)
{
    for (; *left && *right; left++, right++) {
        unsigned char a = (unsigned char)*left, b = (unsigned char)*right;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return *left == *right;
}

static int import_has_name(const ModuleImport *item, const char *name)
{
    return !item->member || token_matches(item->member, name);
}

static int ffi_type(Type ty)
{
    return ty == TY_FLOAT || ty == TY_DOUBLE ||
           (type_is_integer(ty) && !type_is_wide(ty));
}

static int same_dll_signature(const Function *first, const Function *second)
{
    const Var *a = first->params, *b = second->params;
    if (first->ret != second->ret || first->param_count != second->param_count) return 0;
    for (; a; a = a->next, b = b->next) if (a->ty != b->ty || a->dll_utf16 != b->dll_utf16) return 0;
    return 1;
}

static void add_dll_function(Module *dll, Function *fn)
{
    Module *other;
    Function *known;
    int slot = -1;
    for (other = modules; other; other = other->next) {
        if (!other->dll_name || !same_dll(dll->dll_name, other->dll_name)) continue;
        for (known = other->ast->funcs; known; known = known->next) {
            if (!name_matches(known->name, known->name_len, fn->name)) continue;
            if (!same_dll_signature(known, fn))
                error_tok(fn->tok, QMSG_1045, dll->name, fn->name);
            if (other == dll) return; /* A matching explicit declaration may accompany a bundled one. */
            slot = known->dll_symbol_slot;
        }
    }
    fn->dll = dll;
    fn->check_state = 2;
    fn->io_effect = 1;
    fn->dll_symbol_slot = slot >= 0 ? slot : dll_slots++;
    fn->next = dll->ast->funcs;
    dll->ast->funcs = fn;
}

static int dll_has_hwnd(const Module *dll)
{
    return dll->dll_name && (same_dll(dll->dll_name, "user32.dll") ||
                             same_dll(dll->dll_name, "kernel32.dll"));
}

static void add_win32_constants(Module *dll, Token *site)
{
    static const struct { const char *name; Type type; int value; } constants[] = {
        {"MB_OK", TY_U32, 0}, {"MB_OKCANCEL", TY_U32, 1},
        {"MB_YESNOCANCEL", TY_U32, 3}, {"MB_YESNO", TY_U32, 4},
        {"MB_ICONERROR", TY_U32, 16}, {"MB_ICONWARNING", TY_U32, 48},
        {"MB_ICONINFORMATION", TY_U32, 64},
        {"IDOK", TY_INT, 1}, {"IDCANCEL", TY_INT, 2},
        {"IDYES", TY_INT, 6}, {"IDNO", TY_INT, 7},
    };
    if (!same_dll(dll->dll_name, "user32.dll")) return;
    /* Metadata has no QYNO declaration or global storage. */
    for (size_t i = 0; i < sizeof(constants) / sizeof(*constants); i++) {
        Var *v = allocate(sizeof(*v));
        v->name = constants[i].name;
        v->name_len = (int)strlen(v->name);
        v->ty = constants[i].type;
        v->tok = site;
        v->is_const = v->is_global = 1;
        v->const_state = 2;
        v->const_val = allocate(sizeof(Node));
        v->const_val->kind = ND_NUM;
        v->const_val->ty = v->ty;
        v->const_val->val = constants[i].value;
        v->const_val->tok = site;
        v->next = dll->dll_constants;
        dll->dll_constants = v;
    }
}

static void add_win32_signatures(Module *dll, Token *site)
{
    /* All bundled Win32 string parameters are LPCWSTR. */
    static const struct {
        const char *dll, *name;
        Type result;
        struct { Type type; const char *name; } params[4];
    } signatures[] = {
        {"user32.dll", "GetForegroundWindow", TY_HWND, {{TY_NONE, NULL}}},
        {"user32.dll", "GetActiveWindow", TY_HWND, {{TY_NONE, NULL}}},
        {"user32.dll", "GetDesktopWindow", TY_HWND, {{TY_NONE, NULL}}},
        {"user32.dll", "IsWindow", TY_BOOL, {{TY_HWND, "window"}}},
        {"user32.dll", "IsWindowVisible", TY_BOOL, {{TY_HWND, "window"}}},
        {"user32.dll", "IsWindowEnabled", TY_BOOL, {{TY_HWND, "window"}}},
        {"user32.dll", "MessageBoxW", TY_INT, {{TY_HWND, "owner"}, {TY_STR, "text"}, {TY_STR, "caption"}, {TY_U32, "type"}}},
        {"kernel32.dll", "GetConsoleWindow", TY_HWND, {{TY_NONE, NULL}}},
        {"user32.dll", "GetDoubleClickTime", TY_U32, {{TY_NONE, NULL}}},
        {"user32.dll", "GetSystemMetrics", TY_INT, {{TY_INT, "index"}}},
        {"kernel32.dll", "GetFileAttributesW", TY_U32, {{TY_STR, "path"}}},
        {"kernel32.dll", "SetCurrentDirectoryW", TY_INT, {{TY_STR, "path"}}},
        {"kernel32.dll", "SetConsoleTitleW", TY_INT, {{TY_STR, "title"}}},
        {"kernel32.dll", "DeleteFileW", TY_INT, {{TY_STR, "path"}}},
        {"kernel32.dll", "RemoveDirectoryW", TY_INT, {{TY_STR, "path"}}},
        {"kernel32.dll", "CopyFileW", TY_INT, {{TY_STR, "source"}, {TY_STR, "destination"}, {TY_INT, "failIfExists"}}},
        {"kernel32.dll", "MoveFileW", TY_INT, {{TY_STR, "source"}, {TY_STR, "destination"}}},
        {"kernel32.dll", "OutputDebugStringW", TY_VOID, {{TY_STR, "text"}}},
        {"kernel32.dll", "lstrlenW", TY_INT, {{TY_STR, "text"}}},
    };
    add_win32_constants(dll, site);
    for (size_t i = 0; i < sizeof(signatures) / sizeof(*signatures); i++) {
        if (!same_dll(dll->dll_name, signatures[i].dll)) continue;
        Function *fn = allocate(sizeof(*fn));
        fn->name = signatures[i].name;
        fn->name_len = (int)strlen(fn->name);
        fn->tok = site;
        fn->ret = signatures[i].result;
        /* Prepending in reverse places the final argument at rbp + 16. */
        for (int j = (int)(sizeof(signatures[i].params) / sizeof(*signatures[i].params)) - 1; j >= 0; j--) {
            if (!signatures[i].params[j].name) continue;
            Var *param = allocate(sizeof(*param));
            param->name = signatures[i].params[j].name;
            param->name_len = (int)strlen(param->name);
            param->tok = site;
            param->ty = signatures[i].params[j].type;
            param->dll_utf16 = param->ty == TY_STR;
            param->offset = -(16 + 8 * fn->param_count++);
            param->is_param = 1;
            param->next = fn->params;
            fn->params = param;
        }
        add_dll_function(dll, fn);
    }
}

static Module *load_dll_import(Module *owner, ModuleImport *item)
{
    ModuleImport *prior;
    Module *mod, *other;
    int handle_slot = -1;
    if (module_target != TARGET_WINDOWS) error_tok(item->tok, QMSG_1042);
    if (standard_module(item->name)) error_tok(item->tok, QMSG_1047, item->name);
    for (prior = owner->ast->imports; prior != item; prior = prior->next)
        if (prior->dll_name && !strcmp(prior->name, item->name)) return prior->module;

    for (other = modules; other; other = other->next)
        if (other->dll_name && same_dll(other->dll_name, item->dll_name)) {
            handle_slot = other->dll_handle_slot;
            break;
        }

    mod = allocate(sizeof(*mod));
    mod->name = item->name;
    mod->dll_name = item->dll_name;
    mod->id = module_count++;
    mod->dll_handle_slot = handle_slot >= 0 ? handle_slot : dll_slots++;
    mod->ast = allocate(sizeof(*mod->ast));
    mod->next = modules;
    modules = mod;
    add_win32_signatures(mod, item->tok);
    return mod;
}

static void bind_dll_externs(Module *owner)
{
    Function *fn = owner->ast->externs;
    while (fn) {
        Function *next = fn->next;
        ModuleImport *item;
        Var *param;
        fn->name = copy_name(fn->name, (size_t)fn->name_len);
        for (item = owner->ast->imports; item; item = item->next)
            if (item->dll_name && !strcmp(item->name, fn->extern_namespace) &&
                import_has_name(item, fn->name)) break;
        if (!item) error_tok(fn->tok, QMSG_1043, fn->extern_namespace, fn->name);
        Symbol existing = exported_symbol(item->module, fn->name);
        if (existing.kind != SYM_NONE && existing.kind != SYM_FUNCTION)
            error_tok(fn->tok, QMSG_1057, fn->extern_namespace, fn->name);
        if (fn->ret != TY_VOID && !ffi_type(fn->ret)) error_tok(fn->tok, QMSG_1044);
        for (param = fn->params; param; param = param->next)
            if (param->is_ref || param->is_readonly || (param->ty != TY_STR && !ffi_type(param->ty)))
                error_tok(param->tok, QMSG_1044);
        add_dll_function(item->module, fn);
        fn = next;
    }
    owner->ast->externs = NULL;
}

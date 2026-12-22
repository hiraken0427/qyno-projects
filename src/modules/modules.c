/* ファイルごとの解析、import グラフ、字句スコープ付きの名前解決。 */
#ifndef _WIN32
#define _XOPEN_SOURCE 700
#endif
#include "qyc.h"
#include "../features/gui/gui_api.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../features/time/standard_time_source.h"
#include "../features/arrays/standard_collections_source.h"

typedef enum { SYM_NONE, SYM_FILE, SYM_HWND, SYM_ENUM, SYM_MODEL, SYM_INTERFACE, SYM_MODULE, SYM_FUNCTION, SYM_CONSTANT, SYM_BUILTIN } SymbolKind;
typedef struct {
    SymbolKind kind;
    EnumDef *enumeration;
    Model *model;
    Interface *contract;
    Module *module;
    Function *function;
    Var *constant;
    int builtin;
} Symbol;

static Module *modules;
static const char **search_roots;
static int search_root_count;
static int module_count;
static Module *load_stack[256];
static Token *load_sites[256];
static int load_depth;

static void *allocate(size_t size)
{
    void *p = calloc(1, size);
    if (p == NULL) fatal(QMSG_0442);
    return p;
}

static char *copy_name(const char *s, size_t length)
{
    char *copy = allocate(length + 1);
    memcpy(copy, s, length);
    return copy;
}

static int token_matches(Token *t, const char *name)
{
    return (size_t)t->len == strlen(name) && memcmp(t->loc, name, (size_t)t->len) == 0;
}

static int name_matches(const char *a, int length, const char *b)
{
    return (size_t)length == strlen(b) && memcmp(a, b, (size_t)length) == 0;
}

static char *canonical_path(const char *path)
{
#ifdef _WIN32
    struct stat st;
    if (stat(path, &st) != 0) return NULL;
    return _fullpath(NULL, path, 0);
#else
    return realpath(path, NULL);
#endif
}

static char *join_path(const char *root, const char *name)
{
    size_t a = strlen(root);
    size_t b = strlen(name);
    char *path = allocate(a + b + 5);
    size_t i;
    memcpy(path, root, a);
    path[a++] = '/';
    for (i = 0; i < b; i++) path[a + i] = name[i] == '.' ? '/' : name[i];
    memcpy(path + a + b, ".qy", 4);
    return path;
}

static SourceFile *read_source(const char *filename, char *canonical, Module *module)
{
    SourceFile *source = allocate(sizeof(*source));
    FILE *file = fopen(filename, "rb");
    long size;
    if (file == NULL) fatal(QMSG_0051, filename, strerror(errno));
    if (fseek(file, 0, SEEK_END) != 0 || (size = ftell(file)) < 0 || fseek(file, 0, SEEK_SET) != 0) {
        fatal(QMSG_0031, filename);
    }
    source->text = allocate((size_t)size + 1);
    if (fread(source->text, 1, (size_t)size, file) != (size_t)size) fatal(QMSG_0050, filename);
    fclose(file);
    source->filename = copy_name(filename, strlen(filename));
    source->canonical_path = canonical;
    source->module = module;
    source->input = source->text;
    if (size >= 3 && memcmp(source->text, "\xef\xbb\xbf", 3) == 0) source->input += 3;
    return source;
}

static void import_trace(void)
{
    int i;
    fprintf(stderr, QMSG_0214);
    for (i = 0; i < load_depth; i++) {
        if (i != 0) fprintf(stderr, " -> ");
        fprintf(stderr, "%s", load_stack[i]->name[0] ? load_stack[i]->name : "<entry>");
    }
    fprintf(stderr, "\n");
    for (i = 1; i < load_depth; i++) {
        Token *site = load_sites[i];
        fprintf(stderr, "  %s:%d:%d: import %s\n", site->source->filename, site->line, site->col, load_stack[i]->name);
    }
}

static Module *standard_module(const char *name)
{
    Module *module;
    for (module = modules; module != NULL; module = module->next) {
        if (module->builtin && strcmp(module->name, name) == 0) return module;
    }
    return NULL;
}

static void standard_source(const char *name,const char *declarations)
{
    Module *mod=standard_module(name);
    mod->source=allocate(sizeof(*mod->source));mod->source->module=mod;
    mod->source->canonical_path=copy_name(name,strlen(name));
    mod->source->filename=mod->source->canonical_path;
    mod->source->text=copy_name(declarations,strlen(declarations));
    mod->source->input=mod->source->text;
    select_source(mod->source);mod->ast=parse(tokenize(mod->source->input));
}

static Symbol exported_symbol(Module *module, const char *name);
#include "dll_imports.inc"

static int path_prefix(const char *name, const char *prefix)
{
    size_t n = strlen(prefix);
    return !strncmp(name, prefix, n) && (!name[n] || name[n] == '.');
}

static int implicit_module(const char *path)
{
    return path_prefix(path, "io") || path_prefix(path, "math") || path_prefix(path, "lib");
}

/* Registration is global, visibility belongs to the declaring source file. */
static void require_import(Module *owner, const char *path, Token *site)
{
    if (owner->builtin || implicit_module(path)) return;
    size_t n = strcspn(path, ".");
    if (module_target != TARGET_WINDOWS && path_prefix(path, "gui"))
        error_tok(site, Q39("TARGET", "gui requires Windows x64", "gui は Windows x64 が必要です"));
    Module *root;
    for (root = modules; root; root = root->next)
        if (root->builtin && name_matches(path, (int)n, root->name)) break;
    if (!root) return;
    int selected = 0;
    for (ModuleImport *i = owner->ast->imports; i; i = i->next) {
        if (!path_prefix(path, i->name)) continue;
        if (!i->member) return;
        selected = 1;
        const char *rest = path + strlen(i->name);
        if (*rest == '.' && !strncmp(++rest, i->member->loc, i->member->len) &&
            (!rest[i->member->len] || rest[i->member->len] == '.')) return;
    }
    if (selected)
        error_tok(site, Q39("SELECT", "The import does not include '%s'", "選択した import に %s が含まれていません"), path);
    error_tok(site, Q39("IMPORT", "Add import %s", "import %s が必要です"), root->name);
}

static void check_moved(Token *site, const char *path)
{
    static const struct { const char *old, *replacement, *module; } moves[] = {
#define MOVED(old, replacement, module) {old, replacement, module},
#include "moved.def"
#undef MOVED
    };
    for (size_t i = 0; i < sizeof(moves) / sizeof(*moves); ++i) {
        if (!path_prefix(path, moves[i].old)) continue;
        const char *tail = path + strlen(moves[i].old);
        if (*moves[i].module)
            error_tok(site, Q39("MOVED", "Use import %s and %s%s", "import %s を追加し %s%s を使用してください"),
                      moves[i].module, moves[i].replacement, tail);
        error_tok(site, Q39("MOVED", "Use %s%s", "%s%s を使用してください"), moves[i].replacement, tail);
    }
}

static Module *load_module(const char *name, const char *filename, char *canonical, Token *site)
{
    Module *module;
    ModuleImport *item;
    int i;
    if (site) check_moved(site, name);
    module = standard_module(name);
    if (module != NULL) {
        for (i = 0; i < search_root_count; ++i) {
            char *candidate = join_path(search_roots[i], name);
            struct stat st;
            if (stat(candidate, &st) == 0 && S_ISREG(st.st_mode))
                error_tok(site, Q39("MODULE-COLLISION", "Bundled module '%s' conflicts with %s", "同梱モジュール %s と %s が重複しています"), name, candidate);
            free(candidate);
        }
        return module;
    }
    if (module_target != TARGET_WINDOWS && path_prefix(name,"gui"))
        error_tok(site,Q39("TARGET","gui requires Windows x64","gui は Windows x64 が必要です"));
    for (module = modules; module != NULL; module = module->next) {
        size_t length = strlen(module->name);
        if (module->builtin && strncmp(name, module->name, length) == 0 && name[length] == '.') {
            error_tok(site, QMSG_0706, module->name, name + length + 1);
        }
    }
    for (module = modules; module != NULL; module = module->next) {
        if (!module->dll_name && strcmp(module->name, name) == 0) {
            if (module->state == 1) {
                import_trace();
                error_tok(site, QMSG_0634, name);
            }
            return module;
        }
    }
    if (filename == NULL) {
        for (i = 0; i < search_root_count; i++) {
            char *candidate = join_path(search_roots[i], name);
            canonical = canonical_path(candidate);
            if (canonical != NULL) {
                filename = candidate;
                break;
            }
            if (errno != ENOENT && errno != ENOTDIR) {
                error_tok(site, QMSG_0441, name, candidate, strerror(errno));
            }
            free(candidate);
        }
        if (filename == NULL) {
            import_trace();
            for (i = 0; i < search_root_count; i++) fprintf(stderr, QMSG_0641, search_roots[i]);
            error_tok(site, QMSG_0439, name);
        }
    }
    for (module = modules; module != NULL; module = module->next) {
        if (module->source != NULL && strcmp(module->source->canonical_path, canonical) == 0) {
            if (module->state == 1) {
                import_trace();
                error_tok(site, QMSG_0633, name, module->source->filename);
            }
            error_tok(site, QMSG_0440, name, module->name);
        }
    }
    if (load_depth == (int)(sizeof(load_stack) / sizeof(load_stack[0]))) error_tok(site, QMSG_0212);
    module = allocate(sizeof(*module));
    module->name = copy_name(name, strlen(name));
    module->id = module_count++;
    module->state = 1;
    module->next = modules;
    modules = module;
    module->source = read_source(filename, canonical, module);
    select_source(module->source);
    module->ast = parse(tokenize(module->source->input));
    load_stack[load_depth] = module;
    load_sites[load_depth++] = site;
    for (item = module->ast->imports; item != NULL; item = item->next) {
        ModuleImport *prior;
        for (prior = module->ast->imports; prior != item; prior = prior->next)
            if (!strcmp(prior->name, item->name) && !!prior->dll_name != !!item->dll_name)
                error_tok(item->tok, QMSG_1047, item->name);
        item->module = item->dll_name ? load_dll_import(module, item) :
                       load_module(item->name, NULL, NULL, item->tok);
    }
    bind_dll_externs(module);
    load_depth--;
    module->state = 2;
    return module;
}

Ast *load_program(const char *path, const char **roots, int root_count, Target target)
{
    Ast *program = allocate(sizeof(*program));
    char *canonical = canonical_path(path);
    char *directory;
    char *last;
    Module *module;
    Function **function_tail = &program->funcs;
    Node **global_tail = &program->globals;
    Var **variable_tail = &program->global_vars;
    Model **model_tail = &program->models;
    EnumDef **enum_tail = &program->enums;
    Interface **interface_tail = &program->interfaces;
    int i;
    if (canonical == NULL) fatal(QMSG_0051, path, strerror(errno));
    directory = copy_name(canonical, strlen(canonical));
#ifdef _WIN32
    for (last = directory; *last; last++) if (*last == '\\') *last = '/';
#endif
    last = strrchr(directory, '/');
    if (last == directory) last[1] = '\0';
    else if (last != NULL) *last = '\0';
    search_roots = allocate(((size_t)root_count + 1) * sizeof(*search_roots));
    search_roots[0] = directory;
    search_root_count = root_count + 1;
    for (i = 0; i < root_count; i++) {
        struct stat st;
        char *root = canonical_path(roots[i]);
        if (root == NULL || stat(root, &st) != 0 || !S_ISDIR(st.st_mode)) fatal(QMSG_0642, roots[i]);
        search_roots[i + 1] = root;
    }
    modules = NULL;
    module_count = 0;
    load_depth = 0;
    for (i = 0; i < BI_COUNT; i++) {
        const char *name = builtin_namespace((Builtin)i);
        if (i >= BI_TABLE_COLUMN || (i >= BI_GUI_OPEN && i < BI_FILE_OPEN && target != TARGET_WINDOWS)) continue;
        if (name != NULL && standard_module(name) == NULL) {
            Module *standard = allocate(sizeof(*standard));
            standard->name = copy_name(name, strlen(name));
            standard->builtin = 1;
            standard->state = 2;
            standard->id = module_count++;
            standard->next = modules;
            modules = standard;
        }
    }
    if(!standard_module("task")){
        Module *standard=allocate(sizeof(*standard));standard->name=copy_name("task",4);
        standard->builtin=1;standard->state=2;standard->id=module_count++;
        standard->next=modules;modules=standard;
    }
    {
        Module *io = standard_module("io");
        static const char declarations[] =
            "enum ErrorCode;\n\tno_error\n\tnot_found\n\tpermission_denied\n\talready_exists\n"
            "\tinvalid_path\n\tnot_regular_file\n\ttoo_many_open_files\n\tno_space\n"
            "\tread_only\n\tbroken_pipe\n\tresource_busy\n\tio_error\n\tunsupported_operation\n\tout_of_range\n\tsystem_error\n\tnot_directory\n\tdirectory_not_empty\n\tinvalid_data\n"
            "model Error;\n\tErrorCode code\n\tstr message\n\tstr operation\n\tstr path\n"
            "\tint_64 os_code\n\tstr source\n\tint line\n\tint column\n"
            "\tint_64 data_line\n\tint_64 data_column\n\tint record\n\tint field\n"
            "model Table;\n\tstr[] header\n\tstr[][] rows\n"
            "\tpublic const Table filter_rows(func bool(str[]) predicate);\n"
            "\t\tTable result = {header=this.header}\n"
            "\t\tfor 0 <= i < this.rows.length;\n"
            "\t\t\tif predicate(this.rows[i]);\n"
            "\t\t\t\tresult.rows.append(this.rows[i])\n"
            "\t\treturn result\n"
            "model TableGroup;\n\tstr key\n\tTable table\n";
        io->source = allocate(sizeof(*io->source));
        io->source->module = io; io->source->filename = "<standard:io>";
        io->source->canonical_path = "<standard:io>";
        io->source->input = io->source->text = copy_name(declarations, strlen(declarations));
        select_source(io->source);
        io->ast = parse(tokenize(io->source->input));
    }
    standard_source("lib",
        "enum ErrorCode;\n\tno_error\n\tio_not_found=1\n\tio_permission_denied\n\tio_already_exists\n"
        "\tio_invalid_path\n\tio_not_regular_file\n\tio_too_many_open_files\n\tio_no_space\n"
        "\tio_read_only\n\tio_broken_pipe\n\tio_resource_busy\n\tio_io_error\n\tio_unsupported_operation\n"
        "\tio_out_of_range\n\tio_system_error\n\tio_not_directory\n\tio_directory_not_empty\n\tio_invalid_data\n"
        "\ttask_cancelled=65537\n\ttask_timed_out\n\ttask_group_failed\n\ttask_invalid_state\n"
        "\tindex_out_of_range=131073\n\truntime_failure\n\tdivision_by_zero\n\tconversion_failed\n"
        "\tinvalid_input\n\tend_of_input\n\tempty_collection\n\tnon_finite_value\n\tarithmetic_overflow\n\tkey_not_found\n\tempty_option\n\tinvalid_result_access\n\tdll_load_failed\n\tdll_symbol_not_found\n\tdll_invalid_string\n\tdll_encoding_failed\n"
        "\tinvalid_window_size\n\twindow_already_open\n\twindow_creation_failed\n\twindow_operation_failed\n\tmath_domain\n\tshape_mismatch\n\tsingular_matrix\n\trank_deficient\n\tinvalid_plot_argument\n\tplot_limit\n\tplot_render_failed\n\tnet_invalid_argument=196609\n\tnet_name_not_found\n\tnet_resolve_failed\n\tnet_timeout\n\tnet_connection_refused\n\tnet_unreachable\n\tnet_connection_lost\n\tnet_tls_failed\n\tnet_certificate_invalid\n\tnet_invalid_url\n\tnet_invalid_header\n\tnet_invalid_response\n\tnet_redirect_limit\n\tnet_redirect_denied\n\tnet_size_limit\n\tnet_unavailable\n\tnet_system_error\n\tnet_address_in_use\n\tnet_address_unavailable\n\tnet_closed\n\tnet_unexpected_eof\n\tnet_resource_limit\n\tnet_message_too_large\n\tnet_protocol_error\n\tsqlite_unavailable=262145\n\tsqlite_open_failed\n\tsqlite_read_only\n\tsqlite_busy\n\tsqlite_closed\n\tsqlite_invalid_sql\n\tsqlite_multiple_statements\n\tsqlite_unsupported_statement\n\tsqlite_constraint\n\tsqlite_parameter_mismatch\n\tsqlite_column_not_found\n\tsqlite_ambiguous_column\n\tsqlite_null_value\n\tsqlite_type_mismatch\n\tsqlite_out_of_range\n\tsqlite_invalid_data\n\tsqlite_size_limit\n\tsqlite_transaction_state\n\tsqlite_io_error\n\tsqlite_system_error\n\tsqlite_invalid_argument\n"
        "model Error;\n\tErrorCode code\n\tstr message\n\tstr source\n\tint line\n\tint column\n\tstr domain\n\tError[] errors\n" QYNO_COLLECTIONS_SOURCE);
    standard_source("plot","model Point;\n\tint row\n\tint col\n\tint series\n\tint_64 index\n\tdouble x\n\tdouble y\n");
    standard_source("task",
        "enum State;\n\tpending\n\trunning\n\twaiting\n\tcancelling\n\tcompleted\n\tfailed\n\tcancelled\n"
        "enum ErrorCode;\n\tno_error\n\tcancelled\n\ttimed_out\n\tgroup_failed\n\tinvalid_state\n"
        "model Error;\n\tErrorCode code\n\tstr message\n\tstr source\n\tint line\n\tint column\n\tlib.Error[] errors\n");
    standard_source("net.ws",
        "enum Kind;\n\ttext\n\tbinary\nmodel Message;\n\tpublic net.ws.Kind kind\n\tpublic uint_8[] bytes\n");
    standard_source("net.http",
        "model Request;\n\tpublic str method\n\tpublic str path\n\tpublic lib.Option(str) query\n\tprivate str payload\n\tprivate str fields\n"
        "model Download;\n\tpublic int status\n\tpublic str url\n\tpublic str path\n\tpublic bool saved\n\tpublic int_64 written\n"
        "model Response;\n\tpublic int status\n\tpublic bool ok\n\tpublic str url\n"
        "\tprivate str payload\n\tprivate str fields\n");
    standard_source("sqlite","enum Mode;\n\tdeferred\n\timmediate\n\texclusive\nenum ErrorCode;\n\tno_error\n\tunavailable\n\topen_failed\n\tread_only\n\tbusy\n\tclosed\n\tinvalid_sql\n\tmultiple_statements\n\tunsupported_statement\n\tconstraint\n\tparameter_mismatch\n\tcolumn_not_found\n\tambiguous_column\n\tnull_value\n\ttype_mismatch\n\tout_of_range\n\tinvalid_data\n\tsize_limit\n\ttransaction_state\n\tio_error\n\tsystem_error\n\tinvalid_argument\nmodel Error;\n\tErrorCode code\n\tstr message\n\tstr operation\n\tstr path\n\tint sqlite_code\n\tstr source\n\tint line\n\tint column\nenum Kind;\n\tmissing\n\tinteger\n\treal\n\ttext\n\tblob\nmodel Row;\n\tprivate str[] names\n\tprivate str[] cells\nmodel Rows;\n\tstr[] columns\n\tRow[] rows\n");
    standard_source("json",
        "enum Kind;\n\tnull_value\n\tboolean\n\tnumber\n\tstring\n\tarray\n\tobject\n"
        "model Value;\n\tpublic Kind kind\n\tprivate int count\n\tprivate str raw\n");
    standard_source("net.url",
        "model Url;\n\tpublic str scheme\n\tpublic str host\n\tpublic int port\n"
        "\tpublic bool explicit_port\n\tpublic str path\n"
        "\tpublic lib.Option(str) query\n\tpublic lib.Option(str) fragment\n"
        "\tprivate str canonical\n\tpublic const str text();\n\t\treturn this.canonical\n");
    standard_source("net.udp","model Datagram;\n\tpublic net.Endpoint peer\n\tpublic uint_8[] bytes\n");
    standard_source("net",
        "model Endpoint;\n\tpublic str address\n\tpublic int port\n\tpublic net.Family family\n"
        "enum Family;\n\tany\n\tipv4\n\tipv6\n"
        "enum ErrorCode;\n\tno_error\n\tinvalid_argument\n\tname_not_found\n\tresolve_failed\n\ttimeout\n\tconnection_refused\n\tunreachable\n\tconnection_lost\n\ttls_failed\n\tcertificate_invalid\n\tinvalid_url\n\tinvalid_header\n\tinvalid_response\n\tredirect_limit\n\tredirect_denied\n\tsize_limit\n\tunavailable\n\tsystem_error\n\taddress_in_use\n\taddress_unavailable\n\tclosed\n\tunexpected_eof\n\tresource_limit\n\tmessage_too_large\n\tprotocol_error\n"
        "model Error;\n\tErrorCode code\n\tstr message\n\tstr operation\n\tstr host\n\tint_64 os_code\n\tstr source\n\tint line\n\tint column\n");
    /* Qualified spellings are printable but cannot be selected as enum members.
     * Common codes are obtained from their nominal io/task constants. */
    {EnumDef *e;EnumMember *member;
     for(e=standard_module("lib")->ast->enums;e;e=e->next)if(!strcmp(e->name,"ErrorCode"))
        for(member=e->members;member;member=member->next){
            const char *ns=!strncmp(member->name,"sqlite_",7)?"sqlite":!strncmp(member->name,"io_",3)?"io":!strncmp(member->name,"task_",5)?"task":!strncmp(member->name,"net_",4)?"net":NULL;
            if(ns){const char *name=member->name+(!strcmp(ns,"sqlite")?7:strlen(ns)+1);size_t n=strlen(ns)+strlen(name)+12;
                char *full=allocate(n);snprintf(full,n,"%s.ErrorCode.%s",ns,name);member->name=full;member->symbol->name=full;member->symbol->name_len=(int)strlen(full);}
        }}
    standard_source("io.file","enum SeekOrigin;\n\tbegin\n\tcurrent\n\tend\n");
    standard_source("io.path","enum PathKind;\n\tother\n\tregular_file\n\tdirectory\n\tlink\n"
        "model PathInfo;\n\tPathKind kind\n\tbool has_size\n\tint_64 size_bytes\n\tquadruple modified_at\n");
#define GUI_MEMBER(name) "\t" #name "\n"
#define GUI_KEY_NAME(name, vk) GUI_MEMBER(name)
#define GUI_FIELD(type, name) "\t" #type " " #name "\n"
    if (target == TARGET_WINDOWS) standard_source("gui",
        "enum EventKind;\n" GUI_EVENT_KINDS(GUI_MEMBER)
        "enum Key;\n" GUI_KEYS(GUI_KEY_NAME)
        "enum MouseButton;\n" GUI_BUTTONS(GUI_MEMBER)
        "enum Theme;\n\tsystem\n\tlight\n\tdark\n"
        "enum ScaleMode;\n" GUI_SCALE_MODES(GUI_MEMBER)
        "model Event;\n" GUI_FIELDS(GUI_FIELD));
#undef GUI_MEMBER
#undef GUI_KEY_NAME
#undef GUI_FIELD
    standard_source("time",standard_time_source);
    standard_source("random","model Random;\n\tprivate uint_64 a\n\tprivate uint_64 b\n\tprivate uint_64 c\n\tprivate uint_64 d\n\tvoid init(uint_64 seed=0);\n\t\trandom._seed(ref this,seed)\n");
    dll_slots = 0;
    module_target = target;
    program->entry = load_module("", path, canonical, NULL);
    program->dll_slots = dll_slots;
    program->modules = modules;
    for (module = modules; module != NULL; module = module->next) {
        if (module->ast && module->ast->print_literals) {
            select_source(module->source);
            finish_print_literals(module->ast);
        }
    }
    /* 所有モジュールは Token.source に残す。リストだけを出力単位へ連結する。 */
    for (module = modules; module != NULL; module = module->next) {
        if (!module->ast) continue;
        *enum_tail=module->ast->enums;while(*enum_tail)enum_tail=&(*enum_tail)->next;
        *interface_tail = module->ast->interfaces;
        while (*interface_tail) interface_tail = &(*interface_tail)->next;
        *model_tail = module->ast->models;
        while (*model_tail) model_tail = &(*model_tail)->next;
        *function_tail = module->ast->funcs;
        while (*function_tail != NULL) function_tail = &(*function_tail)->next;
        *global_tail = module->ast->globals;
        while (*global_tail != NULL) global_tail = &(*global_tail)->next;
        *variable_tail = module->ast->global_vars;
        while (*variable_tail != NULL) variable_tail = &(*variable_tail)->next;
    }
    return program;
}

static Symbol namespace_symbol(Module *module)
{
    Symbol symbol = {0};
    symbol.kind = SYM_MODULE;
    symbol.module = module;
    return symbol;
}

static Symbol exported_symbol(Module *module, const char *name)
{
    Symbol symbol = {0};
    Function *function;
    Var *constant;
    if (module->dll_name) {
        if (dll_has_hwnd(module) && !strcmp(name, "HWND")) {
            symbol.kind = SYM_HWND;
            return symbol;
        }
        for (constant = module->dll_constants; constant; constant = constant->next) {
            if (name_matches(constant->name, constant->name_len, name)) {
                symbol.kind = SYM_CONSTANT;
                symbol.constant = constant;
                return symbol;
            }
        }
        for (function = module->ast->funcs; function; function = function->next)
            if (function->dll == module && name_matches(function->name, function->name_len, name)) {
                symbol.kind = SYM_FUNCTION;
                symbol.function = function;
                break;
            }
        return symbol;
    }
    if (module->builtin) {
        if (!strcmp(module->name, "io") && !strcmp(name, "File")) {
            symbol.kind = SYM_FILE;
            return symbol;
        }
        char *qualified = malloc(strlen(module->name) + strlen(name) + 2);
        const char *dot = strchr(name, '.');
        Module *child;
        sprintf(qualified, "%s.%s", module->name, name);
        child = standard_module(qualified);
        free(qualified);
        if (child != NULL) return namespace_symbol(child);
        if (dot != NULL) {
            char *prefix = copy_name(name, (size_t)(dot - name));
            Symbol parent = exported_symbol(module, prefix);
            free(prefix);
            if (parent.kind == SYM_MODULE) return exported_symbol(parent.module, dot + 1);
            if (parent.kind == SYM_ENUM) {
                EnumMember *m = enum_find(parent.enumeration, dot + 1);
                if (m) { symbol.kind = SYM_CONSTANT; symbol.constant = m->symbol; }
            }
            return symbol;
        }
        Token ns = {0};
        Token member = {0};
        int builtin;
        ns.loc = module->name;
        ns.len = (int)strlen(module->name);
        member.loc = name;
        member.len = (int)strlen(name);
        builtin = builtin_find(&ns, &member);
        if (builtin >= 0) {
            symbol.kind = SYM_BUILTIN;
            symbol.builtin = builtin;
        }
        if (symbol.kind != SYM_NONE || !module->ast) return symbol;
    }
    { EnumDef *e;
      for(e=module->ast->enums;e;e=e->next)if(e->tok->source->module==module){
          size_t n=strlen(e->name);
          if(!strcmp(e->name,name)){symbol.kind=SYM_ENUM;symbol.enumeration=e;return symbol;}
          if(!strncmp(e->name,name,n)&&name[n]=='.'){
              EnumMember *m=enum_find(e,name+n+1);
              if(m){symbol.kind=SYM_CONSTANT;symbol.constant=m->symbol;return symbol;}
          }
      }
    }
    if (strchr(name, '.') != NULL) return symbol;
    { Interface *in;
      for (in = module->ast->interfaces; in; in = in->next)
          if (in->tok->source->module == module && strcmp(in->name, name) == 0) {
              symbol.kind = SYM_INTERFACE; symbol.contract = in; return symbol;
          }
    }
    { Model *m;
      for (m = module->ast->models; m; m = m->next)
          if (m->tok->source->module == module && strcmp(m->name, name) == 0) {
              symbol.kind = SYM_MODEL; symbol.model = m; return symbol;
          }
    }
    for (function = module->ast->funcs; function != NULL; function = function->next) {
        if (!function->dll && !function->model && function->tok->source->module == module && name_matches(function->name, function->name_len, name)) {
            symbol.kind = SYM_FUNCTION;
            symbol.function = function;
            return symbol;
        }
    }
    for (constant = module->ast->global_vars; constant != NULL; constant = constant->next) {
        if (constant->tok->source->module == module && name_matches(constant->name, constant->name_len, name)) {
            symbol.kind = SYM_CONSTANT;
            symbol.constant = constant;
            return symbol;
        }
    }
    return symbol;
}

static Symbol direct_symbol(Module *owner, const char *name)
{
    Symbol symbol = {0};
    ModuleImport *item;
    Module *standard;
    size_t length;
    standard = standard_module(name);
    if (standard != NULL) return namespace_symbol(standard);
    for (standard = modules; standard != NULL; standard = standard->next) {
        if (!standard->builtin) continue;
        length = strlen(standard->name);
        if (strncmp(name, standard->name, length) == 0 && name[length] == '.') {
            symbol = exported_symbol(standard, name + length + 1);
            if (symbol.kind != SYM_NONE) return symbol;
        }
    }
    {
        symbol = exported_symbol(owner, name);
        if (symbol.kind != SYM_NONE) return symbol;
    }
    for (item = owner->ast->imports; item != NULL; item = item->next) {
        length = strlen(item->name);
        if (!item->member && strcmp(name, item->name) == 0) return namespace_symbol(item->module);
        if (strncmp(name, item->name, length) == 0 && name[length] == '.' &&
            import_has_name(item, name + length + 1)) {
            symbol = exported_symbol(item->module, name + length + 1);
            if (symbol.kind != SYM_NONE) return symbol;
        }
    }
    return symbol;
}

static int same_symbol(Symbol a, Symbol b)
{
    if (a.kind != b.kind) return 0;
    switch (a.kind) {
    case SYM_FILE:
    case SYM_HWND: return 1;
    case SYM_ENUM: return a.enumeration == b.enumeration;
    case SYM_MODEL: return a.model == b.model;
    case SYM_INTERFACE: return a.contract == b.contract;
    case SYM_MODULE: return a.module == b.module;
    case SYM_FUNCTION: return a.function == b.function;
    case SYM_CONSTANT: return a.constant == b.constant;
    case SYM_BUILTIN: return a.builtin == b.builtin;
    default: return 1;
    }
}

static void resolve_using(Using *u);
static int symbol_accessible(Symbol symbol,Module *owner);

/* These standard types are available by qualification or selective using. */
static int qualified_standard_name(Module *module,const char *name)
{
    if (!module->builtin) return 0;
    if (!strcmp(module->name, "io") && (!strcmp(name, "Table") || !strcmp(name, "TableGroup"))) return 1;
    return (!strcmp(module->name,"lib")||!strcmp(module->name,"task")||!strcmp(module->name,"net"))&&
        (!strcmp(name,"Error")||!strcmp(name,"ErrorCode"));
}
static Symbol using_symbol(Using *u, const char *name)
{
    Symbol symbol = {0};
    const char *last;
    size_t length;
    if (u->alias != NULL) {
        length = (size_t)u->alias->len;
        if (strncmp(name, u->alias->loc, length) != 0 || (name[length] != '\0' && name[length] != '.')) return symbol;
        resolve_using(u);
        if (u->target_module) {
            if (name[length] == '\0') return namespace_symbol(u->target_module);
            return exported_symbol(u->target_module, name + length + 1);
        }
        if (!name[length] && u->target_function) {
            symbol.kind = SYM_FUNCTION;
            symbol.function = u->target_function;
        }
        if (!name[length] && u->target_file) symbol.kind = SYM_FILE;
        if (name[length] == '\0' && u->target_builtin >= 0) {
            symbol.kind = SYM_BUILTIN;
            symbol.builtin = u->target_builtin;
        }
        return symbol;
    }
    resolve_using(u);
    if (u->target_module != NULL) {
        if(qualified_standard_name(u->target_module,name))return symbol;
        if (!strcmp(u->target_module->name,"random") && random_builtin_find(name, (int)strlen(name)) >= 0) {
            int op = random_operation(random_builtin_find(name, (int)strlen(name)));
            if (op >= 1 && op <= 5) return symbol;
        }
        Symbol candidate=exported_symbol(u->target_module,name);
        return symbol_accessible(candidate,u->tok->source->module)?candidate:symbol;
    }
    if(u->target_enum&&strchr(name,'.')){
        size_t n=strlen(u->target_enum->name);
        const char *short_name=strrchr(u->path,'.');short_name=short_name?short_name+1:u->path;n=strlen(short_name);
        if(!strncmp(name,short_name,n)&&name[n]=='.'){
            EnumMember *m=enum_find(u->target_enum,name+n+1);
            if(m){symbol.kind=SYM_CONSTANT;symbol.constant=m->symbol;}
        }
        return symbol;
    }
    if (strchr(name, '.') != NULL) return symbol;
    last = strrchr(u->path, '.');
    last = last != NULL ? last + 1 : u->path;
    if (strcmp(last, name) != 0) return symbol;
    if (u->target_file) symbol.kind = SYM_FILE;
    else if (u->target_hwnd) symbol.kind = SYM_HWND;
    else if(u->target_enum){symbol.kind=SYM_ENUM;symbol.enumeration=u->target_enum;}
    else if (u->target_model != NULL) {
        symbol.kind = SYM_MODEL; symbol.model = u->target_model;
    } else if (u->target_interface != NULL) {
        symbol.kind = SYM_INTERFACE; symbol.contract = u->target_interface;
    } else if (u->target_function != NULL) {
        symbol.kind = SYM_FUNCTION;
        symbol.function = u->target_function;
    } else if (u->target_constant != NULL) {
        symbol.kind = SYM_CONSTANT;
        symbol.constant = u->target_constant;
    } else {
        symbol.kind = SYM_BUILTIN;
        symbol.builtin = u->target_builtin;
    }
    return symbol;
}

static void merge_symbol(Symbol *result, Symbol candidate, Token *site, const char *name)
{
    if (candidate.kind == SYM_NONE) return;
    if (result->kind != SYM_NONE && !same_symbol(*result, candidate)) error_tok(site, Q39("AMBIGUOUS","Qualify the ambiguous name %s","修飾名で %s を指定してください"),name);
    *result = candidate;
}

static int symbol_accessible(Symbol symbol,Module *owner)
{
    Token *declaration=NULL;int private=0;
    switch(symbol.kind){
    case SYM_ENUM:private=symbol.enumeration->is_private;declaration=symbol.enumeration->tok;break;
    case SYM_MODEL:private=symbol.model->is_private;declaration=symbol.model->tok;break;
    case SYM_INTERFACE:private=symbol.contract->is_private;declaration=symbol.contract->tok;break;
    case SYM_FUNCTION:private=symbol.function->is_private;declaration=symbol.function->tok;break;
    case SYM_CONSTANT:private=symbol.constant->enum_member?symbol.constant->enum_member->owner->is_private:symbol.constant->is_private;declaration=symbol.constant->tok;break;
    default:break;
    }
    return !private || declaration->source->module==owner;
}
static void require_symbol_access(Symbol symbol,Module *owner,Token *site,const char *name)
{
    if(!symbol_accessible(symbol,owner))error_tok(site,QMSG_0309,name);
}

static Symbol scoped_symbol(Module *owner, const char *name, Using *scope, Using *skip, Token *site)
{
    if (!owner->builtin) check_moved(site, name);
    require_import(owner, name, site);
    Symbol result = direct_symbol(owner, name);
    Using *u;
    /* 修飾された直接参照は using を経由しない。衝突は宣言の検証で報告する。 */
    if (result.kind != SYM_NONE) { require_symbol_access(result,owner,site,name);return result; }
    for (u = scope; u != NULL; u = u->vnext) {
        /* using の参照先は直接名か名前空間の別名から解決する。
         * 無関係な選択 using を再帰的に展開しない。 */
        if (u != skip && (skip == NULL || u->alias != NULL)) {
            Symbol candidate=using_symbol(u,name);
            if(u->alias)require_symbol_access(candidate,owner,site,name);
            if(symbol_accessible(candidate,owner))merge_symbol(&result,candidate,site,name);
        }
    }
    for (u = owner->ast->usings; u != NULL; u = u->next) {
        if (u != skip && (skip == NULL || u->alias != NULL)) {
            Symbol candidate=using_symbol(u,name);
            if(u->alias)require_symbol_access(candidate,owner,site,name);
            if(symbol_accessible(candidate,owner))merge_symbol(&result,candidate,site,name);
        }
    }
    return result;
}

/* Diagnose only failed lookups, so user declarations keep their own names. */
static void diagnose_renamed(Module *owner,const char *name,Using *scope,Using *skip,Token *site)
{
    const char *dot=strrchr(name,'.'),*replacement;Using *u;
    if(dot){
        char *prefix=copy_name(name,(size_t)(dot-name));
        Symbol parent=scoped_symbol(owner,prefix,scope,skip,site);free(prefix);
        if(parent.kind==SYM_MODULE&&parent.module->builtin&&
           (replacement=builtin_replacement(parent.module->name,dot+1)))
            error_tok(site,QMSG_0048,name,parent.module->name,replacement);
        return;
    }
    for(u=scope;u;u=u->vnext)if(u!=skip&&u->state==2&&!u->alias&&u->target_module&&u->target_module->builtin&&
        (replacement=builtin_replacement(u->target_module->name,name)))
            error_tok(site,QMSG_0047,name,replacement);
    for(u=owner->ast->usings;u;u=u->next)if(u!=skip&&u->state==2&&!u->alias&&u->target_module&&u->target_module->builtin&&
        (replacement=builtin_replacement(u->target_module->name,name)))
            error_tok(site,QMSG_0047,name,replacement);
}

static void resolve_using(Using *u)
{
    Symbol target;
    if (u->state == 2) return;
    if (u->state == 1) error_tok(u->path_tok, QMSG_0363, u->path);
    u->state = 1;
    target = scoped_symbol(u->tok->source->module, u->path, u->scope, u, u->path_tok);
    if(target.kind==SYM_NONE)diagnose_renamed(u->tok->source->module,u->path,u->scope,u,u->path_tok);
    if (target.kind == SYM_NONE) error_tok(u->path_tok, QMSG_0364, u->path);
    if (u->alias != NULL && target.kind != SYM_MODULE &&
        target.kind != SYM_FILE && target.kind != SYM_MODEL && target.kind != SYM_INTERFACE && target.kind != SYM_ENUM &&
        target.kind != SYM_BUILTIN && target.kind != SYM_FUNCTION)
        error_tok(u->alias, QMSG_0095, u->path);
    u->target_file = target.kind == SYM_FILE;
    u->target_hwnd = target.kind == SYM_HWND;
    u->target_enum = target.enumeration;
    u->target_model = target.model;
    u->target_interface = target.contract;
    u->target_module = target.module;
    u->target_function = target.function;
    u->target_constant = target.constant;
    if (target.kind == SYM_BUILTIN) u->target_builtin = target.builtin;
    u->state = 2;
}

static int import_root(Module *owner, const char *name)
{
    ModuleImport *item;
    Module *standard;
    for (standard = modules; standard != NULL; standard = standard->next) {
        const char *dot;
        size_t length;
        if (!standard->builtin) continue;
        if (!implicit_module(standard->name)) continue;
        dot = strchr(standard->name, '.');
        length = dot != NULL ? (size_t)(dot - standard->name) : strlen(standard->name);
        if (strlen(name) == length && memcmp(standard->name, name, length) == 0) return 1;
    }
    for (item = owner->ast->imports; item != NULL; item = item->next) {
        const char *dot = strchr(item->name, '.');
        size_t length = dot != NULL ? (size_t)(dot - item->name) : strlen(item->name);
        if (strlen(name) == length && memcmp(item->name, name, length) == 0) return 1;
    }
    return 0;
}

static void introduced_name(Using *u, const char *name, Symbol symbol)
{
    Module *owner = u->tok->source->module;
    if (!u->alias && symbol.kind == SYM_BUILTIN && builtin_is_random(symbol.builtin) &&
        random_operation(symbol.builtin) >= 1 && random_operation(symbol.builtin) <= 5) {
        if (u->target_module) return;
        error_tok(u->path_tok, Q39("NAME","Use an alias for the type name '%s'","型名 %s には別名が必要です"),name);
    }
    Symbol direct = direct_symbol(owner, name);
    Using *other;
    Var *local;
    if ((direct.kind != SYM_NONE && !same_symbol(direct, symbol)) ||
        (import_root(owner, name) && direct.kind == SYM_NONE)) {
        error_tok(u->path_tok, QMSG_0358, u->path, name);
    }
    for (local = u->locals; local != NULL; local = local->vnext) {
        if (name_matches(local->name, local->name_len, name)) error_tok(u->path_tok, QMSG_0359, u->path, name, local->tok->source->filename, local->tok->line);
    }
    for (other = u->scope; other != NULL; other = other->vnext) {
        Symbol candidate = using_symbol(other, name);
        if (candidate.kind != SYM_NONE && !same_symbol(candidate, symbol)) {
            error_tok(u->path_tok, Q39("AMBIGUOUS","%s introduces ambiguous %s (also in %s at %s:%d)","%s で %s が重複します（%s、%s:%d）"), u->path, name, other->path, other->tok->source->filename, other->tok->line);
        }
    }
    for (other = owner->ast->usings; other != NULL; other = other->next) {
        Symbol candidate;
        if (other == u) continue;
        candidate = using_symbol(other, name);
        if (candidate.kind != SYM_NONE && !same_symbol(candidate, symbol)) {
            error_tok(u->path_tok, Q39("AMBIGUOUS","%s introduces ambiguous %s (also in %s at %s:%d)","%s で %s が重複します（%s、%s:%d）"), u->path, name, other->path, other->tok->source->filename, other->tok->line);
        }
    }
}

static void validate_using(Using *u)
{
    Module *target = u->target_module;
    Symbol symbol = {0};
    Function *fn;
    Var *v;
    if (u->alias != NULL) {
        char *name = copy_name(u->alias->loc, (size_t)u->alias->len);
        introduced_name(u, name, using_symbol(u, name));
        free(name);
    } else if (target == NULL) {
        const char *name = strrchr(u->path, '.');
        name = name != NULL ? name + 1 : u->path;
        introduced_name(u, name, using_symbol(u, name));
    } else if (target->builtin) {
        if (target->ast) {
            EnumDef *e; Model *m; Var *v;
            for(v=target->ast->global_vars;v;v=v->next)if(v->tok->source->module==target&&!v->is_private){symbol.kind=SYM_CONSTANT;symbol.constant=v;{char *name=copy_name(v->name,(size_t)v->name_len);introduced_name(u,name,symbol);free(name);}}
            for (e=target->ast->enums;e;e=e->next) if(e->tok->source->module==target&&!qualified_standard_name(target,e->name)) {
                symbol.kind=SYM_ENUM; symbol.enumeration=e; introduced_name(u,e->name,symbol);
            }
            for (m=target->ast->models;m;m=m->next) if(m->tok->source->module==target&&!qualified_standard_name(target,m->name)) {
                symbol.kind=SYM_MODEL; symbol.model=m; introduced_name(u,m->name,symbol);
            }
        }
        Module *child;
        size_t n = strlen(target->name);
        int b;
        for (child = modules; child != NULL; child = child->next) {
            if (child->builtin && strncmp(child->name, target->name, n) == 0 && child->name[n] == '.' && strchr(child->name + n + 1, '.') == NULL)
                introduced_name(u, child->name + n + 1, namespace_symbol(child));
        }
        for (b = 0; b < BI_COUNT; b++) {
            const char *ns = builtin_namespace((Builtin)b);
            if (ns == NULL || strcmp(ns, target->name) != 0) continue;
            symbol.kind = SYM_BUILTIN;
            symbol.builtin = b;
            if (b==BI_MATH_I_UNIT) continue;
            introduced_name(u, builtin_name((Builtin)b), symbol);
        }
    } else {
        Model *m; Interface *in;EnumDef *e;
        if (dll_has_hwnd(target)) {
            symbol.kind = SYM_HWND;
            introduced_name(u, "HWND", symbol);
        }
        for (v = target->dll_constants; v; v = v->next) {
            symbol.kind = SYM_CONSTANT;
            symbol.constant = v;
            introduced_name(u, v->name, symbol);
        }
        for(e=target->ast->enums;e;e=e->next)if(e->tok->source->module==target&&(!e->is_private||target==u->tok->source->module)){symbol.kind=SYM_ENUM;symbol.enumeration=e;introduced_name(u,e->name,symbol);}
        for (in = target->ast->interfaces; in; in = in->next) if (in->tok->source->module == target && (!in->is_private || target==u->tok->source->module)) {
            symbol.kind = SYM_INTERFACE; symbol.contract = in; introduced_name(u, in->name, symbol);
        }
        for (m = target->ast->models; m; m = m->next) if (m->tok->source->module == target && (!m->is_private || target==u->tok->source->module)) {
            symbol.kind = SYM_MODEL; symbol.model = m; introduced_name(u, m->name, symbol);
        }
        for (fn = target->ast->funcs; fn != NULL; fn = fn->next) {
            if (target->dll_name) {
                if (fn->dll != target) continue;
            } else if (fn->dll || fn->model || fn->tok->source->module != target ||
                       (fn->is_private && target != u->tok->source->module)) {
                continue;
            }
            symbol.kind = SYM_FUNCTION;
            symbol.function = fn;
            {
                char *name = copy_name(fn->name, (size_t)fn->name_len);
                introduced_name(u, name, symbol);
                free(name);
            }
        }
        for (v = target->ast->global_vars; v != NULL; v = v->next) {
            if (v->tok->source->module != target || (v->is_private && target!=u->tok->source->module)) continue;
            symbol.kind = SYM_CONSTANT;
            symbol.constant = v;
            {
                char *name = copy_name(v->name, (size_t)v->name_len);
                introduced_name(u, name, symbol);
                free(name);
            }
        }
    }
}

void check_range_binding(Token *site, Var *local, Using *scope)
{
    if (token_matches(site, "_")) return;
    Module *owner = site->source->module;
    Token *previous = local ? local->tok : NULL;
    char *name = copy_name(site->loc, (size_t)site->len);
    if (!previous) {
        Symbol symbol = direct_symbol(owner, name);
        if (symbol.kind == SYM_CONSTANT) previous = symbol.constant->tok;
    }
    for (Using *u = scope; !previous && u; u = u->vnext)
        if (using_symbol(u, name).kind != SYM_NONE && !(u->target_module && using_symbol(u,name).builtin==BI_MATH_I_UNIT)) previous = u->tok;
    for (Using *u = owner->ast->usings; !previous && u; u = u->next)
        if (using_symbol(u, name).kind != SYM_NONE && !(u->target_module && using_symbol(u,name).builtin==BI_MATH_I_UNIT)) previous = u->tok;
    if (previous)
        error_tok(site, Q37("SHADOW", "Range name %s hides the declaration on line %d. Choose another name or _",
                           "範囲名 %s は %d 行目の宣言と重なります。別の名前か _ を指定してください"),
                  name, previous->line);
    free(name);
}

static void validate_declaration(Token *site, Using *scope)
{
    Module *owner = site->source->module;
    char *name = copy_name(site->loc, (size_t)site->len);
    Using *u;
    if (import_root(owner, name)) error_tok(site, QMSG_0585, name);
    for (u = scope; u != NULL; u = u->vnext) {
        if (using_symbol(u,name).kind==SYM_BUILTIN && using_symbol(u,name).builtin==BI_MATH_I_UNIT) {
            if (u->target_module) continue;
            error_tok(site,Q37("I-CONFLICT","Name conflicts with math.i on line %d. Use an alias","%d 行目の math.i と衝突します。別名を使用してください"),u->tok->line);
        }
        if (using_symbol(u, name).kind != SYM_NONE) error_tok(site, QMSG_0586, name, u->path);
    }
    for (u = owner->ast->usings; u != NULL; u = u->next) {
        Symbol symbol = using_symbol(u, name);
        if (using_symbol(u,name).kind==SYM_BUILTIN && using_symbol(u,name).builtin==BI_MATH_I_UNIT) {
            if (u->target_module) continue;
            error_tok(site,Q37("I-CONFLICT","Name conflicts with math.i on line %d. Use an alias","%d 行目の math.i と衝突します。別名を使用してください"),u->tok->line);
        }
        /* 同じ宣言を自身の using として数えない。通常は導入時にも診断する。 */
        if (symbol.kind != SYM_NONE &&
            !(symbol.kind == SYM_FUNCTION && symbol.function->tok == site) &&
            !(symbol.kind == SYM_CONSTANT && symbol.constant->tok == site) &&
            !(symbol.kind == SYM_ENUM && symbol.enumeration->tok == site) &&
            !(symbol.kind == SYM_MODEL && symbol.model->tok == site) &&
            !(symbol.kind == SYM_INTERFACE && symbol.contract->tok == site)) {
            error_tok(site, QMSG_0586, name, u->path);
        }
    }
    free(name);
}

void validate_module_names(Ast *program)
{
    Module *module;
    Function *fn;
    Var *v;
    for (module = program->modules; module != NULL; module = module->next) {
        Using *u;
        if (module->builtin) continue;
        for (ModuleImport *item = module->ast->imports; item; item = item->next) {
            if (item->member) {

                char *name = copy_name(item->member->loc, (size_t)item->member->len);
                Symbol selected = exported_symbol(item->module, name);
                if (item->module->builtin) {
                    if (selected.kind == SYM_NONE || selected.kind == SYM_MODULE ||
                        name[0] == '_' || !symbol_accessible(selected, module))
                        error_tok(item->member, Q39("SELECT","No public member '%s'","公開メンバー %s がありません"), name);
                } else if (!(item->dll_name && (selected.kind == SYM_HWND || selected.kind == SYM_CONSTANT)) &&
                    (selected.kind != SYM_FUNCTION || selected.function->is_private))
                    error_tok(item->member, item->dll_name ? QMSG_1048 : QMSG_1046, item->name, name);
                free(name);
            }
        }
        for (u = module->ast->all_usings; u != NULL; u = u->all_next) resolve_using(u);
        for (TypeAlias *a=module->ast->aliases; a; a=a->all_next) {
            validate_declaration(a->name, a->scope);
        }
        for (u = module->ast->all_usings; u != NULL; u = u->all_next) validate_using(u);
    }
    { Interface *in; for (in = program->interfaces; in; in = in->next) {
        Function *method; validate_declaration(in->tok, NULL);
        for (method = in->methods; method; method = method->next) {
            Var *p; for (p = method->params; p; p = p->next) validate_declaration(p->tok, p->usings);
        }
      }
    }
    { EnumDef *e;for(e=program->enums;e;e=e->next)validate_declaration(e->tok,NULL); }
    { Model *m; for (m = program->models; m; m = m->next) validate_declaration(m->tok, NULL); }
    for (fn = program->funcs; fn != NULL; fn = fn->next) {
        if (fn->dll) continue;
        if (!fn->model) validate_declaration(fn->tok, NULL);
        if (!fn->model && fn->tok->source->module != program->entry && token_matches(fn->tok, "main")) error_tok(fn->tok, QMSG_0521);
        for (v = fn->params; v != NULL; v = v->next) validate_declaration(v->tok, v->usings);
        for (v = fn->locals; v != NULL; v = v->next)
            if (v->name_len != 0) {
                if (v->is_loop) check_range_binding(v->tok, NULL, v->usings);
                validate_declaration(v->tok, v->usings);
            }
    }
    for (v = program->global_vars; v != NULL; v = v->next) validate_declaration(v->tok, NULL);
}

int is_standard_print(const Node *call)
{
    if (call->kind != ND_CALL || !call->call_stmt || call->var || !call->name) return 0;
    Symbol symbol = scoped_symbol(call->tok->source->module, call->name, call->usings, NULL, call->tok);
    return symbol.kind == SYM_BUILTIN && symbol.builtin == BI_IO_PRINT;
}

void resolve_module_name(Node *node)
{
    Module *owner = node->tok->source->module;
    char *name = node->name != NULL ? node->name : copy_name(node->tok->loc, (size_t)node->tok->len);
    Symbol symbol = scoped_symbol(owner, name, node->usings, NULL, node->tok);
    /* Qualified constant aggregates (including forward declarations and using
     * aliases) share the ordinary field/method checker and its permissions. */
    if (symbol.kind == SYM_NONE && (node->kind == ND_VAR || node->kind == ND_CALL)) {
        char *dot, *last = strrchr(name, '.'); int has_constant = 0;
        for (dot = strchr(name, '.'); dot; dot = strchr(dot + 1, '.')) {
            char *prefix = copy_name(name, (size_t)(dot - name));
            Symbol base_symbol = scoped_symbol(owner, prefix, node->usings, NULL, node->tok);
            free(prefix);
            if (base_symbol.kind == SYM_CONSTANT ||
                (base_symbol.kind == SYM_BUILTIN && base_symbol.builtin == BI_MATH_I_UNIT)) {
                has_constant = 1;
                break;
            }
        }
        if (has_constant && last && (node->kind == ND_CALL ||
            (strcmp(last + 1, "length") && strcmp(last + 1, "addr")))) {
            Node *base = allocate(sizeof(*base)); Token *member = node->tok;
            size_t component = 0; char *p;
            for (p = name; p <= last; p++) if (*p == '.') component++;
            while (component-- && member->next && member->next->next) member = member->next->next;
            *base = *node; base->kind = ND_VAR; base->name = copy_name(name, (size_t)(last - name));
            base->lhs = base->rhs = base->next = NULL; base->nargs = 0;
            resolve_module_name(base);
            if (node->kind == ND_CALL) { node->kind = ND_MODEL_METHOD; node->rhs = node->lhs; }
            else node->kind = ND_FIELD;
            node->lhs = base; node->name = copy_name(last + 1, strlen(last + 1)); node->tok = member;
            return;
        }
    }
    if (symbol.kind == SYM_NONE && node->kind == ND_VAR) {
        char *dot = strrchr(name, '.');
        if (dot != NULL && (strcmp(dot + 1, "length") == 0 || strcmp(dot + 1, "addr") == 0 || strcmp(dot + 1, "value") == 0)) {
            Node *base = allocate(sizeof(*base));
            *base = *node;
            base->name = copy_name(name, (size_t)(dot - name));
            base->next = NULL;
            resolve_module_name(base);
            if (strcmp(dot + 1, "value") == 0) {
                if (base->kind != ND_VAR) error_tok(node->tok, QMSG_0073);
                node->var = base->var;
            } else {
                node->kind = strcmp(dot + 1, "length") == 0 ? ND_LENGTH : ND_ADDR;
                if (node->kind == ND_ADDR && base->kind != ND_VAR) error_tok(node->tok, QMSG_0071);
                node->lhs = base;
            }
            return;
        }
    }
    if(node->kind==ND_CALL&&symbol.kind==SYM_CONSTANT){
        Node *callee=allocate(sizeof(*callee));callee->kind=ND_VAR;callee->var=symbol.constant;callee->tok=node->tok;
        node->kind=ND_INVOKE;node->rhs=callee;return;
    }
    if (node->kind == ND_CALL) {
        if(symbol.kind==SYM_ENUM){node->kind=ND_ENUM_CONVERT;node->cmp_ty=symbol.enumeration->ty;return;}
        if (symbol.kind == SYM_INTERFACE) error_tok(node->tok, QMSG_0258);
        if (symbol.kind == SYM_MODEL) {
            if (node->nargs) error_tok(node->tok, QMSG_0455);
            node->kind = ND_MODEL_INIT; node->cmp_ty = symbol.model->ty; return;
        }
        if (symbol.kind == SYM_FUNCTION) {
            node->func = symbol.function;
            return;
        }
        if (symbol.kind == SYM_BUILTIN) {
            node->kind = ND_BUILTIN;
            node->val = symbol.builtin;
            if (node->val >= BI_MATH_PI && node->val <= BI_MATH_LN10)
                error_tok(node->tok,QMSG_1107,name);
            return;
        }
        if (symbol.kind == SYM_NONE) {
            if (node->fallback_builtin) {
                node->kind = ND_BUILTIN;
                node->val = node->fallback_builtin - 1;
                return;
            }
            const char *member = strrchr(name, '.');
            member = member ? member + 1 : name;
            if (!strcmp(member, "print") || !strcmp(member, "input"))
                error_tok(node->tok, QMSG_0045, name, member);
            diagnose_renamed(owner,name,node->usings,NULL,node->tok);
            const char *ns = builtin_namespace_of(name, (int)strlen(name));
            if (ns) for (int i=0; i<BI_TABLE_COLUMN; i++){
                const char *other=builtin_namespace((Builtin)i);
                if(other && strcmp(ns,other) && !strcmp(name,builtin_name((Builtin)i)))
                    error_tok(node->tok,QMSG_1120,name,ns,name,other,name);
            }
            if (ns != NULL) error_tok(node->tok, QMSG_0784, name, ns, name, ns, name);
        }
        error_tok(node->tok, QMSG_0783, name);
    }
    if(symbol.kind==SYM_FUNCTION){node->kind=ND_FUNCTION_REF;node->func=symbol.function;return;}
    if(symbol.kind==SYM_BUILTIN && symbol.builtin==BI_MATH_I_UNIT) {
        node->kind=ND_COMPLEX; node->raw_numeric=2;
        node->ty=type_is_complex(node->numeric_hint)?node->numeric_hint:TY_C128;
        if(node->ty==TY_C256) node->pair[1].hi=0x3fff000000000000ULL;
        else node->pair[0].hi=0x3ff0000000000000ULL;
        return;
    }
    if(symbol.kind==SYM_BUILTIN && symbol.builtin>=BI_MATH_PI && symbol.builtin<=BI_MATH_LN10) {
        node->kind=ND_BUILTIN; node->val=symbol.builtin; return;
    }
    if(symbol.kind==SYM_BUILTIN){if(symbol.builtin==BI_IO_PRINT||symbol.builtin==BI_IO_INPUT)error_tok(node->tok,QMSG_0609,name);error_tok(node->tok,QMSG_0898);}
    if (symbol.kind == SYM_CONSTANT) {
        node->var = symbol.constant;
        return;
    }
    error_tok(node->tok, QMSG_0609, name);
}

Type resolve_module_type(Token *tok, const char *name, Using *scope)
{
    Symbol symbol = scoped_symbol(tok->source->module, name, scope, NULL, tok);
    if (!strcmp(name, "file"))
        error_tok(tok, Q39("FILE-TYPE", "Use io.File for a file handle", "ファイル型には io.File を使用してください"));
    if (symbol.kind == SYM_FILE) return TY_FILE;
    if (symbol.kind == SYM_HWND) return TY_HWND;
    if(symbol.kind==SYM_ENUM)return symbol.enumeration->ty;
    if (symbol.kind == SYM_INTERFACE) return symbol.contract->ty;
    if (symbol.kind != SYM_MODEL) error_tok(tok, QMSG_0463, name);
    return symbol.model->ty;
}

int module_name_exists(Node *node)
{
    char *name=node->name?node->name:copy_name(node->tok->loc,(size_t)node->tok->len);
    return scoped_symbol(node->tok->source->module,name,node->usings,NULL,node->tok).kind!=SYM_NONE;
}

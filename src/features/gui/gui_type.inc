/* The only owner is the lexical binding. Never expose it as an expression. */
static void check_gui_text(Node *arg, const char *method)
{
    if (arg->kind == ND_FORMAT) {
        check_print_parts(arg->lhs);
        arg->ty = TY_STR;
    } else {
        check_expr(arg);
        if (!type_is_text(arg->ty)) {
            if (method) error_tok(arg->tok, QMSG_1076, 3, method, "str / char");
            error_tok(arg->tok, QMSG_1064);
        }
    }
}

#include "desktop_type.inc"

static void check_image_load(Node *node, Node *call)
{
    Node *path = call->rhs;
    if (!path || path->arg_name) error_tok(call->tok, QMSG_1079);
    Node *flag = path->next;
    path->next = NULL;
    node->lhs = path;
    if (path->kind == ND_FORMAT) {
        check_print_parts(path->lhs);
        path->ty = TY_STR;
    } else {
        check_expr(path);
        if (!type_is_text(path->ty)) error_tok(path->tok, QMSG_1079);
    }
    if (!flag) return;
    Token *name = flag->arg_name;
    if (flag->next || !name || !same_name(name->loc, name->len, "embed", 5))
        error_tok(flag->tok, QMSG_1086);
    check_expr(flag);
    if (flag->ty != TY_BOOL || !is_const_expr(flag)) error_tok(flag->tok, QMSG_1086);
    if (!eval_const(flag).i) return;
    if (!is_const_expr(path)) error_tok(path->tok, QMSG_1087);
    Value value = eval_const(path);
    if (!value.len || memchr(value.s, 0, value.len)) error_tok(path->tok, QMSG_1087);

    EmbeddedPng *png = calloc(1, sizeof(*png));
    if (!png || !(png->path = calloc(value.len + 1, 1))) fatal(QMSG_0635);
    memcpy(png->path, value.s, value.len);
    png->tok = path->tok;
    png->next = cur_ast->images;
    node->embedded = cur_ast->images = png;
}

/* Flatten the region in place. The argument list remains in source order
 * for effect analysis and evaluation, independently of the runtime slots. */
static Node **image_arg(Node *node, Node **tail, Node *arg, int slot)
{
    arg->next = NULL;
    if (slot == IMG_SOURCE) {
        if (arg->kind != ND_VAR || !arg->var || arg->var->ty != TY_IMAGE || arg->explicit_value)
            error_tok(arg->tok, QMSG_1082);
        arg->ty = TY_IMAGE;
    } else {
        check_expr(arg);
        int frame = slot >= IMG_INDEX;
        int region = slot >= IMG_SX && !frame;
        int number = slot + 1 - (frame ? IMG_INDEX : region ? IMG_SX : 0);
        const char *method = frame ? "frame" : region ? "region" : "image";
        if (slot == IMG_FLIP_X || slot == IMG_FLIP_Y) {
            if (arg->ty != TY_BOOL) error_tok(arg->tok, QMSG_1076, number, method, "bool");
        } else {
            if (!type_is_integer(arg->ty)) error_tok(arg->tok, QMSG_1076, number, method, "int");
            arg = coerce(arg, TY_INT, arg->tok, method);
            if ((region || slot == IMG_ROTATE) && is_const_expr(arg)) {
                int n = eval_const(arg).i;
                if (region && n < (slot >= IMG_SW ? 1 : 0)) error_tok(arg->tok, QMSG_1094);
                if (slot == IMG_ROTATE && n % 90) error_tok(arg->tok, QMSG_1095);
            }
        }
    }
    node->gui_slots[node->nargs++] = slot;
    *tail = arg;
    return &arg->next;
}

/* As for region, lower the selection into the drawing call. Keep the
 * declared slots separate from the order in which arguments are evaluated. */
static Node **image_frame_args(Node *node, Node **tail, Node *frame)
{
    if (frame->nargs < 2 || frame->nargs > 3) error_tok(frame->tok, QMSG_1096);
    tail = image_arg(node, tail, frame->lhs, IMG_SOURCE);
    Node *parts[3] = {0};
    int named = 0, i = 0;
    for (Node *arg = frame->rhs; arg; i++) {
        Node *next = arg->next;
        Token *name = arg->arg_name;
        int pos = i;
        if (name) {
            if (!i) error_tok(name, QMSG_0936);
            named = 1;
            if (same_name(name->loc, name->len, "columns", 7)) pos = 1;
            else if (same_name(name->loc, name->len, "rows", 4)) pos = 2;
            else error_tok(name, QMSG_0934, name->len, name->loc);
            if (parts[pos]) error_tok(name, QMSG_0935, name->len, name->loc);
        } else if (named) error_tok(arg->tok, QMSG_0509);
        Node **place = tail;
        tail = image_arg(node, tail, arg, IMG_INDEX + pos);
        parts[pos] = *place;
        arg = next;
    }
    if (!parts[1]) error_tok(frame->tok, QMSG_1096);
    int64_t value[3] = {-1, -1, 1};
    for (int j = 0; j < 3; j++) {
        if (!parts[j]) continue;
        if (!is_const_expr(parts[j])) {
            value[j] = -1;
            continue;
        }
        value[j] = eval_const(parts[j]).i;
        if (j && value[j] <= 0) error_tok(parts[j]->tok, QMSG_1097);
        if (!j && value[j] < 0) error_tok(parts[j]->tok, QMSG_1098);
    }
    if (value[1] > 0 && value[2] > 0 && value[0] >= value[1] * value[2])
        error_tok(parts[0]->tok, QMSG_1098);
    return tail;
}

static void check_image_call(Node *node)
{
    static const char *keys[] = {"width", "height", "flip_x", "flip_y", "rotate"};
    if (node->nargs < 3 || node->nargs > 8) error_tok(node->tok, QMSG_1082);
    Node *arg = node->rhs;
    node->kind = ND_GUI;
    node->val = GUI_IMAGE;
    node->ty = TY_VOID;
    node->lhs = node->rhs = NULL;
    node->nargs = 0;
    Node **tail = &node->lhs;
    int used = 0, named = 0;
    for (int i = 0; arg; i++) {
        Node *next = arg->next;
        Token *name = arg->arg_name;
        int slot = i;
        if (name) {
            if (i < IMG_WIDTH) error_tok(name, QMSG_0936);
            named = 1;
            for (slot = IMG_WIDTH; slot <= IMG_ROTATE; slot++) {
                const char *key = keys[slot - IMG_WIDTH];
                if (same_name(name->loc, name->len, key, (int)strlen(key))) break;
            }
            if (slot > IMG_ROTATE) error_tok(name, QMSG_0934, name->len, name->loc);
            if (used & (1 << slot)) error_tok(name, QMSG_0935, name->len, name->loc);
        } else if (named) error_tok(arg->tok, QMSG_0509);
        else if (slot > IMG_HEIGHT) error_tok(arg->tok, QMSG_1082);
        used |= 1 << slot;
        if (slot == IMG_SOURCE && arg->kind == ND_MODEL_METHOD && !strcmp(arg->name, "frame")) {
            tail = image_frame_args(node, tail, arg);
        } else if (slot == IMG_SOURCE && arg->kind == ND_MODEL_METHOD && !strcmp(arg->name, "region")) {
            if (arg->nargs != 4) error_tok(arg->tok, QMSG_1093);
            tail = image_arg(node, tail, arg->lhs, IMG_SOURCE);
            Node *part = arg->rhs;
            for (int j = IMG_SX; j <= IMG_SH; j++) {
                if (part->arg_name) error_tok(part->arg_name, QMSG_1093);
                Node *after = part->next;
                tail = image_arg(node, tail, part, j);
                part = after;
            }
        } else {
            tail = image_arg(node, tail, arg, slot);
        }
        arg = next;
    }
    if (!!(used & (1 << IMG_WIDTH)) != !!(used & (1 << IMG_HEIGHT)))
        error_tok(node->tok, QMSG_1082);
}

/* Reuse the standard optional-argument binder. Restore source order after
 * checking the declared slots so expressions with side effects run once. */
static void check_draw_call(Node *node, Node *method, int op)
{
    static const BuiltinOptionSpec draw = {0, {{"background", TY_INT, 0xffffff, NULL}}};
    static const BuiltinOptionSpec line = {4, {
        {"color", TY_INT, 0, NULL}, {"thickness", TY_INT, 1, NULL}
    }};
    static const BuiltinOptionSpec rect = {4, {
        {"color", TY_INT, 0, NULL}, {"fill", TY_BOOL, 0, NULL}
    }};
    static const BuiltinOptionSpec circle = {3, {
        {"color", TY_INT, 0, NULL}, {"fill", TY_BOOL, 0, NULL}
    }};
    static const BuiltinOptionSpec text = {3, {
        {"color", TY_INT, 0, NULL}, {"size", TY_INT, 16, NULL}
    }};
    const BuiltinOptionSpec *spec = op == GUI_DRAW ? &draw : op == GUI_LINE ? &line :
        op == GUI_RECT ? &rect : op == GUI_CIRCLE ? &circle : &text;
    int count = spec->required + (op == GUI_DRAW ? 1 : 2);
    if (method->nargs < spec->required || method->nargs > count)
        error_tok(method->tok, QMSG_1075, method->name);
    node->kind = ND_GUI;
    node->val = op;
    node->ty = TY_VOID;
    node->lhs = method->rhs;
    node->rhs = NULL;
    node->nargs = method->nargs;
    bind_option_spec(node, spec);
    Node **slot = &node->lhs;
    for (int i=0; i<count; i++) {
        int option = i - spec->required;
        if (!*slot) *slot = builtin_option_default(node, spec, option);
        Node *arg = *slot, *tail = arg->next;
        arg->next = NULL;
        if (op == GUI_TEXT && i == 2) {
            check_gui_text(arg, method->name);
        } else {
            check_expr(arg);
            if (option >= 0 && spec->options[option].default_type == TY_BOOL) {
                if (arg->ty != TY_BOOL) error_tok(arg->tok, QMSG_1076, i+1, method->name, "bool");
            } else {
                if (!type_is_integer(arg->ty)) error_tok(arg->tok, QMSG_1076, i+1, method->name, "int");
                *slot = coerce(arg, TY_INT, arg->tok, method->name);
            }
        }
        (*slot)->next = tail;
        slot = &(*slot)->next;
    }
    node->nargs = count;
    restore_builtin_option_order(node);
}

static void check_gui(Node *node)
{
    Node *call = node->lhs;
    if (checking_target != TARGET_WINDOWS) error_tok(node->tok, QMSG_1058);
    if (!cur_func || (cur_func->is_async && !cur_func->is_entry)) error_tok(node->tok, QMSG_1062);
    cur_func->gui_effect = cur_ast->gui_used = 1;
    node->ty = TY_VOID;
    if (node->val == GUI_RELEASE_IMAGE) return;
    if (node->val == GUI_LOAD_IMAGE) {
        check_image_load(node, call);
        return;
    }
    if (node->val == GUI_NEXT || node->val == GUI_FRAMES) {
        if (node->gui_owner) node->gui_owner->ui_started=1;
        node->var->ty = standard_type(cur_ast, "gui", "Event");
        node->ty = TY_BOOL;
        return;
    }
    if (node->val == GUI_DRAW) {
        check_draw_call(node, call, GUI_DRAW);
        return;
    }
    if (node->val == GUI_CLOSE || node->val == GUI_DISCARD || node->val == GUI_PRESENT) return;
    node->var->ui_root=node->var;
    if (call->kind != ND_CALL || call->var) error_tok(node->tok, QMSG_1059);
    resolve_module_name(call);
    if (call->kind != ND_BUILTIN || call->val != BI_GUI_OPEN ||
        call->nargs < 1 || call->nargs > GUI_ARG_COUNT + 1) error_tok(node->tok, QMSG_1059);
    if (call->lhs->arg_name) error_tok(call->lhs->arg_name, QMSG_0936);
    check_gui_text(call->lhs, NULL);

    /* Keep arguments in lexical order, even for fps=..., height=..., width=...
     * Only the final register assignment depends on the option order. */
    const BuiltinOptionSpec *spec = builtin_options(BI_GUI_OPEN);
    Node **next = &call->lhs->next;
    int used = 0, named = 0, count = 0;
    while (*next) {
        Node *arg = *next, *tail = arg->next;
        Token *name = arg->arg_name;
        int slot = count;
        if (name) {
            named = 1;
            for (slot = 0; slot < GUI_ARG_COUNT; slot++) {
                const char *key = spec->options[slot].name;
                if (same_name(name->loc, name->len, key, (int)strlen(key))) break;
            }
            if (slot == GUI_ARG_COUNT) error_tok(name, QMSG_0934, name->len, name->loc);
            if (used & (1 << slot)) error_tok(name, QMSG_0935, name->len, name->loc);
        } else if (named) error_tok(arg->tok, QMSG_0509);
        else if (slot >= GUI_ARG_SCALE) error_tok(arg->tok, QMSG_1059);
        used |= 1 << slot;
        node->gui_slots[count++] = slot;
        arg->next = NULL;
        if (slot == GUI_ARG_SCALE) {
            Type scale = standard_type(cur_ast, "gui", "ScaleMode");
            check_expected(arg, scale);
            if (arg->ty != scale) error_tok(arg->tok, QMSG_1103);
        } else if (slot == GUI_ARG_FULLSCREEN) {
            check_expr(arg);
            if (arg->ty != TY_BOOL) error_tok(arg->tok, QMSG_1104);
        } else {
            check_expr(arg);
            const char *message = slot == GUI_ARG_FPS ? QMSG_1077 : QMSG_1065;
            if (!type_is_integer(arg->ty)) error_tok(arg->tok, message);
            *next = coerce(arg, TY_INT, arg->tok, message);
        }
        (*next)->next = tail;
        next = &(*next)->next;
    }
    for (int slot = 0; slot < GUI_ARG_COUNT; slot++) {
        if (used & (1 << slot)) continue;
        node->gui_slots[count++] = slot;
        *next = builtin_option_default(call, spec, slot);
        next = &(*next)->next;
    }
    node->lhs = call->lhs;
}

#include "control_type.inc"

/* fullscreen is a property, never a writable address or ref target. */
static int check_fullscreen_store(Node *node)
{
    Node *field = node->lhs;
    if (field->kind==ND_FIELD && ui_member(field,node)) return 1;
    if (field->kind==ND_FIELD && field->lhs->kind==ND_VAR && field->lhs->var &&
        field->lhs->var->ty==TY_WINDOW && !strcmp(field->name,"accept_files")) {
        if (node->val!=UPDATE_SET) error_tok(node->tok,QMSG_1105);
        field->lhs=node->rhs; field->val=GUI_SET_FILES; field->ty=TY_VOID;
        desktop_args(field,"Baccept_files");
        node->kind=ND_EXPR_STMT; node->rhs=NULL;
        return 1;
    }
    if (field->kind != ND_FIELD || strcmp(field->name, "fullscreen")) return 0;
    Node *owner = field->lhs;
    if (owner->kind != ND_VAR || !owner->var || owner->var->ty != TY_WINDOW) return 0;
    if (owner->explicit_value || node->val != UPDATE_SET) error_tok(node->tok, QMSG_1105);
    check_expr(node->rhs);
    if (node->rhs->ty != TY_BOOL) error_tok(node->rhs->tok, QMSG_1104);
    field->kind = ND_GUI;
    field->val = GUI_SET_FULLSCREEN;
    field->ty = TY_VOID;
    field->var = owner->var;
    field->lhs = node->rhs;
    node->kind = ND_EXPR_STMT;
    node->rhs = NULL;
    return 1;
}

static int input_query(const char *name)
{
    if (!strcmp(name, "is_key_down")) return GUI_IS_KEY_DOWN;
    if (!strcmp(name, "is_key_pressed")) return GUI_IS_KEY_PRESSED;
    if (!strcmp(name, "is_key_released")) return GUI_IS_KEY_RELEASED;
    if (!strcmp(name, "is_mouse_down")) return GUI_IS_MOUSE_DOWN;
    if (!strcmp(name, "is_mouse_pressed")) return GUI_IS_MOUSE_PRESSED;
    if (!strcmp(name, "is_mouse_released")) return GUI_IS_MOUSE_RELEASED;
    return -1;
}

static int check_window_member(Node *node)
{
    Node *owner = node->lhs;
    if (!owner || owner->kind != ND_VAR || !owner->var) return 0;
    if (ui_member(node,NULL)) return 1;
    if (owner->var->ty == TY_IMAGE) {
        if (!strcmp(node->name, "region")) error_tok(node->tok, QMSG_1093);
        if (!strcmp(node->name, "frame")) error_tok(node->tok, QMSG_1096);
        if (node->kind != ND_FIELD || (strcmp(node->name,"width") && strcmp(node->name,"height")))
            error_tok(node->tok, QMSG_1078);
        node->kind = ND_GUI;
        node->val = !strcmp(node->name,"width") ? GUI_IMAGE_WIDTH : GUI_IMAGE_HEIGHT;
        node->ty = TY_INT;
        node->var = owner->var;
        node->lhs = NULL;
        return 1;
    }
    if (owner->var->ty == TY_CANVAS) {
        node->var = owner->var;
        if (node->kind == ND_FIELD) {
            if (!strcmp(node->name, "width")) node->val = GUI_CANVAS_WIDTH;
            else if (!strcmp(node->name, "height")) node->val = GUI_CANVAS_HEIGHT;
            else error_tok(node->tok, QMSG_1074);
            node->kind = ND_GUI;
            node->ty = TY_INT;
            node->lhs = NULL;
        } else {
            int op = !strcmp(node->name, "line") ? GUI_LINE :
                     !strcmp(node->name, "rect") ? GUI_RECT :
                     !strcmp(node->name, "circle") ? GUI_CIRCLE :
                     !strcmp(node->name, "text") ? GUI_TEXT :
                     !strcmp(node->name, "image") ? GUI_IMAGE : -1;
            if (op < 0) error_tok(node->tok, QMSG_1074);
            if (op == GUI_IMAGE) check_image_call(node);
            else check_draw_call(node, node, op);
        }
        return 1;
    }
    if (owner->var->ty != TY_WINDOW) return 0;
    if (node->kind==ND_FIELD && !strcmp(node->name,"accept_files")) {
        node->kind=ND_GUI; node->lhs=NULL; node->val=GUI_ACCEPT_FILES; node->ty=TY_BOOL;
        return 1;
    }
    int query = input_query(node->name);
    if (!strcmp(node->name, "load_image")) error_tok(node->tok, QMSG_1079);
    if (!strcmp(node->name, "frames")) error_tok(node->tok, QMSG_1080);
    if (!strcmp(node->name, "draw")) error_tok(node->tok, QMSG_1073);
    if (node->kind == ND_FIELD) {
        if (!strcmp(node->name, "handle")) node->val = GUI_HANDLE;
        else if (!strcmp(node->name, "width")) node->val = GUI_WIDTH;
        else if (!strcmp(node->name, "height")) node->val = GUI_HEIGHT;
        else if (!strcmp(node->name, "client_width")) node->val = GUI_CLIENT_WIDTH;
        else if (!strcmp(node->name, "client_height")) node->val = GUI_CLIENT_HEIGHT;
        else if (!strcmp(node->name, "scale_x")) node->val = GUI_SCALE_X;
        else if (!strcmp(node->name, "scale_y")) node->val = GUI_SCALE_Y;
        else if (!strcmp(node->name, "fullscreen")) node->val = GUI_FULLSCREEN;
        else if (!strcmp(node->name, "focused")) node->val = GUI_FOCUSED;
        else if (!strcmp(node->name, "fps")) node->val = GUI_FPS;
        else if (!strcmp(node->name, "mouse_x")) node->val = GUI_MOUSE_X;
        else if (!strcmp(node->name, "mouse_y")) node->val = GUI_MOUSE_Y;
        else if (!strcmp(node->name, "mouse_inside")) node->val = GUI_MOUSE_INSIDE;
        else if (!strcmp(node->name, "wheel_x")) node->val = GUI_WHEEL_X;
        else if (!strcmp(node->name, "wheel_y")) node->val = GUI_WHEEL_Y;
        else error_tok(node->tok, QMSG_1066);
        node->ty = node->val == GUI_HANDLE ? TY_HWND :
                   node->val == GUI_FOCUSED || node->val == GUI_MOUSE_INSIDE || node->val == GUI_FULLSCREEN ? TY_BOOL :
                   node->val == GUI_SCALE_X || node->val == GUI_SCALE_Y ||
                   node->val == GUI_WHEEL_X || node->val == GUI_WHEEL_Y ? TY_DOUBLE : TY_INT;
    } else if (!strcmp(node->name, "run")) {
        if (node->nargs) error_tok(node->tok, QMSG_1075, "run");
        owner->var->ui_started=1;
        node->val = GUI_RUN;
        node->ty = TY_VOID;
    } else if (query >= 0) {
        int key = query <= GUI_IS_KEY_RELEASED;
        const char *type = key ? "Key" : "MouseButton";
        Type expected = standard_type(cur_ast, "gui", type);
        if (node->nargs != 1) error_tok(node->tok, QMSG_1070, node->name, type);
        reject_named_arguments(node->rhs);
        check_expected(node->rhs, expected);
        if (node->rhs->ty != expected) error_tok(node->rhs->tok, QMSG_1070, node->name, type);
        node->val = query;
        node->ty = TY_BOOL;
    } else {
        if (strcmp(node->name, "set_title") || node->nargs != 1) error_tok(node->tok, QMSG_1066);
        reject_named_arguments(node->rhs);
        check_gui_text(node->rhs, NULL);
        node->val = GUI_TITLE;
        node->ty = TY_VOID;
    }
    node->kind = ND_GUI;
    node->lhs = node->rhs;
    node->rhs = NULL;
    node->var = owner->var;
    return 1;
}

/* Propagate window ownership through synchronous calls before checking tasks. */
static Token *calls_gui(Node *n)
{
    for (; n; n = n->next) {
        if (n->inside_canvas && n->func && n->func->gui_effect) error_tok(n->tok,QMSG_1072);
        if (n->kind == ND_GUI || (n->func && n->func->gui_effect)) return n->tok;
        if (n->kind == ND_MODEL_NEW && type_model(n->ty)->default_builder &&
            type_model(n->ty)->default_builder->gui_effect) return n->tok;
        Node *children[] = {n->lhs,n->rhs,n->cond,n->then,n->els,n->init,n->step,n->end};
        for (unsigned i = 0; i < sizeof(children)/sizeof(*children); i++) {
            Token *site = calls_gui(children[i]);
            if (site) return site;
        }
        for (InputField *field = n->fields; field; field = field->next) {
            Token *site = calls_gui(field->var);
            if (site) return site;
        }
    }
    return NULL;
}

static void check_gui_calls(Ast *ast)
{
    int changed;
    if (!ast->gui_used) return;
    do {
        changed = 0;
        for (Function *f = ast->funcs; f; f = f->next) {
            if (f->is_template || f->gui_effect) continue;
            Token *site = calls_gui(f->body);
            if (!site) continue;
            if (f->is_async && !f->is_entry) error_tok(site, QMSG_1062);
            f->gui_effect = changed = 1;
        }
    } while (changed);
    for (Function *f=ast->funcs; f; f=f->next) if (!f->is_template) (void)calls_gui(f->body);
}

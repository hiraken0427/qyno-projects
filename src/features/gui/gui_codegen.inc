/* R14 is rooted for the lifetime of the application, including modal loops.
 * The engine never retains pointers to user values, titles or event models. */
#define GUI_SLOT(field) (gui_offset + (int)offsetof(GuiRuntime,field))

static void gen_gui_runtime(void)
{
    if (!gui_enabled) return;
    rt_enter(gui_bridge_label, 0);
    x64_lea(RDI, R14, gui_offset);
    x64_and_imm(RSP, -16);
    x64_call(gui_engine_label);
    rt_leave();

    x64_provide(gui_engine_label);
    while (x64_output_enabled() && prog->text.len % 16) {
        unsigned char nop = 0x90;
        x64_blob(&nop, 1);
    }
    x64_directive(".p2align 4");
    x64_blob(gui_blob, GUI_ENTRY_OFFSET);
    x64_bind(gui_engine_label);
    x64_blob(gui_blob + GUI_ENTRY_OFFSET, sizeof(gui_blob) - GUI_ENTRY_OFFSET);

    rt_enter(gui_failure_label, 1);
    rt_save(1, RAX);
    const int codes[] = { ERROR_WINDOW_SIZE, ERROR_WINDOW_ACTIVE, ERROR_WINDOW_CREATE };
    const char *messages[] = { QMSG_1067, QMSG_1063, QMSG_1068 };
    int chosen = new_label("gui.failure.message");
    for (int i=0; i<3; i++) {
        int next = new_label("gui.failure.next");
        rt_cmp(RAX, codes[i]);
        x64_jcc(CC_NZ, next);
        x64_lea_data(RAX, prog_add_str(prog, messages[i], strlen(messages[i])));
        x64_jmp(chosen);
        x64_bind(next);
    }
    x64_lea_data(RAX, prog_add_str(prog, QMSG_1069, strlen(QMSG_1069)));
    x64_bind(chosen);
    x64_lea(RDI, R14, GUI_SLOT(error_length));
    x64_call(concat_label);
    rt_load(RDI, 1);
    x64_mov_imm(RSI, EX_SOFTWARE);
    x64_call(runtime_raise_label);
    rt_leave();
}

/* The native bridge borrows a fixed layout of eight-byte argument slots.
 * Keep the text rooted on the stack until all other arguments are ready. */
static void gen_drawing_args(Node *node, int op)
{
    static const char *names[] = {"draw", "line", "rect", "circle", "text", "image", "present"};
    if (op == GUI_DRAW) x64_store_imm(RBP, -node->var->offset, 0);
    int slots = op == GUI_IMAGE ? IMG_SLOTS : node->nargs;
    int mask = 0;
    if (slots) {
        x64_sub_imm(RSP, slots * 8);
        depth += slots;
        int i = 0;
        for (Node *arg = node->lhs; arg; arg = arg->next, i++) {
            if (op == GUI_IMAGE && i == IMG_SOURCE) x64_load(RAX, RBP, -arg->var->offset);
            else if (arg->kind == ND_FORMAT) gen_capture_parts(arg->lhs, 1);
            else gen_expr(arg);
            int slot = i;
            if (op == GUI_IMAGE) {
                slot = node->gui_slots[i];
                mask |= 1 << slot;
            } else if (node->reversed_options && i >= node->nargs - 2)
                slot = i == node->nargs - 2 ? i + 1 : i - 1;
            x64_store(RSP, slot * 8, RAX);
        }
    }
    gen_os_context(node->tok, "gui", names[op - GUI_DRAW]);
    if (op == GUI_TEXT) {
        x64_load(RAX, RSP, 16);
        x64_call(dll_utf16_label);
        int ready = new_label("gui.text.encoded");
        x64_load(R11, R14, IO_PENDING);
        x64_test(R11, R11);
        x64_jcc(CC_Z, ready);
        x64_store_imm(R14, GUI_SLOT(drawing.invalid), 1);
        gen_pending_check();
        x64_bind(ready);
        x64_store(RSP, 16, RAX);
    }
    if (op == GUI_IMAGE) x64_mov_imm(RCX, mask);
    x64_mov(RDX, RSP);
}

static void gen_wheel_units(int reg)
{
    x64_cvtsi2sd(0, reg);
    x64_mov_imm(R11, double_bits(120.0));
    x64_movq_to_xmm(1, R11);
    x64_sse_sd(SSE_DIV, 0, 1);
    x64_movq_from_xmm(reg, 0);
}

/* RAX points to an unmanaged string or [count, string pointers...]. */
static void gen_gui_copy(Type ty, Token *site)
{
    if (ty==TY_STR) {
        x64_mov(RDI,RAX);
        x64_lea_data(RAX,prog_add_str(prog,"",0));
        x64_call(concat_label);
        return;
    }
    int loop=rt_label("gui.copy"),done=rt_label("gui.copy.done");
    push();
    x64_xor(RAX,RAX);
    collection_shape(ty,NULL,RDI);
    x64_xor(RSI,RSI);
    collection_context(site);
    x64_call(array_runtime_label(ty,AR_COPY));
    gen_copy_check(ty);
    push();
    x64_xor(RAX,RAX); push();
    x64_bind(loop);
    x64_load(RCX,RSP,16);
    x64_load(RDX,RSP,0);
    x64_load(RAX,RCX,0);
    x64_cmp(RDX,RAX);
    x64_jcc(CC_AE,done);
    x64_lea_index(RAX,RCX,RDX,3);
    x64_load(RAX,RAX,8);
    x64_add_imm(RDX,1); x64_store(RSP,0,RDX);
    gen_gui_copy(array_element(ty),site);
    x64_mov(RDI,RAX);
    x64_load(RAX,RSP,8);
    collection_context(site);
    x64_call(array_runtime_label(ty,AR_APPEND));
    gen_copy_check(ty);
    x64_jmp(loop);
    x64_bind(done);
    pop(RCX); pop(RAX); pop(RCX);
}

static void gen_gui_result(Node *node)
{
    if (node->ty!=TY_VOID && (node->val==UI_DATA || node->val==UI_DISPLAY_DATA)) {
        gen_gui_copy(array_type(TY_STR),node->tok);
        push();
        x64_load(RAX,R14,GUI_SLOT(rows_result));
        gen_gui_copy(array_type(array_type(TY_STR)),node->tok);
        push();
        gen_model_allocate(type_model(node->ty));
        x64_load(RDX,RAX,24);
        pop(RCX); x64_store(RDX,8,RCX);
        pop(RCX); x64_store(RDX,0,RCX);
        return;
    }
    Type opt=tagged_value_type(node->ty);
    Type ty=opt?opt:node->ty;
    if (ty!=TY_STR && !type_is_array(ty)) return;
    int missing=rt_label("gui.empty"),done=rt_label("gui.ready");
    if (opt) { x64_test(RAX,RAX); x64_jcc(CC_Z,missing); }
    gen_gui_copy(ty,node->tok);
    push();
    x64_mov_imm(RSI,GUI_RELEASE_RESULT);
    x64_call(gui_bridge_label);
    pop(RAX);
    if (opt) {
        x64_mov(RSI,RAX); x64_mov_imm(RDI,1); x64_jmp(done);
        x64_bind(missing); x64_xor(RDI,RDI);
        x64_bind(done);
        gen_option_lookup_result(type_model(node->ty),node->tok);
    }
}

enum { GUI_METHODS=8193, GUI_JOBS=GUI_METHODS*16 };
static void gen_register_handler(Node *node)
{
    /* Native code only returns a dense index. The closure stays GC-rooted. */
    int ready=rt_label("gui.handlers");
    x64_load(RAX,R14,GUI_SLOT(handlers));
    x64_test(RAX,RAX); x64_jcc(CC_NZ,ready);
    x64_mov_imm(RDI,GUI_METHODS*24); x64_call(alloc_label);
    x64_store(R14,GUI_SLOT(handlers),RAX);
    x64_bind(ready);
    x64_load(RCX,R14,GUI_SLOT(result));
    x64_lea_index(RAX,RAX,RCX,3);
    x64_load(RCX,RSP,offsetof(GuiRequest,args));
    x64_store(RAX,0,RCX);
    x64_store_imm(RAX,GUI_METHODS*8,function_signature(node->lhs->ty)->is_async);
}

static void gen_gui_poll(int closing)
{
    if (!async_enabled) return;
    int end=rt_label("gui.tasks.idle");
    x64_load(RAX,R14,GUI_SLOT(running));
    x64_test(RAX,RAX); x64_jcc(CC_Z,end);
    x64_load(RDI,R14,GUI_SLOT(control_count));
    x64_shl_imm(RDI,1);
    if (closing) x64_add_imm(RDI,65536);
    x64_load(RAX,R14,GUI_SLOT(handlers));
    x64_add_imm(RAX,GUI_JOBS);
    x64_call(async_gui_label);
    if (!closing) {
        x64_test(RAX,RAX); x64_jcc(CC_Z,end);
        x64_mov(RCX,RAX);
        x64_mov_imm(RSI,GUI_HANDLER_DONE);
        x64_call(gui_bridge_label);
        gen_pending_check();
    }
    x64_bind(end);
}

static void gen_control_handler(Node *node,int retry)
{
    int end=rt_label("gui.no.handler"),skip=rt_label("gui.handler.done");
    x64_load(RCX,R14,GUI_SLOT(dispatch_slot));
    x64_test(RCX,RCX); x64_jcc(CC_Z,end);
    x64_load(RAX,R14,GUI_SLOT(handlers));
    x64_lea_index(RAX,RAX,RCX,3);
    x64_load(RDX,RAX,GUI_METHODS*8);
    x64_load(RAX,RAX,0); x64_test(RAX,RAX); x64_jcc(CC_Z,skip);
    x64_store_imm(R14,GUI_SLOT(dispatching),1);
    push();
    Function signature={0};
    Node invoke={0};
    invoke.kind=ND_INVOKE; invoke.tok=node->tok; invoke.func=&signature;
    if (async_enabled) {
        int sync=rt_label("gui.sync"),called=rt_label("gui.called");
        x64_test(RDX,RDX); x64_jcc(CC_Z,sync);
        signature.is_async=1;
        gen_invoke(&invoke);
        x64_test(RAX,RAX); x64_jcc(CC_Z,called);
        x64_load(RCX,R14,GUI_SLOT(dispatch_slot));
        x64_load(RDX,R14,GUI_SLOT(handlers));
        x64_lea_index(RDX,RDX,RCX,3);
        x64_store(RDX,GUI_JOBS,RAX);
        x64_mov_imm(RSI,GUI_HANDLER_START);
        x64_call(gui_bridge_label);
        x64_jmp(called);
        x64_bind(sync);
        signature.is_async=0;
        gen_invoke(&invoke);
        x64_bind(called);
    } else
    gen_invoke(&invoke);
    pop(RCX);
    x64_store_imm(R14,GUI_SLOT(dispatching),0);
    gen_pending_check();
    x64_bind(skip);
    if (node->val!=GUI_NEXT) x64_jmp(retry);
    x64_bind(end);
}

static void gen_desktop(Node *node)
{
    const int bytes = sizeof(GuiRequest);
    x64_sub_imm(RSP,bytes);
    depth += bytes/8;
    unsigned mask = 0;
    int i = 0;
    for (Node *arg=node->lhs; arg; arg=arg->next) {
        int slot=node->gui_slots[i++];
        if (node->val==UI_SORT && !slot && type_is_text(arg->ty)) mask|=8;
        mask |= 1u << slot;
        if (node->val==UI_ICON) x64_load(RAX,RBP,-arg->var->offset);
        else gen_expr(arg);
        x64_store(RSP,offsetof(GuiRequest,args)+8*slot,RAX);
    }
    x64_store_imm(RSP,offsetof(GuiRequest,id),node->val);
    x64_store_imm(RSP,offsetof(GuiRequest,mask),mask);
    if (node->var && is_widget(node->var->ty)) {
        x64_load(RAX,RBP,-node->var->offset);
        x64_store(RSP,offsetof(GuiRequest,owner),RAX);
    } else x64_store_imm(RSP,offsetof(GuiRequest,owner),0);
    int clip=node->val>=BI_GUI_CLIP_READ && node->val<=BI_GUI_CLIP_CLEAR;
    gen_os_context(node->tok,clip?"gui.clipboard":"gui",node->val>=UI_FIRST?node->name:node->val>=1024?"accept_files":builtin_name(node->val));
    x64_mov(RDX,RSP);
    x64_mov_imm(RSI,GUI_REQUEST);
    x64_call(gui_bridge_label);
    if (node->val==UI_CLICK || node->val==UI_CHANGE || node->val==UI_SUBMIT || node->val==UI_SELECT || node->val==UI_ACTIVATE) {
        int failed=rt_label("gui.registration.failed");
        x64_test(RAX,RAX); x64_jcc(CC_NZ,failed);
        gen_register_handler(node);
        x64_xor(RAX,RAX);
        x64_bind(failed);
    }
    x64_add_imm(RSP,bytes);
    depth -= bytes/8;
    int ok = new_label("desktop.ok");
    x64_test(RAX,RAX);
    x64_jcc(CC_Z,ok);
    if (clip) {
        x64_load(RCX,R14,GUI_SLOT(clipboard_error));
        x64_store(R14,FILE_OS_ERROR,RCX);
        x64_mov(RDI,RAX);
        x64_lea_data(RAX,prog_add_str(prog,"gui.clipboard",12));
        x64_call(io_raise_label);
    } else x64_call(gui_failure_label);
    gen_pending_check();
    x64_bind(ok);
    x64_load(RAX,R14,GUI_SLOT(result));
    if (node->val==UI_CANCEL && async_enabled) {
        int idle=rt_label("gui.task.idle");
        x64_test(RAX,RAX); x64_jcc(CC_Z,idle);
        x64_load(RDX,R14,GUI_SLOT(handlers));
        x64_lea_index(RDX,RDX,RAX,3);
        x64_load(RAX,RDX,GUI_JOBS);
        x64_call(async_cancel_label);
        x64_bind(idle);
    }
    gen_gui_result(node);
}

static void gen_gui(Node *node)
{
    int op = (int)node->val;
    if (op==UI_SHOW_GRAPH || op==UI_LINE_GRAPH) { gen_plot(node); return; }
    if (op>=1024 || (op > BI_GUI_OPEN && op < BI_FILE_OPEN)) { gen_desktop(node); return; }
    int done;
    if (op >= GUI_HANDLE && op <= GUI_CLIENT_HEIGHT) {
        const int offsets[] = {GUI_SLOT(hwnd), GUI_SLOT(view.width), GUI_SLOT(view.height),
                               GUI_SLOT(width), GUI_SLOT(height)};
        x64_load(RAX, R14, offsets[op - GUI_HANDLE]);
        return;
    }
    if (op == GUI_FULLSCREEN) {
        x64_load(RAX, R14, GUI_SLOT(fullscreen));
        return;
    }
    if (op == GUI_SCALE_X || op == GUI_SCALE_Y) {
        int zero = new_label("gui.scale.zero");
        x64_load(RAX, R14, op == GUI_SCALE_X ? GUI_SLOT(view.scaled_width) : GUI_SLOT(view.scaled_height));
        x64_test(RAX, RAX);
        x64_jcc(CC_Z, zero);
        x64_load(R11, R14, op == GUI_SCALE_X ? GUI_SLOT(view.width) : GUI_SLOT(view.height));
        x64_cvtsi2sd(0, RAX);
        x64_cvtsi2sd(1, R11);
        x64_sse_sd(SSE_DIV, 0, 1);
        x64_movq_from_xmm(RAX, 0);
        x64_bind(zero);
        return;
    }

    if (op == GUI_CANVAS_WIDTH || op == GUI_CANVAS_HEIGHT) {
        x64_load(RAX, R14, op == GUI_CANVAS_WIDTH ? GUI_SLOT(drawing.width) : GUI_SLOT(drawing.height));
        return;
    }
    if (op == GUI_IMAGE_WIDTH || op == GUI_IMAGE_HEIGHT) {
        x64_load(RAX, RBP, -node->var->offset);
        x64_load(RAX, RAX, op == GUI_IMAGE_WIDTH ? offsetof(GuiImage,width) : offsetof(GuiImage,height));
        return;
    }
    if (op == GUI_FPS) {
        x64_load(RAX, R14, GUI_SLOT(clock.fps));
        return;
    }
    if (op == GUI_FOCUSED) {
        x64_load(RAX, R14, GUI_SLOT(input.focused));
        return;
    }
    if (op >= GUI_MOUSE_X && op <= GUI_WHEEL_Y) {
        const int offsets[] = {
            GUI_SLOT(input.mouse_x), GUI_SLOT(input.mouse_y), GUI_SLOT(input.mouse_inside),
            GUI_SLOT(input.frame.wheel_x), GUI_SLOT(input.frame.wheel_y)
        };
        x64_load(RAX, R14, offsets[op - GUI_MOUSE_X]);
        if (op == GUI_WHEEL_X || op == GUI_WHEEL_Y) gen_wheel_units(RAX);
        return;
    }
    if (op >= GUI_IS_KEY_DOWN && op <= GUI_IS_MOUSE_RELEASED) {
        const int offsets[] = {
            GUI_SLOT(input.keys), GUI_SLOT(input.frame.key_pressed), GUI_SLOT(input.frame.key_released),
            GUI_SLOT(input.buttons), GUI_SLOT(input.frame.mouse_pressed), GUI_SLOT(input.frame.mouse_released)
        };
        int key = op <= GUI_IS_KEY_RELEASED;
        int valid = new_label("gui.input.valid");
        gen_expr(node->lhs);
        rt_cmp(RAX, key ? GUI_KEY_COUNT : GUI_BUTTON_COUNT);
        x64_jcc(CC_B, valid);
        x64_xor(RAX, RAX);
        x64_bind(valid);
        x64_lea(RDX, R14, offsets[op - GUI_IS_KEY_DOWN]);
        x64_add(RDX, RAX);
        x64_load8(RAX, RDX, 0);
        return;
    }

    done = new_label("gui.done");
    if (op == GUI_SET_FULLSCREEN) {
        gen_expr(node->lhs);
        gen_os_context(node->tok, "gui", "fullscreen");
        x64_mov(RCX, RAX);
    } else if (op == GUI_LOAD_IMAGE) {
        x64_store_imm(RBP, -node->var->offset, 0);
        if (node->embedded) {
            EmbeddedPng *png = node->embedded;
            gen_os_context(node->tok, "gui", "load_image");
            x64_lea_data(RAX, prog_add_str(prog, png->path, strlen(png->path)));
            x64_store(R14, FILE_PATH, RAX);
            if (png->shared) png = png->shared;
            x64_lea_data(RDX, png->offset);
            x64_mov_imm(RCX, png->size);
        } else {
            if (node->lhs->kind == ND_FORMAT) gen_capture_parts(node->lhs->lhs, 1);
            else gen_expr(node->lhs);
            gen_os_context(node->tok, "gui", "load_image");
            x64_mov_imm(RDI, 67108864);
            x64_call(file_bulk_read_label);
            gen_pending_check();
            x64_load(RCX, RAX, 0);
            x64_load(RDX, RAX, 16);
        }
    } else if (op == GUI_RELEASE_IMAGE) {
        x64_load(RDX, RBP, -node->var->offset);
        x64_test(RDX, RDX);
        x64_jcc(CC_Z, done);
        x64_store_imm(RBP, -node->var->offset, 0);
    } else if (op >= GUI_DRAW && op <= GUI_PRESENT) {
        gen_drawing_args(node, op);
    } else if (op == GUI_DISCARD) {
        x64_load(RAX, RBP, -node->var->offset);
        x64_test(RAX, RAX);
        x64_jcc(CC_Z, done);
        x64_store_imm(RBP, -node->var->offset, 0);
        x64_store_imm(R14, GUI_SLOT(drawing.active), 0);
        x64_bind(done);
        return;
    } else if (op == GUI_CLOSE) {
        /* Failed opens, including an attempt to reopen from a helper, must
         * never unwind somebody else's window. */
        x64_load(RAX, RBP, -node->var->offset);
        x64_test(RAX, RAX);
        x64_jcc(CC_Z, done);
        x64_store_imm(RBP, -node->var->offset, 0);
        gen_gui_poll(1);
        gen_os_context(node->tok, "gui", "close");
    } else if (op == GUI_OPEN || op == GUI_TITLE) {
        Node *title = node->lhs;
        if (op == GUI_OPEN) {
            x64_store_imm(RBP, -node->var->offset, 0);
            /* A function value may hide a call from static effect analysis. */
            if (async_enabled) {
                int sync = new_label("gui.sync");
                x64_load(RAX, R14, ASYNC_STATE_RUNTIME);
                x64_test(RAX, RAX);
                x64_jcc(CC_Z, sync);
                x64_load(RCX,RAX,(int)offsetof(AsyncRuntime,root));
                x64_load(RAX, RAX, (int)offsetof(AsyncRuntime,current));
                x64_cmp(RAX,RCX);x64_jcc(CC_Z,sync);
                x64_test(RAX, RAX);
                x64_jcc(CC_Z, sync);
                gen_runtime_raise(node->tok, QMSG_1062, ERROR_WINDOW_OPERATION, EX_SOFTWARE);
                x64_bind(sync);
            }
        }
        if (title->kind == ND_FORMAT) gen_capture_parts(title->lhs, 1);
        else gen_expr(title);
        push();
        if (op == GUI_OPEN) {
            for (Node *arg = title->next; arg; arg = arg->next) {
                gen_expr(arg);
                push();
            }
        }
        gen_os_context(node->tok, "gui", op == GUI_OPEN ? "open" : "set_title");
        x64_load(RAX, RSP, op == GUI_OPEN ? GUI_ARG_COUNT * 8 : 0);
        x64_call(dll_utf16_label);
        gen_pending_check();
        x64_mov(RDX, RAX);
        if (op == GUI_OPEN) {
            const Reg regs[] = {RCX, R8, R9};
            for (int i = GUI_ARG_COUNT - 1; i >= 0; i--) {
                int slot = node->gui_slots[i];
                if (slot < GUI_ARG_SCALE) pop(regs[slot]);
                else {
                    pop(R11);
                    x64_store(R14, slot == GUI_ARG_SCALE ? GUI_SLOT(open_scale) : GUI_SLOT(open_fullscreen), R11);
                }
            }
        }
        pop(R11);
    } else {
        if (op == GUI_FRAMES) {
            int positive = new_label("gui.frames.enabled");
            x64_load(RAX, R14, GUI_SLOT(clock.fps));
            x64_test(RAX,RAX);
            x64_jcc(CC_NZ,positive);
            gen_runtime_raise(node->tok, QMSG_1085, ERROR_WINDOW_OPERATION, EX_SOFTWARE);
            x64_bind(positive);
        }
        gen_os_context(node->tok, "gui", op == GUI_RUN ? "run" : op == GUI_FRAMES ? "frames" : "events");
    }

    int retry=rt_label("gui.dispatch");
    int pump=op==GUI_RUN || op==GUI_FRAMES || op==GUI_NEXT;
    if (pump) x64_bind(retry);
    if (async_enabled && (op == GUI_RUN || op == GUI_NEXT || op == GUI_FRAMES)) {
        int synchronous = new_label("gui.blocking"), again = new_label("gui.poll");
        x64_load(RAX,R14,ASYNC_STATE_RUNTIME);
        x64_test(RAX,RAX);x64_jcc(CC_Z,synchronous);
        x64_load(RAX,RAX,(int)offsetof(AsyncRuntime,current));
        x64_test(RAX,RAX);x64_jcc(CC_Z,synchronous);
        x64_bind(again);
        x64_call(async_yield_label);x64_call(async_await_label);gen_pending_check();
        gen_gui_poll(0);
        x64_mov_imm(RSI,op | GUI_COOPERATIVE);
        x64_call(gui_bridge_label);
        rt_cmp(RAX,GUI_COOPERATIVE);x64_jcc(CC_Z,again);
        int complete = new_label("gui.complete");
        x64_jmp(complete);
        x64_bind(synchronous);
        x64_mov_imm(RSI,op);x64_call(gui_bridge_label);
        x64_bind(complete);
    } else {
        x64_mov_imm(RSI, op);
        x64_call(gui_bridge_label);
    }
    if (op >= GUI_DRAW && op <= GUI_IMAGE && node->nargs) {
        int slots = op == GUI_IMAGE ? IMG_SLOTS : node->nargs;
        x64_add_imm(RSP, slots * 8);
        depth -= slots;
    }
    int success = new_label("gui.success");
    x64_test(RAX, RAX);
    x64_jcc(CC_Z, success);
    if (op == GUI_LOAD_IMAGE) {
        const int status[] = { GUI_IMAGE_LIMIT, GUI_BAD_PNG };
        const int code[] = { ERROR_IO_OUT_OF_RANGE, ERROR_IO_INVALID_DATA };
        const char *message[] = { QMSG_1084, QMSG_1083 };
        for (int i=0; i<2; i++) {
            int next = new_label("gui.image.error");
            rt_cmp(RAX,status[i]);
            x64_jcc(CC_NZ,next);
            x64_store_imm(R14, FILE_OS_ERROR, 0);
            x64_mov_imm(RDI,code[i]);
            x64_lea_data(RAX,prog_add_str(prog,message[i],strlen(message[i])));
            x64_call(io_raise_label);
            gen_pending_check();
            x64_jmp(done);
            x64_bind(next);
        }
    }
    x64_call(gui_failure_label);
    gen_pending_check();
    x64_bind(success);
    if (pump) gen_control_handler(node,retry);
    if (op == GUI_OPEN || op == GUI_DRAW) x64_store_imm(RBP, -node->var->offset, 1);
    if (op == GUI_LOAD_IMAGE) {
        x64_load(RAX, R14, GUI_SLOT(loaded_image));
        x64_store(RBP, -node->var->offset, RAX);
        x64_store_imm(R14, GUI_SLOT(loaded_image), 0);
    }
    if (op == GUI_NEXT || op == GUI_FRAMES) {
        x64_load(RCX, R14, GUI_SLOT(event.kind));
        x64_xor(RAX, RAX);
        rt_cmp(RCX, -1);
        x64_jcc(CC_Z, done);
        gen_model_allocate(type_model(node->var->ty));
        x64_store(RBP, -node->var->offset, RAX);
        int ready = new_label("gui.text.ready");
        int scalar=rt_label("gui.scalar");
        x64_load(RAX,R14,GUI_SLOT(event.content));
        x64_test(RAX,RAX); x64_jcc(CC_Z,scalar);
        gen_gui_copy(TY_STR,node->tok); x64_jmp(ready);
        x64_bind(scalar);
        x64_lea_data(RAX, empty_str_offset);
        x64_load(RCX, R14, GUI_SLOT(event.text));
        x64_test(RCX, RCX);
        x64_jcc(CC_Z, ready);
        x64_mov_imm(RDI, 16);
        x64_call(alloc_label);
        x64_load(RCX, R14, GUI_SLOT(event.text));
        x64_store(RAX, 0, RCX);
        x64_load(RCX, R14, GUI_SLOT(event.utf8));
        x64_store(RAX, 8, RCX);
        x64_bind(ready);
        x64_load(RDX, RBP, -node->var->offset);
        x64_load(RDX, RDX, 24);
#define GUI_OFFSET(type, name) GUI_SLOT(event.name),
        int slots[] = {GUI_FIELDS(GUI_OFFSET)};
#undef GUI_OFFSET
        for (unsigned i=0; i<sizeof(slots)/sizeof(*slots); i++) {
            if (slots[i] == GUI_SLOT(event.paths)) {
                int copy=rt_label("gui.paths");
                x64_load(RAX,R14,slots[i]);
                x64_test(RAX,RAX); x64_jcc(CC_NZ,copy);
                x64_lea_data(RAX,empty_str_offset);
                x64_bind(copy);
                gen_gui_copy(array_type(TY_STR),node->tok);
                x64_load(RDX,RBP,-node->var->offset);
                x64_load(RDX,RDX,24);
                x64_store(RDX,i*8,RAX);
                continue;
            }
            if (slots[i] == GUI_SLOT(event.text)) x64_mov(RCX, RAX);
            else x64_load(RCX, R14, slots[i]);
            if (slots[i] == GUI_SLOT(event.delta) || slots[i] == GUI_SLOT(event.elapsed) ||
                slots[i] == GUI_SLOT(event.fps)) {
                /* Zero covers non-frame events, the first frame and incomplete samples. */
                int zero = new_label("gui.clock.zero");
                x64_test(RCX, RCX);
                x64_jcc(CC_Z, zero);
                x64_cvtsi2sd(0, RCX);
                x64_load(R11, R14, GUI_SLOT(clock.frequency));
                x64_cvtsi2sd(1, R11);
                if (slots[i] == GUI_SLOT(event.fps)) {
                    x64_sse_sd(SSE_MUL, 0, 1);
                    x64_load(R11, R14, GUI_SLOT(clock.rate_ticks));
                    x64_cvtsi2sd(1, R11);
                }
                x64_sse_sd(SSE_DIV, 0, 1);
                x64_movq_from_xmm(RCX, 0);
                x64_bind(zero);
            } else if (slots[i] == GUI_SLOT(event.wheel_x) || slots[i] == GUI_SLOT(event.wheel_y)) {
                gen_wheel_units(RCX);
            }
            x64_store(RDX, i*8, RCX);
        }
        x64_mov_imm(RAX, 1);
    }
    x64_bind(done);
}
#undef GUI_SLOT

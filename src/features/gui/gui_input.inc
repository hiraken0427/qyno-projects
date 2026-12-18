/* Native messages can arrive inside a sent message or a modal dialog.
 * Only the outer iterator advances the application's view of held keys. */
static void wake_iterator(GuiRuntime *g)
{
    if (g->input.waiting) {
        g->input.waiting = 0;
        API(g->post,int,Word,Uint,Word,Word)(0,WM_WAKE,0,0);
    }
}

static void free_queue(GuiRuntime *g)
{
    if (g->input.queue)
        API(g->release_pages,int,void *,Word,Uint)(g->input.queue,0,0x8000);
    g->input.queue = NULL;
}

static int grow_queue(GuiRuntime *g)
{
    GuiInput *in = &g->input;
    Uint capacity = in->capacity ? in->capacity * 2 : 32;
    if (capacity > 16384) return 0;
    GuiEvent *queue = API(g->allocate_pages,GuiEvent *,Word,Word,Uint,Uint)
        (0,capacity * sizeof(GuiEvent),0x3000,4);
    if (!queue) return 0;
    for (Uint i = 0; i < in->count; i++)
        queue[i] = in->queue[(in->head + i) % in->capacity];
    free_queue(g);
    in->queue = queue;
    in->capacity = capacity;
    in->head = 0;
    return 1;
}

static GuiEvent event_snapshot(GuiRuntime *g, Uint kind)
{
    GuiInput *in = &g->input;
    return (GuiEvent){
        .row=UINT64_MAX,.column=UINT64_MAX,.selected_index=UINT64_MAX, .kind = kind, .width = g->view.width, .height = g->view.height,
        .client_width = g->width, .client_height = g->height,
        .ctrl = in->held[GUI_KEY_left_ctrl] || in->held[GUI_KEY_right_ctrl],
        .shift = in->held[GUI_KEY_left_shift] || in->held[GUI_KEY_right_shift],
        .alt = in->held[GUI_KEY_left_alt] || in->held[GUI_KEY_right_alt]
    };
}

static GuiEvent *enqueue(GuiRuntime *g, Uint kind)
{
    GuiInput *in = &g->input;
    if (in->failed || !g->hwnd) return NULL;
    /* The separate frame slot is a barrier to resize/move coalescing. */
    if (in->count > in->skip_changes && (!g->clock.pending || g->clock.ahead < in->count) &&
        (kind == GUI_EVENT_resized || kind == GUI_EVENT_mouse_move)) {
        Uint last = (in->head + in->count - 1) % in->capacity;
        if (in->queue[last].kind == kind) in->count--;
    }
    if (in->count == in->capacity && !grow_queue(g)) {
        in->failed = 1;
        wake_iterator(g);
        return NULL;
    }
    GuiEvent *e = &in->queue[(in->head + in->count++) % in->capacity];
    *e = event_snapshot(g,kind);
    wake_iterator(g);
    return e;
}

static void deliver(GuiRuntime *g)
{
    GuiInput *in = &g->input;
    GuiEvent *e = &g->event;
    /* A frame exposes a stable snapshot until the next delivery. Events
     * queued before a resume still update held state, but cannot fire edges. */
    if (e->kind == GUI_EVENT_frame) in->frame = (GuiChanges){0};
    int collect = g->clock.fps && !g->clock.paused && !in->skip_changes;
    if (in->skip_changes) in->skip_changes--;
    *e = in->queue[in->head];
    in->head = (in->head + 1) % in->capacity;
    in->count--;
    switch (e->kind) {
    case GUI_EVENT_close_requested:
        in->pending_close = 0;
        in->confirming = 1;
        break;
    case GUI_EVENT_key_down: case GUI_EVENT_key_up:
        if (e->key) {
            int down = e->kind == GUI_EVENT_key_down;
            if (collect && !e->repeat && in->keys[e->key] != down) {
                if (down) in->pending.key_pressed[e->key] = 1;
                else in->pending.key_released[e->key] = 1;
            }
            in->keys[e->key] = down;
        }
        break;
    case GUI_EVENT_mouse_down: case GUI_EVENT_mouse_up:
        if (e->button) {
            int down = e->kind == GUI_EVENT_mouse_down;
            if (collect && in->buttons[e->button] != down) {
                if (down) in->pending.mouse_pressed[e->button] = 1;
                else in->pending.mouse_released[e->button] = 1;
            }
            in->buttons[e->button] = down;
        }
        /* fall through */
    case GUI_EVENT_mouse_move: case GUI_EVENT_mouse_wheel:
        in->raw_x = e->raw_x;
        in->raw_y = e->raw_y;
        in->mouse_present = 1;
        update_mouse(g,e);
        e->x = in->mouse_x;
        e->y = in->mouse_y;
        if (collect && e->kind == GUI_EVENT_mouse_wheel) {
            in->pending.wheel_x += (int64_t)e->wheel_x;
            in->pending.wheel_y += (int64_t)e->wheel_y;
        }
        break;
    case GUI_EVENT_mouse_leave:
        in->mouse_present = in->mouse_inside = 0;
        break;
    case GUI_EVENT_resized:
        if (in->mouse_present) update_mouse(g,e);
        break;
    case GUI_EVENT_focus_gained:
        in->focused = 1;
        break;
    case GUI_EVENT_focus_lost:
        in->focused = 0;
        in->pending = (GuiChanges){0};
        for (int i=0; i<GUI_KEY_COUNT; i++) in->keys[i] = 0;
        /* fall through */
    case GUI_EVENT_mouse_cancelled:
        for (int i=0; i<GUI_BUTTON_COUNT; i++) {
            in->buttons[i] = 0;
            in->pending.mouse_pressed[i] = in->pending.mouse_released[i] = 0;
        }
        break;
    }
}

static Uint logical_key(Word vk, Word flags)
{
    static const uint8_t keys[] = {
#define MAP_KEY(name, value) [value] = GUI_KEY_##name,
        GUI_KEYS(MAP_KEY)
#undef MAP_KEY
    };
    int extended = (flags >> 24) & 1;
    if (vk == 0x10) return ((flags >> 16) & 255) == 0x36 ? GUI_KEY_right_shift : GUI_KEY_left_shift;
    if (vk == 0x11) return extended ? GUI_KEY_right_ctrl : GUI_KEY_left_ctrl;
    if (vk == 0x12) return extended ? GUI_KEY_right_alt : GUI_KEY_left_alt;
    if (vk == 0x0d && extended) return GUI_KEY_numpad_enter;
    return vk < 256 ? keys[vk] : GUI_KEY_unknown;
}

/* A Unicode window receives committed IME input via the default WM_IME_CHAR
 * handler. Decode only WM_CHAR here, once, without holding any GC pointers. */
static void emit_scalar(GuiRuntime *g, Uint cp)
{
    if (cp < 32 || (cp >= 127 && cp < 160)) return;
    GuiEvent *e = enqueue(g,GUI_EVENT_text_input);
    if (!e) return;
    Uint n = cp < 128 ? 1 : cp < 2048 ? 2 : cp < 65536 ? 3 : 4;
    e->text = n;
    for (Uint i=n-1; i; i--) {
        e->utf8 |= (Word)(0x80 | (cp & 63)) << (i*8);
        cp >>= 6;
    }
    e->utf8 |= cp | (n == 1 ? 0 : n == 2 ? 0xc0 : n == 3 ? 0xe0 : 0xf0);
}

static void input_char(GuiRuntime *g, Wide unit)
{
    Wide high = g->input.high;
    g->input.high = 0;
    if (high) {
        if (unit >= 0xdc00 && unit <= 0xdfff) {
            emit_scalar(g,0x10000 + ((high - 0xd800) << 10) + unit - 0xdc00);
            return;
        }
        emit_scalar(g,0xfffd);
    }
    if (unit >= 0xd800 && unit <= 0xdbff) g->input.high = unit;
    else emit_scalar(g,unit >= 0xdc00 && unit <= 0xdfff ? 0xfffd : unit);
}

static void release_capture(GuiRuntime *g)
{
    if (USER(GetCapture,Word,void)() == g->hwnd)
        USER(ReleaseCapture,int,void)();
}

static void cancel_drag(GuiRuntime *g)
{
    if (g->input.pressed) {
        g->input.pressed = 0;
        enqueue(g,GUI_EVENT_mouse_cancelled);
        release_capture(g);
    }
}

static void mouse_message(GuiRuntime *g, Uint msg, Word wp, Word lp)
{
    GuiInput *in = &g->input;
    struct { int x, y; } point = {(int16_t)lp,(int16_t)(lp >> 16)};
    Uint kind, button = GUI_BUTTON_unknown;
    if (msg == WM_MOUSEMOVE) {
        kind = GUI_EVENT_mouse_move;
        if (!in->tracking && point.x >= 0 && point.y >= 0 &&
            (Uint)point.x < g->width && (Uint)point.y < g->height) {
            struct { Uint size, flags; Word hwnd; Uint hover; } track = {sizeof(track),2,g->hwnd,0};
            in->tracking = USER(TrackMouseEvent,int,void *)(&track);
        }
    } else if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL) {
        kind = GUI_EVENT_mouse_wheel;
        if (!USER(ScreenToClient,int,Word,void *)(g->hwnd,&point)) {
            in->failed = 1;
            wake_iterator(g);
            return;
        }
    } else {
        switch (msg) {
        case WM_LBUTTONDOWN: case WM_LBUTTONUP: button = GUI_BUTTON_left; break;
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: button = GUI_BUTTON_right; break;
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: button = GUI_BUTTON_middle; break;
        case WM_XBUTTONDOWN: case WM_XBUTTONUP: button = (Wide)(wp >> 16) == 1 ? GUI_BUTTON_x1 : GUI_BUTTON_x2; break;
        default: return;
        }
        kind = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN ||
               msg == WM_MBUTTONDOWN || msg == WM_XBUTTONDOWN ?
            GUI_EVENT_mouse_down : GUI_EVENT_mouse_up;
    }
    GuiEvent *e = enqueue(g,kind);
    if (!e) return;
    e->raw_x = point.x;
    e->raw_y = point.y;
    e->button = button;
    if (msg == WM_MOUSEWHEEL) e->wheel_y = (int16_t)(wp >> 16);
    if (msg == WM_MOUSEHWHEEL) e->wheel_x = (int16_t)(wp >> 16);
    if (kind == GUI_EVENT_mouse_down) {
        int first = !in->pressed;
        in->pressed |= 1u << button;
        if (first) {
            USER(SetCapture,Word,Word)(g->hwnd);
            if (USER(GetCapture,Word,void)() != g->hwnd) cancel_drag(g);
        }
    } else if (kind == GUI_EVENT_mouse_up) {
        /* ReleaseCapture can synchronously deliver WM_CAPTURECHANGED. */
        in->pressed &= ~(1u << button);
        if (!in->pressed) release_capture(g);
    }
}

static void input_message(GuiRuntime *g, Uint msg, Word wp, Word lp)
{
    GuiInput *in = &g->input;
    if (msg == WM_KEYDOWN || msg == WM_KEYUP ||
        msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) {
        Uint key = logical_key(wp,lp);
        int down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
        if (key) in->held[key] = down;
        Uint count = down && (Wide)lp ? (Wide)lp : 1;
        for (Uint i=0; i<count; i++) {
            GuiEvent *e = enqueue(g,down ? GUI_EVENT_key_down : GUI_EVENT_key_up);
            if (!e) break;
            e->key = key;
            e->repeat = down && (i || (lp & (1u << 30)));
        }
    } else if (msg == WM_CHAR) {
        Uint count = (Wide)lp ? (Wide)lp : 1;
        for (Uint i=0; i<count && !in->failed; i++) input_char(g,(Wide)wp);
    } else if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        int focused = msg == WM_SETFOCUS;
        if (!focused) {
            cancel_drag(g);
            in->high = 0;
            for (int i=0; i<GUI_KEY_COUNT; i++) in->held[i] = 0;
        }
        if (focused != in->has_focus && !in->initializing)
            enqueue(g,focused ? GUI_EVENT_focus_gained : GUI_EVENT_focus_lost);
        in->has_focus = focused;
    } else if (msg == WM_CAPTURECHANGED || msg == WM_CANCELMODE) {
        cancel_drag(g);
    } else if (msg == WM_MOUSELEAVE) {
        in->tracking = 0;
        enqueue(g,GUI_EVENT_mouse_leave);
    } else if (msg >= WM_MOUSEMOVE && msg <= WM_MOUSEHWHEEL) {
        mouse_message(g,msg,wp,lp);
    }
}

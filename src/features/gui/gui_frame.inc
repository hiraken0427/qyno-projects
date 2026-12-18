/* No timer messages or worker thread. A due frame owns a separate slot
 * behind the already queued input, so it cannot consume input capacity. */
static void reset_frames(GuiRuntime *g)
{
    GuiClock *clock = &g->clock;
    g->input.pending = (GuiChanges){0};
    g->input.skip_changes = g->input.count;
    clock->rate_count = clock->rate_ticks = 0;
    clock->started = clock->pending = 0;
    clock->ahead = 0;
    clock->remainder = 0;
}

static int setup_frames(GuiRuntime *g, int fps)
{
    GuiClock *clock = &g->clock;
    *clock = (GuiClock){0};
    if (!fps) return 0;
    if (fps < 0 || fps > 1000) {
        int code = failure(g,ERROR_WINDOW_OPERATION,NULL);
        append(g," - 0 <= fps <= 1000");
        return code;
    }
    Word frequency = LOOKUP(g->kernel,QueryPerformanceFrequency);
    clock->counter = LOOKUP(g->kernel,QueryPerformanceCounter);
    clock->peek = LOOKUP(g->user,PeekMessageW);
    clock->wait = LOOKUP(g->user,MsgWaitForMultipleObjectsEx);
    if (!frequency || !clock->counter || !clock->peek || !clock->wait)
        return failure(g,ERROR_RUNTIME_DLL_SYMBOL,"GetProcAddress");
    if (!API(frequency,int,Word *)(&clock->frequency) ||
        clock->frequency < (Word)fps || clock->frequency > UINT64_MAX/2000)
        return failure(g,ERROR_WINDOW_OPERATION,"QueryPerformanceFrequency");
    clock->fps = fps;
    return 0;
}

/* Advance to the next point on the original time grid. Skip whole seconds
 * before multiplying, then carry the fractional part of each period. */
static void advance_deadline(GuiClock *clock, Word now)
{
    Word hz = clock->frequency, fps = clock->fps;
    Word late = (now - clock->deadline) % hz;
    Word periods = late * fps / hz + 1;
    Word ticks = periods * hz + clock->remainder;
    if (ticks / fps <= late) ticks += hz;
    clock->deadline = now - late + ticks / fps;
    clock->remainder = ticks % fps;
}

static Uint frame_wait(GuiClock *clock, Word now)
{
    Word remaining = clock->deadline - now;
    return (Uint)((remaining * 1000 + clock->frequency - 1) / clock->frequency);
}

static int frame_ready(GuiRuntime *g, Word now)
{
    GuiClock *clock = &g->clock;
    if (!clock->pending) {
        if (clock->started && now < clock->deadline) return 0;
        clock->pending = 1;
        clock->ahead = g->input.count;
        clock->frame = event_snapshot(g,GUI_EVENT_frame);
    }
    if (clock->ahead) return 0;
    g->event = clock->frame;
    g->input.frame = g->input.pending;
    g->input.pending = (GuiChanges){0};
    g->event.index = clock->next_index++;
    if (clock->started) {
        g->event.delta = now - clock->previous;
        clock->elapsed += g->event.delta;
    } else {
        clock->deadline = now;
        clock->sample_start = now;
        clock->sample_index = g->event.index;
    }
    /* Count delivered intervals, not scheduled deadlines. Keep all clocks
     * in integer ticks until the compiler converts the public event fields. */
    if (now - clock->sample_start >= clock->frequency) {
        clock->rate_ticks = now - clock->sample_start;
        clock->rate_count = g->event.index - clock->sample_index;
        clock->sample_index = g->event.index;
        clock->sample_start = now;
    }
    g->event.fps = clock->rate_count;
    g->event.elapsed = clock->elapsed;
    clock->started = 1;
    clock->previous = now;
    clock->pending = 0;
    advance_deadline(clock,now);
    return 1;
}

static int poll_messages(GuiRuntime *g)
{
    for (int i=0; i<32 && g->hwnd && !g->input.count && !g->input.failed; i++) {
        Message m;
        if (!API(g->clock.peek,int,Message *,Word,Uint,Uint,Uint)(&m,0,0,0,1)) break;
        if (m.id == 0x12) return 0; /* WM_QUIT */
        if (!m.window && m.id == WM_WAKE) continue;
        if (control_key(g,&m)) continue;
        USER(TranslateMessage,int,Message *)(&m);
        USER(DispatchMessageW,Word,Message *)(&m);
    }
    return 1;
}

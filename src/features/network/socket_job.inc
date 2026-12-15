/* The worker owns its arena. Only the scheduler publishes values into the
   language heap, after joining the thread. Arguments are rooted by its task. */
typedef struct Block {
    struct Block *next;
    Word used, size;
    U8 data[];
} Block;
typedef struct {
    NetRequest work;
    Block *blocks;
    void *kernel;
    void *(__attribute__((ms_abi)) * reserve)(void *, Word, int, int);
    int(__attribute__((ms_abi)) * release)(void *, Word, int);
    void *(__attribute__((ms_abi)) * create)(void *, Word, void *, void *, int, void *);
    int(__attribute__((ms_abi)) * wait)(Word, unsigned);
    int(__attribute__((ms_abi)) * close)(Word);
    SocketState state;
} Job;

static void *arena_alloc(NetRequest *w, Word size) {
    Job *j = w->job;
    Block *b = j->blocks;
    size = (size + 7) & ~7ULL;
    if (!b || size > b->size - b->used) {
        Word len = size > 65536 ? size : 65536;
        b = w->linux_call ? w->reserve(1, len + sizeof(Block))
                          : j->reserve(0, len + sizeof(Block), 0x3000, 4);
        if (!b)
            __builtin_trap();
        b->next = j->blocks;
        b->size = len;
        j->blocks = b;
    }
    U8 *p = b->data + b->used;
    b->used += size;
    return p;
}
static void *worker(void *arg) {
    NetRequest *w = arg;
    net_run(w);
    __atomic_store_n(&w->done, 1, __ATOMIC_RELEASE);
    return 0;
}
static unsigned __attribute__((ms_abi)) win_worker(void *arg) {
    worker(arg);
    return 0;
}
static Word publish_bytes(NetRequest *q, Word item) {
    Bytes *b = (Bytes *)item;
    return b ? (Word)bytes(q, b->s, b->n) : 0;
}
static Vector *publish_vector(NetRequest *q, Word item) {
    Vector *a = (Vector *)item, *b = vector(q, a->n, a->shape);
    copy(b->v, a->v, a->n * 8);
    return b;
}
static void publish_state(NetRequest *q, SocketState *dest, SocketState *src) {
    *dest = *src;
    if (src->reason)
        dest->reason = (Bytes *)publish_bytes(q, (Word)src->reason);
    if (src->request) {
        Vector *v = publish_vector(q, (Word)src->request);
        dest->request = v;
        for (int i = 0; i < 5; i++)
            if (i != 2)
                v->v[i] = publish_bytes(q, v->v[i]);
        Vector *o = publish_vector(q, v->v[2]);
        v->v[2] = (Word)o;
        o->v[1] = publish_bytes(q, o->v[1]);
    }
    if (src->buf) {
        dest->buf = alloc(q, src->cap);
        copy(dest->buf, src->buf, src->end);
    }
}
static void publish_result(NetRequest *q, NetRequest *w) {
    if (w->method == SO_WS || w->method == SO_EXCHANGE || w->method == SO_CONNECT || w->method == SO_ACCEPT) {
        SocketState *s = new_state(q);
        publish_state(q, s, (SocketState *)w->result);
        q->result = (Word)s;
        if (q->cancel) {
            Session x = {.q = q, .s = s};
            socket_drop(&x);
        }
        return;
    }
    if (q->cancel)
        return;
    if (w->method == SO_WS_SEND || w->method == SO_RESPOND || w->method == SO_WRITE ||
        w->method == SO_WRITE_LINE || w->method == SO_SEND) {
        q->result = w->result;
        return;
    }
    Vector *v = publish_vector(q, w->result);
    q->result = (Word)v;
    if (w->method == SO_WS_RECV) {
        if (v->v[0]) {
            Vector *m = publish_vector(q, v->v[1]);
            v->v[1] = (Word)m;
            m->v[1] = (Word)publish_vector(q, m->v[1]);
        }
    } else if (w->method == SO_LINE)
        v->v[1] = publish_bytes(q, v->v[1]);
    else if (w->method == SO_RECEIVE) {
        Vector *peer = publish_vector(q, v->v[0]);
        v->v[0] = (Word)peer;
        peer->v[0] = publish_bytes(q, peer->v[0]);
        v->v[1] = (Word)publish_vector(q, v->v[1]);
    } else if (w->op == NET_RESOLVE) {
        for (Word i = 0; i < v->n; i++)
            v->v[i] = publish_bytes(q, v->v[i]);
    } else if (w->op >= NET_GET && w->op <= NET_UPLOAD) {
        int start = w->op == NET_DOWNLOAD ? 1 : 2, end = w->op == NET_DOWNLOAD ? 3 : 5;
        for (int i = start; i < end; i++)
            v->v[i] = publish_bytes(q, v->v[i]);
    }
}
void net_execute(NetRequest *q) {
    if (!q->phase) {
        net_run(q);
        return;
    }
    if(q->phase==5){
        q->suspended=0;
        net_run(q);
        if(!q->suspended)q->phase=4;
        return;
    }
    if(q->phase==3){
        if(q->cooperative && q->progress){
            Session session={.q=q,.s=(SocketState*)q->arg[15]};
            socket_drop(&session);
        }
        q->domain=3;
        if(!q->status)q->status=TIMEOUT;
        q->message=str(q,q->status==TIMEOUT&&!q->cooperative?
            (q->jp?"通信の開始を待っている間に制限時間を超えました":"Request timed out while queued"):
            error_message(q->status,q->jp));
        q->phase=4;
        return;
    }
    if (q->phase == 1) {
        Job *j = alloc(q, sizeof(*j));
        q->job = j;
        NetRequest *w = &j->work;
        *w = *q;
        w->allocate = arena_alloc;
        w->start = worker;
        if (q->arg[15]) {
            j->state = *(SocketState *)q->arg[15];
            w->arg[15] = (Word)&j->state;
        }
        if (q->linux_call) {
            w->platform = 1;
            q->linux_call(w);
            if (w->os)
                goto failed;
        } else {
            j->kernel = q->load((const uint16_t *)u"kernel32.dll", 0, 2048);
            if (!j->kernel)
                goto failed;
#define PROC(f, s)                                                                                           \
    j->f = (__typeof__(j->f))q->symbol(j->kernel, #s);                                                       \
    if (!j->f)                                                                                               \
    goto failed
            PROC(reserve, VirtualAlloc);
            PROC(release, VirtualFree);
            PROC(create, CreateThread);
            PROC(wait, WaitForSingleObject);
            PROC(close, CloseHandle);
#undef PROC
            w->thread = (Word)j->create(0, 2097152, win_worker, w, 0, 0);
            if (!w->thread)
                goto failed;
        }
        q->phase = 2;
        return;
    }
    Job *j = q->job;
    NetRequest *w = &j->work;
    if (q->cancel)
        __atomic_store_n(&w->cancel, 1, __ATOMIC_RELEASE);
    if (!__atomic_load_n(&w->done, __ATOMIC_ACQUIRE))
        return;
    if (q->linux_call) {
        w->platform = 2;
        q->linux_call(w);
    } else {
        j->wait(w->thread, ~0u);
        j->close(w->thread);
    }
    q->status = w->status;
    q->domain = w->domain;
    q->os = w->os;
    if (q->arg[15])
        publish_state(q, (SocketState *)q->arg[15], &j->state);
    if (!w->status)
        publish_result(q, w);
    else {
        q->message = (Bytes *)publish_bytes(q, (Word)w->message);
        q->host = (Bytes *)publish_bytes(q, (Word)w->host);
    }
    while (j->blocks) {
        Block *b = j->blocks;
        j->blocks = b->next;
        if (q->linux_call)
            w->release(b);
        else
            j->release(b, 0, 0x8000);
    }
    if (j->kernel)
        q->unload(j->kernel);
    q->phase = 4;
    return;
failed:
    if (q->job && ((Job *)q->job)->kernel)
        q->unload(((Job *)q->job)->kernel);
    q->domain = 3;
    q->status = RESOURCE_LIMIT;
    q->message = str(q, error_message(q->status, q->jp));
    q->phase = 4;
}

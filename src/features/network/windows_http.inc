static uint16_t *wide_ascii(NetRequest *q, const char *s)
{
    Word n = length(s);
    uint16_t *p = alloc(q, 2 * n + 2);
    for (Word i = 0; i <= n; i++)
        p[i] = (U8)s[i];
    return p;
}
#define API(lib, ret, name, ...)                                                                             \
    ret(__attribute__((ms_abi)) * name)(__VA_ARGS__) = (__typeof__(name))q->symbol(lib, #name);              \
    if (!name)                                                                                               \
    goto done
#include "windows_file.inc"
/* All callbacks finish before the worker releases its arena. */
typedef struct {unsigned ready, closed, error, count;} HttpCompletion;
static void __attribute__((ms_abi)) http_completion(void *handle,Word context,unsigned event,void *info,unsigned size)
{
    (void)handle;
    HttpCompletion *c=(HttpCompletion *)context;
    if(!c)return;
    if(event==0x800){__atomic_store_n(&c->closed,1,__ATOMIC_RELEASE);return;}
    if(event==0x200000)c->error=((unsigned*)info)[2];
    if(event==0x80000)c->count=size;
    if(event==0x100000)c->count=*(unsigned*)info;
    __atomic_store_n(&c->ready,1,__ATOMIC_RELEASE);
}
static void win_http(Transfer *t)
{
    NetRequest *q = t->q;
    HttpCompletion completion={0};
    int async=q->job!=0, callback=0;
    WinFile file = {0};
    q->status = UNAVAILABLE;
    void *session = 0, *conn = 0, *req = 0;
    void *lib = q->load((const uint16_t *)u"winhttp.dll", 0, 2048);
    void *kernel = q->load((const uint16_t *)u"kernel32.dll", 0, 2048);
    if (!lib || !kernel)
        goto done;
    if ((q->op == NET_DOWNLOAD || q->op == NET_UPLOAD) && !win_prepare(t, &file, kernel))
        goto done;
    API(kernel, unsigned, GetLastError, void);
    API(kernel, Word, GetTickCount64, void);
    API(kernel, void, Sleep, unsigned);
    API(lib,Word,WinHttpSetStatusCallback,void *,__typeof__(&http_completion),unsigned,Word);
    API(lib, void *, WinHttpOpen, uint16_t *, int, void *, void *, int);
    API(lib, void *, WinHttpConnect, void *, uint16_t *, unsigned short, int);
    API(lib, void *, WinHttpOpenRequest, void *, uint16_t *, uint16_t *, void *, void *, void *, unsigned);
    API(lib, int, WinHttpSetOption, void *, int, void *, int);
    API(lib, int, WinHttpSetTimeouts, void *, int, int, int, int);
    API(lib, int, WinHttpAddRequestHeaders, void *, uint16_t *, int, unsigned);
    API(lib, int, WinHttpWriteData, void *, void *, unsigned, unsigned *);
    API(lib, int, WinHttpSendRequest, void *, void *, unsigned, void *, unsigned, unsigned, Word);
    API(lib, int, WinHttpReceiveResponse, void *, void *);
    API(lib, int, WinHttpQueryHeaders, void *, unsigned, void *, void *, unsigned *, void *);
    API(lib, int, WinHttpReadData, void *, void *, unsigned, unsigned *);
    API(lib, int, WinHttpCloseHandle, void *);
    if (!t->deadline)
        t->deadline = GetTickCount64() + q->ms;
    session = WinHttpOpen(wide_ascii(q, t->agent), 1, 0, 0, async?0x10000000:0);
    if (!session)
        goto failed;
    unsigned proto = 0x2800;
    if (t->secure && !WinHttpSetOption(session, 84, &proto, 4)) {
        proto = 0x800;
        if (!WinHttpSetOption(session, 84, &proto, 4))
            goto failed;
    }
    conn = WinHttpConnect(session, wide_ascii(q, t->host), t->port, 0);
    if (!conn)
        goto failed;
    req = WinHttpOpenRequest(conn, wide_ascii(q, t->method), wide_ascii(q, t->target), 0, 0, 0,
                             0x40 | (t->secure ? 0x800000 : 0));
    if (!req)
        goto failed;
    unsigned disable = 7, policy = 0;
    if (!WinHttpSetOption(req, 63, &disable, 4) || !WinHttpSetOption(req, 88, &policy, 4))
        goto failed;
    for (int i = 0; i < t->count; i++)
        if (!WinHttpAddRequestHeaders(req, wide_ascii(q, t->headers[i]), -1, 0x20000000))
            goto failed;
#define DEADLINE()                                                                                           \
    do {                                                                                                     \
        Word now = GetTickCount64();                                                                         \
        if (net_cancelled(q) || now >= t->deadline) {                                                                            \
            q->status = TIMEOUT;                                                                             \
            goto cleanup;                                                                                    \
        }                                                                                                    \
        int ms = t->deadline - now;                                                                          \
        if (!WinHttpSetTimeouts(req, ms, ms, ms, ms))                                                        \
            goto failed;                                                                                     \
    } while (0)
    DEADLINE();
    Word context=async?(Word)&completion:0;
    if(async){
        if(!WinHttpSetOption(req,45,&context,sizeof(context)) ||
            WinHttpSetStatusCallback(req,http_completion,0x7a0800,0)==~(Word)0)goto failed;
        callback=1;
    }
#define WAIT_HTTP() do { if(async){ \
    while(!__atomic_load_n(&completion.ready,__ATOMIC_ACQUIRE)){ \
        if(net_cancelled(q)||GetTickCount64()>=t->deadline){q->status=TIMEOUT;goto cleanup;} \
        Sleep(2); \
    } \
    if(completion.error)goto failed; \
    __atomic_store_n(&completion.ready,0,__ATOMIC_RELEASE); \
} }while(0)
    unsigned size = t->send ? t->send->n : 0;
    if (!WinHttpSendRequest(req, 0, 0, t->send ? t->send->s : 0, size,
                            q->op == NET_UPLOAD ? t->upload_size : size, context))
        goto failed;
    WAIT_HTTP();
    DEADLINE();
    if (q->op == NET_UPLOAD) {
        U8 *chunk = alloc(q, 65536);
        while (t->sent < t->upload_size) {
            DEADLINE();
            unsigned n = t->upload_size - t->sent, got = 0;
            if (!file.read(file.handle, chunk, n < 65536 ? n : 65536, &got, 0) || !got) {
                win_file_error(t, 0);
                goto cleanup;
            }
            for (unsigned pos = 0; pos < got;) {
                unsigned wrote = 0;
                if (!WinHttpWriteData(req, chunk + pos, got - pos, async?0:&wrote))goto failed;
                WAIT_HTTP();
                if(async)wrote=completion.count;
                if(!wrote)goto failed;
                pos += wrote;
                t->sent += wrote;
            }
        }
        DEADLINE();
    }
    if (!WinHttpReceiveResponse(req, 0))
        goto failed;
    WAIT_HTTP();
    unsigned code = 0, n = 4;
    if (!WinHttpQueryHeaders(req, 19 | 0x20000000, 0, &code, &n, 0))
        goto failed;
    t->code = code;
    uint16_t *raw = alloc(q, 131076);
    n = 131076;
    if (!WinHttpQueryHeaders(req, 22, 0, raw, &n, 0))
        goto failed;
    Word start = 0;
    while (start < n / 2 && raw[start++] != 10) {
    }
    if (n / 2 - start > 65536) {
        q->status = TOO_BIG;
        goto cleanup;
    }
    for (Word i = start; i < n / 2; i++)
        t->raw[t->raw_len++] = (char)raw[i];
    q->status = 0;
    if (!inspect(t) || t->discard)
        goto cleanup;
    if (q->op == NET_DOWNLOAD && !win_begin(t, &file))
        goto cleanup;
    U8 *tmp = alloc(q, 65536);
    while (1) {
        DEADLINE();
        unsigned got = 0;
        if (!WinHttpReadData(req, tmp, 65536, async?0:&got))
            goto failed;
        WAIT_HTTP();
        if(async)got=completion.count;
        if (!got)
            break;
        if (got > t->limit - t->size) {
            q->status = TOO_BIG;
            goto cleanup;
        }
        if (q->op == NET_DOWNLOAD) {
            for (unsigned pos = 0; pos < got;) {
                unsigned wrote = 0;
                if (!file.write(file.handle, tmp + pos, got - pos, &wrote, 0) || !wrote) {
                    win_file_error(t, file.last());
                    goto cleanup;
                }
                pos += wrote;
                t->size += wrote;
            }
            continue;
        }
        if (t->size + got > t->capacity) {
            Word cap = t->capacity ? 2 * t->capacity : 65536;
            if (cap > t->limit)
                cap = t->limit;
            U8 *next = alloc(q, cap);
            copy(next, t->received, t->size);
            t->received = next;
            t->capacity = cap;
        }
        copy(t->received + t->size, tmp, got);
        t->size += got;
    }
    goto cleanup;
failed:
    q->os = completion.error?completion.error:GetLastError();
    switch (q->os) {
    case 12002:
        q->status = TIMEOUT;
        break;
    case 12007:
        q->status = NO_HOST;
        break;
    case 12029:
        q->status = UNREACHABLE;
        break;
    case 12030:
    case 12031:
        q->status = LOST;
        break;
    case 12175:
    case 12037:
    case 12038:
    case 12045:
    case 12057:
        q->status = BAD_CERT;
        break;
    case 12157:
        q->status = TLS_FAILURE;
        break;
    case 12152:
        q->status = BAD_REPLY;
        break;
    case 122:
    case 12182:
        q->status = TOO_BIG;
        break;
    default:
        q->status = OS_ERROR;
    }
cleanup:
    if (req)
        WinHttpCloseHandle(req);
    if(callback)while(!__atomic_load_n(&completion.closed,__ATOMIC_ACQUIRE))Sleep(1);
    if (conn)
        WinHttpCloseHandle(conn);
    if (session)
        WinHttpCloseHandle(session);
done:
    win_finish(t, &file);
    if (lib)
        q->unload(lib);
    if (kernel)
        q->unload(kernel);
}
#undef WAIT_HTTP
#undef DEADLINE
#undef API

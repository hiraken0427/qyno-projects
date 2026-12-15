typedef struct {
    void *handle;
    uint16_t *path, *pending;
    int created;
    unsigned(__attribute__((ms_abi)) * last)(void);
    unsigned(__attribute__((ms_abi)) * attrs)(uint16_t *);
    void *(__attribute__((ms_abi)) * open)(uint16_t *, unsigned, unsigned, void *, unsigned, unsigned,
                                           void *);
    int(__attribute__((ms_abi)) * close)(void *);
    int(__attribute__((ms_abi)) * read)(void *, void *, unsigned, unsigned *, void *);
    int(__attribute__((ms_abi)) * write)(void *, void *, unsigned, unsigned *, void *);
    int(__attribute__((ms_abi)) * sync)(void *);
    int(__attribute__((ms_abi)) * move)(uint16_t *, uint16_t *, unsigned);
    int(__attribute__((ms_abi)) * remove)(uint16_t *);
    Word(__attribute__((ms_abi)) * tick)(void);
} WinFile;
static void win_file_error(Transfer *t, unsigned e)
{
    NetRequest *q = t->q;
    q->domain = 0;
    q->os = e;
    q->status = e == 2 || e == 3       ? 1
                : e == 5               ? 2
                : e == 80 || e == 183  ? 3
                : e == 123 || e == 267 ? 4
                : e == 112             ? 7
                : e == 32              ? 10
                : e == 534             ? 13
                                       : 11;
}
static int win_check(Transfer *t, WinFile *f)
{
    unsigned a = f->attrs(f->path);
    if (a == 0xffffffff) {
        unsigned e = f->last();
        if (e == 2 && t->q->op == NET_DOWNLOAD)
            return 1;
        win_file_error(t, e);
        return 0;
    }
    if (a & 0x410) {
        win_file_error(t, 123);
        return 0;
    }
    if (t->q->op == NET_DOWNLOAD && !t->q->arg[9]) {
        win_file_error(t, 183);
        return 0;
    }
    return 1;
}
static int win_prepare(Transfer *t, WinFile *f, void *kernel)
{
    NetRequest *q = t->q;
#define FILE_API(member, name)                                                                               \
    f->member = (__typeof__(f->member))q->symbol(kernel, #name);                                             \
    if (!f->member)                                                                                          \
    return 0
    FILE_API(last, GetLastError);
    FILE_API(attrs, GetFileAttributesW);
    FILE_API(open, CreateFileW);
    FILE_API(close, CloseHandle);
    FILE_API(read, ReadFile);
    FILE_API(write, WriteFile);
    FILE_API(sync, FlushFileBuffers);
    FILE_API(move, MoveFileExW);
    FILE_API(remove, DeleteFileW);
    FILE_API(tick, GetTickCount64);
#undef FILE_API
    API(kernel, int, MultiByteToWideChar, unsigned, unsigned, const U8 *, int, uint16_t *, int);
    API(kernel, int, WideCharToMultiByte, unsigned, unsigned, const uint16_t *, int, char *, int, void *,
        void *);
    API(kernel, unsigned, GetFullPathNameW, uint16_t *, unsigned, uint16_t *, uint16_t **);
    API(kernel, unsigned, GetCurrentProcessId, void);
    API(kernel, int, GetFileSizeEx, void *, Word *);
    API(kernel, int, GetFileType, void *);
    Bytes *b = (Bytes *)q->arg[8];
    uint16_t *input = alloc(q, 65536);
    int len = MultiByteToWideChar(65001, 8, b->s, b->n, input, 32767);
    if (!len) {
        win_file_error(t, 123);
        return 0;
    }
    input[len] = 0;
    f->path = alloc(q, 65536);
    uint16_t *last = NULL;
    unsigned n = GetFullPathNameW(input, 32768, f->path, &last);
    if (!n || n > 32767 || !last || !*last || f->path[1] != ':') {
        win_file_error(t, 123);
        return 0;
    }
    for (unsigned i = 2; i < n; i++)
        if (f->path[i] == ':') {
            win_file_error(t, 123);
            return 0;
        }
    if (!win_check(t, f))
        return 0;
    if (q->op == NET_UPLOAD) {
        f->handle = f->open(f->path, 0x80000000, 1, 0, 3, 0x00200080, 0);
        if (f->handle == (void *)-1) {
            f->handle = 0;
            win_file_error(t, f->last());
            return 0;
        }
        if (GetFileType(f->handle) != 1 || !GetFileSizeEx(f->handle, &t->upload_size)) {
            win_file_error(t, 123);
            return 0;
        }
        if (t->upload_size > t->upload_limit) {
            win_file_error(t, 534);
            return 0;
        }
    } else {
        if (!WideCharToMultiByte(65001, 0, f->path, -1, t->absolute, 131072, 0, 0)) {
            win_file_error(t, 123);
            return 0;
        }
        f->pending = alloc(q, 65792);
        copy(f->pending, f->path, (last - f->path) * 2);
        uint16_t *p = f->pending + (last - f->path);
        copy(p, u".qyno-", 12);
        p += 6;
        Word nonce = ((Word)GetCurrentProcessId() << 32) ^ f->tick();
        for (int k = 0; k < 16; k++) {
            *p++ = hex_digit(nonce);
            nonce >>= 4;
        }
        copy(p, u".tmp", 10);
    }
    return 1;
done:
    return 0;
}
static int win_begin(Transfer *t, WinFile *f)
{
    f->handle = f->open(f->pending, 0x40000000, 0, 0, 1, 128, 0);
    if (f->handle == (void *)-1) {
        f->handle = 0;
        win_file_error(t, f->last());
        return 0;
    }
    f->created = 1;
    return 1;
}
static void win_finish(Transfer *t, WinFile *f)
{
    NetRequest *q = t->q;
    if (f->created && !q->status) {
        if (t->expected != UINT64_MAX && t->size != t->expected)
            q->status = LOST;
        else if (!f->sync(f->handle))
            win_file_error(t, f->last());
    }
    if (f->handle && !f->close(f->handle) && !q->status)
        win_file_error(t, f->last());
    if (f->created && !q->status && win_check(t, f)) {
        if (net_cancelled(t->q) || f->tick() >= t->deadline)
            q->status = TIMEOUT;
        else if(net_cancelled(q))q->status=TIMEOUT;
        else if (!f->move(f->pending, f->path, 8 | (q->arg[9] ? 1 : 0)))
            win_file_error(t, f->last());
        else
            f->created = 0;
    }
    if (f->created)
        f->remove(f->pending);
}

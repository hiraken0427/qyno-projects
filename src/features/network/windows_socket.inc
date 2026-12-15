/* Keep one Winsock reference per open socket, including accepted sockets. */
static void win_socket(NetRequest *q, SockIO *s) {
    void *ws = q->load((const uint16_t *)u"ws2_32.dll", 0, 2048);
    int r = -1, addrsize = 32, len = s->family == 4 ? 16 : 28;
    s->error = 10091;
    s->result = -1;
    if (!ws)
        return;
#define PROC(ret, name, ...)                                                                                 \
    ret(__attribute__((ms_abi)) * name)(__VA_ARGS__) = (__typeof__(name))q->symbol(ws, #name);               \
    if (!name)                                                                                               \
    goto done
    PROC(int, WSAStartup, int, void *);
    PROC(int, WSACleanup, void);
    PROC(int, WSAGetLastError, void);
    PROC(Word, socket, int, int, int);
    PROC(Word, accept, Word, void *, void *);
    PROC(int, closesocket, Word);
    PROC(int, ioctlsocket, Word, unsigned, unsigned *);
    PROC(int, getsockname, Word, void *, int *);
    PROC(int, getpeername, Word, void *, int *);
    PROC(int, setsockopt, Word, int, int, void *, int);
    PROC(int, getsockopt, Word, int, int, void *, int *);
    PROC(int, connect, Word, void *, int);
    PROC(int, bind, Word, void *, int);
    PROC(int, listen, Word, int);
    PROC(int, WSAPoll, void *, unsigned, int);
    PROC(int, recv, Word, void *, int, int);
    PROC(int, send, Word, void *, int, int);
    PROC(int, sendto, Word, void *, int, int, void *, int);
    PROC(int, recvfrom, Word, void *, int, int, void *, int *);
#undef PROC
    Word fd = s->fd;
    switch (s->op) {
    case SC_RANDOM: {
        void *lib = q->load((const uint16_t *)u"bcrypt.dll", 0, 2048);
        if (!lib)
            goto done;
        int(__attribute__((ms_abi)) * rng)(void *, void *, unsigned, unsigned) =
            (__typeof__(rng))q->symbol(lib, "BCryptGenRandom");
        if (rng && !rng(0, s->data, s->n, 2))
            r = s->n;
        q->unload(lib);
        break;
    }
    case SC_TIME: {
        void *k = q->load((const uint16_t *)u"kernel32.dll", 0, 2048);
        if (!k)
            goto done;
        Word(__attribute__((ms_abi)) * tick)(void) = (__typeof__(tick))q->symbol(k, "GetTickCount64");
        if (tick) {
            s->handle = tick();
            r = 0;
        }
        q->unload(k);
        break;
    }
    case SC_OPEN:
    case SC_ACCEPT: {
        U8 info[512];
        unsigned one = 1;
        if (WSAStartup(0x202, info))
            goto done;
        Word h = s->op == SC_ACCEPT ? accept(fd, 0, 0) : socket(s->family == 4 ? 2 : 23, s->udp ? 2 : 1, 0);
        if (h == UINT64_MAX || ioctlsocket(h, 0x8004667e, &one) ||
            (s->op == SC_OPEN && s->family == 6 && setsockopt(h, 41, 27, &one, 4))) {
            s->error = WSAGetLastError();
            if (h != UINT64_MAX)
                closesocket(h);
            WSACleanup();
            goto done;
        }
        void *k = q->load((const uint16_t *)u"kernel32.dll", 0, 2048);
        if (k) {
            int(__attribute__((ms_abi)) * noinherit)(Word, int, int) =
                (__typeof__(noinherit))q->symbol(k, "SetHandleInformation");
            if (noinherit)
                noinherit(h, 1, 0);
            q->unload(k);
        }
        s->handle = h;
        s->result = 0;
        s->error = 0;
        return;
    }
    case SC_CLOSE:
        closesocket(fd);
        WSACleanup();
        q->unload(ws);
        r = 0;
        break;
    case SC_BIND: {
        int one = 1;
        if (!setsockopt(fd, 65535, -5, &one, 4))
            r = bind(fd, s->sa, len);
        break;
    }
    case SC_LISTEN:
        r = listen(fd, s->n);
        break;
    case SC_CONNECT:
        r = connect(fd, s->sa, len);
        break;
    case SC_LOCAL:
        r = getsockname(fd, s->sa, &addrsize);
        break;
    case SC_PEER:
        r = getpeername(fd, s->sa, &addrsize);
        break;
    case SC_WAIT: {
        struct {
            Word fd;
            short events, revents;
        } p = {fd, s->writing ? 16 : 0x300, 0};
        r = WSAPoll(&p, 1, s->n);
        break;
    }
    case SC_ERROR: {
        int code = 0;
        addrsize = 4;
        r = getsockopt(fd, 65535, 0x1007, &code, &addrsize);
        if (!r && code) {
            s->error = code;
            goto done;
        }
        break;
    }
    case SC_SENDTO:
        r = sendto(fd, s->data, s->n, 0, s->sa, len);
        break;
    case SC_RECVFROM:
        r = recvfrom(fd, s->data, s->n, 0, s->sa, &addrsize);
        break;
    case SC_READ:
        r = recv(fd, s->data, s->n, 0);
        break;
    case SC_WRITE:
        r = send(fd, s->data, s->n, 0);
        break;
    }
    s->result = r;
    s->error = r < 0 ? WSAGetLastError() : 0;
done:
    q->unload(ws);
}

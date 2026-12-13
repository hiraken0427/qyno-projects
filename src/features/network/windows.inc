/* Win64 system DLLs are loaded from System32 only. */
#define WIN(ret, name, ...) ret(__attribute__((ms_abi)) * name)(__VA_ARGS__)
#define API(lib, ret, name, ...) WIN(ret, name, __VA_ARGS__) = (__typeof__(name))q->symbol(lib, #name)
static void win_address(NetRequest *q, U8 *sa)
{
    if (sa && sa[0] == 2)
        address(q, 4, sa + 4);
    if (sa && sa[0] == 23)
        address(q, 6, sa + 8);
}
typedef struct WinAddress {
    Word flags[3];
    void *canonical;
    U8 *sa;
    Word reserved[3];
    struct WinAddress *next;
} WinAddress;
static void win_names(NetRequest *q)
{
    q->status = UNAVAILABLE;
    void *ws = q->load((const uint16_t *)u"ws2_32.dll", 0, 2048);
    if (!ws)
        return;
    API(ws, int, WSAStartup, int, void *);
    API(ws, int, WSACleanup, void);
    API(ws, int, WSAGetLastError, void);
    U8 data[512];
    if (!WSAStartup || !WSACleanup || !WSAGetLastError || WSAStartup(0x202, data))
        goto end;
    if (q->op == NET_HOSTNAME) {
        API(ws, int, GetHostNameW, uint16_t *, int);
        API(ws, int, gethostname, char *, int);
        if (GetHostNameW) {
            uint16_t host[256] = {0};
            if (GetHostNameW(host, 256)) {
                q->status = OS_ERROR;
                q->os = WSAGetLastError();
            } else {
                q->status = 0;
                int n = 0;
                for (int i = 0; i < 256 && host[i]; i++) {
                    int c = host[i];
                    if (c >= 55296 && c <= 57343) {
                        if (c >= 56320 || i == 255 || host[i + 1] < 56320 || host[i + 1] > 57343) {
                            q->status = OS_ERROR;
                            break;
                        }
                        c = 65536 + (c - 55296) * 1024 + host[++i] - 56320;
                    }
                    if (n > 251) {
                        q->status = TOO_BIG;
                        break;
                    }
                    n += put_utf8((U8 *)q->name + n, c);
                }
            }
        } else if (gethostname) {
            if (gethostname(q->name, 256)) {
                q->status = OS_ERROR;
                q->os = WSAGetLastError();
            } else
                q->status = 0;
        }
    } else if (q->op == NET_RESOLVE) {
        API(ws, int, GetAddrInfoExW, uint16_t *, void *, int, void *, void *, WinAddress **, int *, void *,
            void *, void *);
        API(ws, void, FreeAddrInfoExW, WinAddress *);
        if (GetAddrInfoExW && FreeAddrInfoExW) {
            uint16_t host[256];
            for (int i = 0; i < 256; i++)
                host[i] = (U8)q->name[i];
            WinAddress *a = 0;
            int timeout[2] = {q->ms / 1000, q->ms % 1000 * 1000};
            int rc = GetAddrInfoExW(host, 0, 0, 0, 0, &a, timeout, 0, 0, 0);
            q->os = rc;
            q->status = !rc                          ? 0
                        : rc == 11001 || rc == 11004 ? NO_HOST
                        : rc == 10060 || rc == 1460  ? TIMEOUT
                                                     : DNS_FAILED;
            if (!rc)
                for (WinAddress *i = a; i; i = i->next)
                    win_address(q, i->sa);
            if (a)
                FreeAddrInfoExW(a);
        } else {
            API(ws, int, getaddrinfo, const char *, void *, void *, Word **);
            API(ws, void, freeaddrinfo, Word *);
            if (getaddrinfo && freeaddrinfo) {
                Word *a = 0;
                int rc = getaddrinfo(q->name, 0, 0, &a);
                q->os = rc;
                q->status = !rc ? 0 : rc == 11001 ? NO_HOST : DNS_FAILED;
                if (!rc)
                    for (Word *i = a; i; i = (Word *)i[5])
                        win_address(q, (U8 *)i[4]);
                if (a)
                    freeaddrinfo(a);
            }
        }
    } else {
        void *ip = q->load((const uint16_t *)u"iphlpapi.dll", 0, 2048);
        if (ip) {
            API(ip, int, GetAdaptersAddresses, int, int, void *, void *, unsigned *);
            if (GetAdaptersAddresses) {
                unsigned n = 16384;
                for (int tries = 0; tries < 4 && n <= 16777216; tries++) {
                    Word *list = alloc(q, n);
                    int rc = GetAdaptersAddresses(0, 14, 0, list, &n);
                    if (rc == 2)
                        rc = GetAdaptersAddresses(0, 0, 0, list, &n);
                    if (rc == 111)
                        continue;
                    q->os = rc;
                    q->status = !rc || rc == 232 ? 0 : OS_ERROR;
                    if (!rc)
                        for (Word *i = list; i; i = (Word *)i[1]) {
                            if ((unsigned)i[13] != 1 || (!q->loopback && (i[12] >> 32) == 24))
                                continue;
                            for (Word *j = (Word *)i[3]; j; j = (Word *)j[1])
                                win_address(q, (U8 *)j[2]);
                        }
                    break;
                }
            }
            q->unload(ip);
        }
    }
    /* Some Winsock providers do not expose the adapter database. Query
     * bindable local addresses on unconnected sockets in that case. */
    if (q->op == NET_ADDRESSES && q->status) {
        API(ws, Word, socket, int, int, int);
        API(ws, int, closesocket, Word);
        API(ws, int, WSAIoctl, Word, unsigned, void *, unsigned, void *, unsigned, unsigned *, void *,
            void *);
        if (socket && closesocket && WSAIoctl) {
            Word *items = alloc(q, 65536);
            for (int k = 1; k <= 2; k++) {
                if (q->family && q->family != (Word)k)
                    continue;
                Word fd = socket(k == 1 ? 2 : 23, 2, 17);
                if (fd == UINT64_MAX)
                    continue;
                unsigned got = 0;
                int rc = WSAIoctl(fd, 0x48000016, 0, 0, items, 65536, &got, 0, 0);
                closesocket(fd);
                if (rc || got < 8 || (unsigned)items[0] > (got - 8) / 16)
                    continue;
                q->status = q->os = 0;
                for (unsigned j = 0; j < (unsigned)items[0]; j++)
                    win_address(q, (U8 *)items[1 + 2 * j]);
            }
        }
    }
    WSACleanup();
end:
    q->unload(ws);
}
#undef API
#undef WIN

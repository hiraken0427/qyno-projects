#include <poll.h>
#include <sys/random.h>
static void linux_tls(SockIO *s) {
    pthread_once(&curl_once, curl_prepare);
    void *lib = curl_library;
    s->result = -1;
    s->error = ENOSYS;
    if (!lib)
        return;
#define SYM(name)                                                                                            \
    __typeof__(&curl_##name) name = dlsym(lib, "curl_" #name);                                               \
    if (!name)                                                                                               \
    return
    SYM(easy_init);
    SYM(easy_cleanup);
    SYM(easy_setopt);
    SYM(easy_perform);
    SYM(easy_getinfo);
    SYM(easy_send);
    SYM(easy_recv);
#undef SYM
    CURL *c = (CURL *)s->tls;
    if (s->op == SC_CLOSE) {
        easy_cleanup(c);
        s->result = 0;
        return;
    }
    if (s->op == SC_TLS) {
        c = easy_init();
        if (!c)
            return;
        int fd;
        CURLcode rc = CURLE_FAILED_INIT;
#define OPT(name, value)                                                                                     \
    if (easy_setopt(c, CURLOPT_##name, value))                                                               \
    goto failed
        OPT(URL, (const char *)s->data);
        OPT(CONNECT_ONLY, 1L);
        OPT(PROXY, "");
        OPT(NOSIGNAL, 1L);
        OPT(HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);
        OPT(TIMEOUT_MS, (long)s->n);
        OPT(SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
        OPT(SSL_VERIFYPEER, 1L);
        OPT(SSL_VERIFYHOST, 2L);
#undef OPT
        rc = easy_perform(c);
        if (rc || easy_getinfo(c, CURLINFO_ACTIVESOCKET, &fd) || fd < 0)
            goto failed;
        s->tls = (Word)c;
        s->handle = fd;
        s->result = 0;
        return;
    failed:
        easy_cleanup(c);
        s->error = rc;
        return;
    }
    size_t got = 0;
    CURLcode rc = s->op == SC_READ ? easy_recv(c, s->data, s->n, &got) : easy_send(c, s->data, s->n, &got);
    if (!rc)
        s->result = got;
    else
        s->error = rc == CURLE_AGAIN ? EAGAIN : ECONNRESET;
}
static void linux_socket(SockIO *s) {
    if (s->op == SC_TLS || (s->tls && (s->op == SC_CLOSE || s->op == SC_READ || s->op == SC_WRITE))) {
        linux_tls(s);
        return;
    }
    int fd = s->fd, flag = SOCK_NONBLOCK | SOCK_CLOEXEC;
    struct sockaddr *sa = (void *)s->sa;
    socklen_t size = sizeof(s->sa), len = s->family == 4 ? 16 : 28;
    int r = -1;
    switch (s->op) {
    case SC_RANDOM:
        r = getrandom(s->data, s->n, 0);
        break;
    case SC_TIME:
        s->handle = now_ms();
        return;
    case SC_OPEN:
        r = socket(s->family == 4 ? AF_INET : AF_INET6, flag | (s->udp ? SOCK_DGRAM : SOCK_STREAM), 0);
        if (r >= 0 && s->family == 6 && setsockopt(r, IPPROTO_IPV6, IPV6_V6ONLY, &(int){1}, sizeof(int))) {
            int err = errno;
            close(r);
            errno = err;
            r = -1;
        }
        s->handle = r;
        break;
    case SC_CLOSE:
        r = close(fd);
        break;
    case SC_BIND:
        r = bind(fd, sa, len);
        break;
    case SC_LISTEN:
        r = listen(fd, s->n);
        break;
    case SC_CONNECT:
        r = connect(fd, sa, len);
        break;
    case SC_ACCEPT:
        r = accept4(fd, NULL, NULL, flag);
        s->handle = r;
        break;
    case SC_LOCAL:
        r = getsockname(fd, sa, &size);
        break;
    case SC_PEER:
        r = getpeername(fd, sa, &size);
        break;
    case SC_WAIT:
        r = poll(&(struct pollfd){.fd = fd, .events = s->writing ? POLLOUT : POLLIN}, 1, s->n);
        break;
    case SC_ERROR: {
        int code = 0;
        size = sizeof(code);
        r = getsockopt(fd, SOL_SOCKET, SO_ERROR, &code, &size);
        if (!r && code) {
            errno = code;
            r = -1;
        }
        break;
    }
    case SC_SENDTO:
        r = sendto(fd, s->data, s->n, MSG_NOSIGNAL, sa, len);
        break;
    case SC_RECVFROM:
        r = recvfrom(fd, s->data, s->n, MSG_TRUNC, sa, &size);
        break;
    case SC_READ:
        r = recv(fd, s->data, s->n, 0);
        break;
    case SC_WRITE:
        r = send(fd, s->data, s->n, MSG_NOSIGNAL);
        break;
    }
    s->result = r;
    s->error = r < 0 ? errno : 0;
}

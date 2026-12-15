#include <poll.h>
static void linux_socket(SockIO *s) {
    int fd = s->fd, flag = SOCK_NONBLOCK | SOCK_CLOEXEC;
    struct sockaddr *sa = (void *)s->sa;
    socklen_t size = sizeof(s->sa), len = s->family == 4 ? 16 : 28;
    int r = -1;
    switch (s->op) {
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

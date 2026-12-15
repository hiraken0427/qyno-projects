#pragma once
enum SocketCall {
    SC_TIME,
    SC_OPEN,
    SC_CLOSE,
    SC_BIND,
    SC_LISTEN,
    SC_CONNECT,
    SC_ACCEPT,
    SC_LOCAL,
    SC_PEER,
    SC_WAIT,
    SC_ERROR,
    SC_READ,
    SC_WRITE,
    SC_SENDTO,
    SC_RECVFROM,
    SC_RANDOM,
    SC_TLS
};
typedef struct {
    int op, n, result, error, family, writing, udp;
    uint64_t fd, handle, tls;
    unsigned char *data;
    unsigned char sa[32];
} SockIO;

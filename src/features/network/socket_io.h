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
    SC_WRITE
};
typedef struct {
    int op, n, result, error, family, writing;
    uint64_t fd, handle;
    unsigned char *data;
    unsigned char sa[32];
} SockIO;

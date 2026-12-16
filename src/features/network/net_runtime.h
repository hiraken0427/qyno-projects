#pragma once
#include <stdint.h>
#include "socket_io.h"
typedef uint64_t Word;
typedef struct {
    Word n;
    unsigned char s[];
} Bytes;
typedef struct {
    Word n, capacity, shape;
    Word *v;
    Word refs;
} Vector;
typedef struct NetRequest NetRequest;
typedef void(__attribute__((ms_abi)) * WinProc)(void);
enum NetOp {
#define NET_API(id, ns, name) NET_##id,
#include "network_api.def"
#undef NET_API
};
#define NET_PLOT_FILE 0x504c4f54
enum NetStatus {
    NET_OK,
    BAD_ARG,
    NO_HOST,
    DNS_FAILED,
    TIMEOUT,
    REFUSED,
    UNREACHABLE,
    LOST,
    TLS_FAILURE,
    BAD_CERT,
    BAD_URL,
    BAD_HEADER,
    BAD_REPLY,
    LOOP,
    DENIED,
    TOO_BIG,
    UNAVAILABLE,
    OS_ERROR, ADDRESS_USED, ADDRESS_MISSING, CLOSED, EARLY_EOF, RESOURCE_LIMIT, DATAGRAM_LIMIT, PROTOCOL
};
struct NetRequest {
    void *(*allocate)(NetRequest *, Word);
    Word saved[4];
    Word abi, op, mask, jp, arg[16], shape, result, domain, status, os;
    Bytes *message, *host;
    void (*linux_call)(NetRequest *);
    void *(__attribute__((ms_abi)) * load)(const uint16_t *, void *, int);
    WinProc(__attribute__((ms_abi)) * symbol)(void *, const char *);
    void *(__attribute__((ms_abi)) * unload)(void *);
    void (*address)(NetRequest *, int, const unsigned char *);
    char name[256];
    Word family, loopback, ms;
    SockIO *socket_io;
    void *transfer;
    const char *agent;
    Word method;
    const void *schema;
    void (*wide)(void *);
    void *job, *runtime;
    Word phase,cancel,done,thread,platform;
    void *(*library)(const char*,int);
    void *(*lookup)(void*,const char*);
    int (*unload_so)(void*);
    Word *owners;
    Word due_ms, budget, cooperative, suspended, progress, scan;
    Bytes *outgoing;
    void (*dispatch)(NetRequest *);
    void *(*start)(void *);
    void *(*reserve)(Word,Word);
    void (*release)(void *);
};
static inline int net_cancelled(NetRequest *q){
    return __atomic_load_n(&q->cancel,__ATOMIC_ACQUIRE)!=0;
}
typedef struct Transfer Transfer;
struct Transfer {
    NetRequest *q;
    const char *method, *url, *target, *host, *agent;
    Word port, secure, limit, deadline, follow, code, discard;
    Bytes *send;
    char **headers;
    int count;
    unsigned char *received;
    Word size, capacity;
    char *raw;
    Word raw_len;
    int (*inspect)(Transfer *);
    void (*release)(Transfer *);
    int checked;
    Word expected;
    const unsigned char *location;
    int location_size;
    void *file;
    char *absolute;
    Word upload_limit, upload_size, sent;
};

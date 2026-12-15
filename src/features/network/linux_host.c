/* Linux-only launcher. The last load segment is replaced by the generated image. */
#define _GNU_SOURCE
#include "net_runtime.h"
#include <arpa/inet.h>
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

__asm__(".section .qyimage,\"ax\",@progbits\n.balign 4096\n.fill 4096,1,0\n.previous");
int main(int argc, char **argv)
{
    Word *stack = __builtin_alloca((argc + 3) * sizeof(Word));
    stack[0] = argc;
    memcpy(stack + 1, argv, (argc + 1) * sizeof(Word));
    __asm__ volatile("mov %0, %%rsp; mov $0x8000000, %%rax; jmp *%%rax" ::"r"(stack) : "memory", "rax");
    __builtin_unreachable();
}

static void address(NetRequest *q, struct sockaddr *s)
{
    if (!s)
        return;
    if (s->sa_family == AF_INET)
        q->address(q, 4, (unsigned char *)&((struct sockaddr_in *)s)->sin_addr);
    if (s->sa_family == AF_INET6)
        q->address(q, 6, (unsigned char *)&((struct sockaddr_in6 *)s)->sin6_addr);
}

/* A timed-out worker owns its copied hostname and never touches the VM. */
typedef struct {
    char host[256];
    struct addrinfo hints, *result;
    int code;
    unsigned refs;
} Lookup;
static unsigned active;
static void release(Lookup *j)
{
    if (!__atomic_sub_fetch(&j->refs, 1, __ATOMIC_ACQ_REL)) {
        if (j->result)
            freeaddrinfo(j->result);
        free(j);
    }
}
static void *lookup(void *p)
{
    Lookup *j = p;
    j->code = getaddrinfo(j->host, NULL, &j->hints, &j->result);
    release(j);
    __atomic_sub_fetch(&active, 1, __ATOMIC_RELAXED);
    return NULL;
}
static void resolve(NetRequest *q)
{
    struct timespec end;
    clock_gettime(CLOCK_MONOTONIC, &end);
    end.tv_nsec += (long)q->ms * 1000000;
    end.tv_sec += end.tv_nsec / 1000000000;
    end.tv_nsec %= 1000000000;
    Lookup *j = calloc(1, sizeof(*j));
    if (!j) {
        q->status = OS_ERROR;
        return;
    }
    memcpy(j->host, q->name, sizeof(j->host));
    j->refs = 2;
    j->hints.ai_family = q->family == 1 ? AF_INET : q->family == 2 ? AF_INET6 : AF_UNSPEC;
    j->hints.ai_socktype = SOCK_STREAM;
    pthread_t worker;
    if (__atomic_add_fetch(&active, 1, __ATOMIC_RELAXED) > 8 || pthread_create(&worker, NULL, lookup, j)) {
        __atomic_sub_fetch(&active, 1, __ATOMIC_RELAXED);
        free(j);
        q->status = UNAVAILABLE;
        return;
    }
    int rc = pthread_clockjoin_np(worker, NULL, CLOCK_MONOTONIC, &end);
    if (rc) {
        pthread_detach(worker);
        q->status = rc == ETIMEDOUT ? TIMEOUT : OS_ERROR;
        q->os = rc;
    } else if (j->code) {
        q->os = j->code;
        q->status = j->code == EAI_NONAME || j->code == EAI_ADDRFAMILY ? NO_HOST : DNS_FAILED;
    } else
        for (struct addrinfo *a = j->result; a; a = a->ai_next)
            address(q, a->ai_addr);
    release(j);
}
#include "linux_http.inc"
#include "linux_socket.inc"
void linux_call(NetRequest *q)
{
    if (q->abi != 2) {
        q->status = UNAVAILABLE;
        return;
    }
    if(q->platform==3){
        Transfer*t=q->transfer;
        LocalFile f={.dir=-1,.fd=-1};
        t->file=&f;
        if(prepare_local(t,&f)){
            if(q->op==NET_UPLOAD){
                Bytes *b=q->allocate(q,t->upload_size+9);
                b->n=t->upload_size;
                while(t->sent<b->n&&!q->status)send_file((char*)b->s+t->sent,1,b->n-t->sent,t);
                b->s[b->n]=0;
                t->send=b;
            }else if(start_download(t)&&save_chunk(t,(char*)t->send->s,t->send->n))
                t->size=t->send->n;
        }
        finish_local(t,&f);return;
    }
    if(q->method>=100){q->library=dlopen;q->lookup=dlsym;q->unload_so=dlclose;return;}
    if(q->platform){
        if(q->platform==1){
            q->reserve=calloc;q->release=free;
            q->platform=0; int rc=pthread_create(&q->thread,NULL,q->start,q); if(rc)q->os=rc;return;
        }else pthread_join(q->thread,NULL);
        q->platform=0;
        return;
    }
    if(q->socket_io){ linux_socket(q->socket_io); return; }
    if (q->transfer) {
        linux_http(q->transfer);
        return;
    }
    if (q->op == NET_RESOLVE) {
        resolve(q);
        return;
    }
    if (q->op == NET_HOSTNAME) {
        if (gethostname(q->name, sizeof(q->name))) {
            q->os = errno;
            q->status = OS_ERROR;
        }
        return;
    }
    struct ifaddrs *list = NULL;
    if (getifaddrs(&list)) {
        q->os = errno;
        q->status = OS_ERROR;
        return;
    }
    for (struct ifaddrs *i = list; i; i = i->ifa_next)
        if ((i->ifa_flags & IFF_UP) && (q->loopback || !(i->ifa_flags & IFF_LOOPBACK)))
            address(q, i->ifa_addr);
    freeifaddrs(list);
}

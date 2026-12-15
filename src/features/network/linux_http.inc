#include <curl/curl.h>
#include <dlfcn.h>
#include <time.h>
static Word now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (Word)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
#include "linux_file.inc"
static size_t header_cb(char *s, size_t a, size_t b, void *data)
{
    Transfer *t = data;
    size_t n = a * b;
    if (n >= 5 && !memcmp(s, "HTTP/", 5)) {
        t->raw_len = 0;
        t->checked = 0;
        t->location = NULL;
        const char *p = memchr(s, ' ', n);
        if (!p || s + n - p < 4) {
            t->q->status = BAD_REPLY;
            return 0;
        }
        t->code = (p[1] - '0') * 100 + (p[2] - '0') * 10 + p[3] - '0';
        return n;
    }
    if (t->checked)
        return n;
    if (n > 65536 - t->raw_len) {
        t->q->status = TOO_BIG;
        return 0;
    }
    memcpy(t->raw + t->raw_len, s, n);
    t->raw_len += n;
    if (n == 2 && s[0] == '\r' && (t->code >= 200 || t->code == 101)) {
        if (!t->inspect(t))
            return 0;
        if (t->q->op == NET_DOWNLOAD && t->code == 200 && !start_download(t))
            return 0;
        t->checked = 1;
    }
    return n;
}
static size_t body_cb(char *s, size_t a, size_t b, void *data)
{
    Transfer *t = data;
    size_t n = a * b;
    if (!t->checked) {
        t->q->status = BAD_REPLY;
        return 0;
    }
    if (t->discard)
        return n;
    if (n > t->limit - t->size) {
        t->q->status = TOO_BIG;
        return 0;
    }
    if (t->q->op == NET_DOWNLOAD) {
        if (!save_chunk(t, s, n))
            return 0;
        t->size += n;
        return n;
    }
    if (t->size + n > t->capacity) {
        size_t cap = t->capacity ? 2 * t->capacity : 16384;
        if (cap < t->size + n)
            cap = t->size + n;
        if (cap > t->limit)
            cap = t->limit;
        void *p = realloc(t->received, cap);
        if (!p) {
            t->q->status = OS_ERROR;
            return 0;
        }
        t->received = p;
        t->capacity = cap;
    }
    if (n)
        memcpy(t->received + t->size, s, n);
    t->size += n;
    return n;
}
static void release_body(Transfer *t) { free(t->received); }
static int net_error(CURLcode code, long os)
{
    switch (code) {
    case CURLE_COULDNT_RESOLVE_HOST:
        return NO_HOST;
    case CURLE_OPERATION_TIMEDOUT:
        return TIMEOUT;
    case CURLE_COULDNT_CONNECT:
        return os == ECONNREFUSED                        ? REFUSED
               : os == ENETUNREACH || os == EHOSTUNREACH ? UNREACHABLE
                                                         : OS_ERROR;
    case CURLE_SSL_CONNECT_ERROR:
        return TLS_FAILURE;
    case CURLE_SSL_CACERT_BADFILE:
    case CURLE_PEER_FAILED_VERIFICATION:
        return BAD_CERT;
    case CURLE_PARTIAL_FILE:
    case CURLE_SEND_ERROR:
    case CURLE_RECV_ERROR:
    case CURLE_GOT_NOTHING:
        return LOST;
    case CURLE_FILESIZE_EXCEEDED:
        return TOO_BIG;
    case CURLE_URL_MALFORMAT:
        return BAD_URL;
    case CURLE_UNSUPPORTED_PROTOCOL:
    case CURLE_WEIRD_SERVER_REPLY:
    case CURLE_BAD_CONTENT_ENCODING:
        return BAD_REPLY;
    default:
        return OS_ERROR;
    }
}
static pthread_once_t curl_once=PTHREAD_ONCE_INIT;
static void *curl_library;
static void curl_prepare(void){
    void *lib=dlopen("libcurl.so.4", RTLD_NOW|RTLD_LOCAL);
    if(!lib)return;
    __typeof__(&curl_global_init) init=dlsym(lib,"curl_global_init");
    __typeof__(&curl_version_info) version=dlsym(lib,"curl_version_info");
    if(!init||!version||init(CURL_GLOBAL_DEFAULT))return;
    curl_version_info_data *v=version(CURLVERSION_FIRST);
    if(v && (v->features&CURL_VERSION_ASYNCHDNS) && (v->features&CURL_VERSION_SSL))curl_library=lib;
}
static int cancelled_cb(void *ctx,curl_off_t a,curl_off_t b,curl_off_t c,curl_off_t d){
    (void)a;(void)b;(void)c;(void)d;return net_cancelled(ctx);
}
static void perform_http(Transfer *t)
{
    NetRequest *q = t->q;
    t->release = release_body;
    if (!t->deadline)
        t->deadline = now_ms() + q->ms;
    pthread_once(&curl_once,curl_prepare);
    void *lib=curl_library;

    q->status = UNAVAILABLE;
    if (!lib)
        return;
#define CURL_API(name)                                                                                       \
    __typeof__(&curl_##name) name = dlsym(lib, "curl_" #name);                                               \
    if (!name)                                                                                               \
    return
    CURL_API(easy_init);
    CURL_API(easy_cleanup);
    CURL_API(easy_setopt);
    CURL_API(easy_perform);
    CURL_API(easy_getinfo);
    CURL_API(slist_append);
    CURL_API(slist_free_all);
#undef CURL_API
    CURL *c = easy_init();
    if (!c)
        return;
    struct curl_slist *headers = NULL;
    for (int i = 0; i <= t->count; i++) {
        struct curl_slist *next = slist_append(headers, i == t->count ? "Expect:" : t->headers[i]);
        if (!next)
            goto end;
        headers = next;
    }
#define SET(k, v)                                                                                            \
    if (easy_setopt(c, CURLOPT_##k, v) != CURLE_OK)                                                          \
    goto end
    SET(URL, t->url);
    SET(XFERINFOFUNCTION,cancelled_cb);
    SET(XFERINFODATA,q);
    SET(NOPROGRESS,0L);
    SET(HTTP_VERSION, (long)CURL_HTTP_VERSION_1_1);
    SET(PATH_AS_IS, 1L);
    SET(NOSIGNAL, 1L);
    SET(PROXY, "");
    SET(FOLLOWLOCATION, 0L);
    SET(SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
    SET(SSL_VERIFYPEER, 1L);
    SET(SSL_VERIFYHOST, 2L);
    SET(USERAGENT, t->agent);
    SET(HTTPHEADER, headers);
    SET(WRITEFUNCTION, body_cb);
    SET(WRITEDATA, t);
    SET(HEADERFUNCTION, header_cb);
    SET(HEADERDATA, t);
    if (q->op == NET_HEAD) {
        SET(NOBODY, 1L);
    }
    if (q->op == NET_UPLOAD) {
        SET(UPLOAD, 1L);
        SET(INFILESIZE_LARGE, (curl_off_t)t->upload_size);
        SET(READFUNCTION, send_file);
        SET(READDATA, t);
    }
    if (t->send) {
        SET(POSTFIELDS, (char *)t->send->s);
        SET(POSTFIELDSIZE_LARGE, (curl_off_t)t->send->n);
    }
    SET(CUSTOMREQUEST, t->method);
    Word now = now_ms();
    if (now >= t->deadline) {
        q->status = TIMEOUT;
        goto end;
    }
    SET(TIMEOUT_MS, (long)(t->deadline - now));
#undef SET
    q->status = 0;
    CURLcode rc = easy_perform(c);
    if (rc && !q->status) {
        long os = 0;
        easy_getinfo(c, CURLINFO_OS_ERRNO, &os);
        q->os = os ? os : (long)rc;
        q->status = net_error(rc, os);
    }
    if (!q->status && !t->checked)
        q->status = BAD_REPLY;
end:
    slist_free_all(headers);
    easy_cleanup(c);
}

static void linux_http(Transfer *t)
{
    LocalFile f = {.dir = -1, .fd = -1};
    t->file = &f;
    if ((t->q->op != NET_DOWNLOAD && t->q->op != NET_UPLOAD) || prepare_local(t, &f))
        perform_http(t);
    finish_local(t, &f);
}

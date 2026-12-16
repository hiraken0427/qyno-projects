/* Only GitHub's fixed release endpoints and HTTPS asset redirects. */
static int allowed_url(const char *s)
{
    const char *hosts[] = {"github.com", "release-assets.githubusercontent.com",
                           "objects.githubusercontent.com"};
    if (strncmp(s, "https://", 8) || strpbrk(s, "\\\r\n\t #"))
        return 0;
    s += 8;
    for (size_t i = 0; i < 3; i++) {
        size_t n = strlen(hosts[i]);
        if (!strncmp(s, hosts[i], n) && (s[n] == '/' || !strncmp(s + n, ":443/", 5)))
            return 1;
    }
    return 0;
}
typedef struct {
    unsigned char *data;
    size_t size, cap;
    int excess, prefix;
} Download;
#ifdef _WIN32
#include <winhttp.h>
static int fetch_one(const char *url, char *location, Download *d, unsigned timeout)
{
    WCHAR w[8192], host[256], redirect[8192];
    URL_COMPONENTS parts = {0};
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.dwUrlPathLength = (DWORD)-1;
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, url, -1, w, 8192) ||
        !WinHttpCrackUrl(w, 0, 0, &parts) || parts.nPort != 443 || parts.nScheme != INTERNET_SCHEME_HTTPS)
        return 2;
    int rc = 2;
    HINTERNET session = WinHttpOpen(L"QYC updater", WINHTTP_ACCESS_TYPE_NO_PROXY, NULL, NULL, 0), c = NULL,
              h = NULL;
    DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2,
          off = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!session || !WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof(tls)) ||
        !WinHttpSetTimeouts(session, timeout, timeout, timeout, timeout))
        goto end;
    c = WinHttpConnect(session, host, 443, 0);
    if (!c)
        goto end;
    h = WinHttpOpenRequest(c, L"GET", parts.lpszUrlPath, NULL, NULL, NULL,
                           WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE);
    if (!h || !WinHttpSetOption(h, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof(off)) ||
        !WinHttpSendRequest(h, d->prefix ? L"Range: bytes=0-65791\r\nAccept-Encoding: identity\r\n" : L"Accept-Encoding: identity\r\n", -1, NULL, 0, 0, 0) ||
        !WinHttpReceiveResponse(h, NULL))
        goto end;
    DWORD status, n = sizeof(status);
    if (!WinHttpQueryHeaders(h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &n,
                             NULL))
        goto end;
    if (status == 200 || (d->prefix && status == 206)) {
        BYTE block[65536];
        DWORD got;
        for (;;) {
            if (!WinHttpReadData(h, block, sizeof(block), &got))
                goto end;
            if (!got)
                break;
            if (got > d->cap - d->size) {
                if(d->prefix){memcpy(d->data+d->size,block,d->cap-d->size);d->size=d->cap;break;}
                rc = 3;
                goto end;
            }
            memcpy(d->data + d->size, block, got);
            d->size += got;
        }
        rc = 0;
    } else if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
        n = sizeof(redirect);
        if (WinHttpQueryHeaders(h, WINHTTP_QUERY_LOCATION, NULL, redirect, &n, NULL) &&
            WideCharToMultiByte(CP_UTF8, 0, redirect, -1, location, 8192, NULL, NULL))
            rc = 1;
    }
end:
    if (h)
        WinHttpCloseHandle(h);
    if (c)
        WinHttpCloseHandle(c);
    if (session)
        WinHttpCloseHandle(session);
    return rc;
}
#else
#include <curl/curl.h>
static size_t receive_bytes(char *s, size_t a, size_t b, void *ctx)
{
    Download *d = ctx;
    size_t n = a * b;
    if (d->excess || n > d->cap - d->size) {
        if(d->prefix){memcpy(d->data+d->size,s,d->cap-d->size);d->size=d->cap;return 0;}
        d->excess = 1;
        if (d->size + n > 65536)
            return 0;
        d->size += n;
    } else {
        memcpy(d->data + d->size, s, n);
        d->size += n;
    }
    return n;
}
static int fetch_one(const char *url, char *location, Download *d, unsigned timeout)
{
    CURL *h = curl_easy_init();
    if (!h)
        return 2;
    int rc = 2;
#define SET(k, v)                                                                                            \
    if (curl_easy_setopt(h, CURLOPT_##k, v))                                                                 \
    goto end
    if(d->prefix)SET(RANGE,"0-65791");
    SET(URL, url);
    SET(FOLLOWLOCATION, 0L);
    SET(PROXY, "");
    SET(NOSIGNAL, 1L);
    SET(TIMEOUT_MS, (long)timeout);
    SET(USERAGENT, "QYC updater");
    SET(SSL_VERIFYPEER, 1L);
    SET(SSL_VERIFYHOST, 2L);
    SET(SSLVERSION, (long)CURL_SSLVERSION_TLSv1_2);
    SET(WRITEFUNCTION, receive_bytes);
    SET(WRITEDATA, d);
#undef SET
    long code = 0;
    char *next = NULL;
    CURLcode result=curl_easy_perform(h);
    if ((result&&!(result==CURLE_WRITE_ERROR&&d->prefix&&d->size==d->cap)) || curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code)) {
        if (d->excess)
            rc = 3;
        goto end;
    }
    if (code == 200 || (d->prefix&&code==206))
        rc = d->excess ? 3 : 0;
    else if ((code == 301 || code == 302 || code == 303 || code == 307 || code == 308) &&
             !curl_easy_getinfo(h, CURLINFO_REDIRECT_URL, &next) && next && strlen(next) < 8192) {
        strcpy(location, next);
        rc = 1;
    }
end:
    curl_easy_cleanup(h);
    return rc;
}
#endif
#define ZIP_PREFIX 65792
static int download(const char *channel, const char *asset, unsigned char *dst, size_t cap, size_t *len)
{
    char url[8192], next[8192];
    int n = snprintf(url, sizeof(url), "https://github.com/" RELEASE_REPO "/releases/%s/%s", channel, asset);
    if (n < 0 || (size_t)n >= sizeof(url))
        return 2;
    uint64_t deadline = ticks() + (cap <= 65536 ? 30000 : 300000);
    for (int i = 0; i <= 5; i++) {
        uint64_t now = ticks();
        if (now >= deadline || !allowed_url(url))
            return 2;
        Download d = {dst, 0, cap, 0,cap==ZIP_PREFIX&&strstr(asset,".zip")!=NULL};
        int rc = fetch_one(url, next, &d, (unsigned)(deadline - now));
        if (ticks() >= deadline)
            return 2;
        if (!rc) {
            *len = d.size;
            return 0;
        }
        if (rc != 1)
            return rc;
        strcpy(url, next);
    }
    return 2;
}

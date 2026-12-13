/* Strict JSON subset for signed release manifests. No paths or URLs are read
 * from the document. Field order and whitespace do not affect validation. */
typedef struct {
    char version[64], tag[66], commit[41], hash[65];
    int parts[4], dev;
    int64_t sequence, size, issued, expires;
} Release;
typedef struct {
    const unsigned char *p, *end;
} Reader;
static int white(int c) { return c == 32 || c == 9 || c == 10 || c == 13; }
static int json_accept(Reader *r, int ch)
{
    while (r->p < r->end && white(*r->p))
        r->p++;
    if (r->p == r->end || *r->p != ch)
        return 0;
    r->p++;
    return 1;
}
static int string(Reader *r, char *s, size_t cap)
{
    if (!json_accept(r, '"'))
        return 0;
    while (r->p < r->end && *r->p != '"') {
        int c = *r->p++;
        if (c < 32 || c > 126 || c == '\\' || cap-- <= 1)
            return 0;
        *s++ = (char)c;
    }
    *s = 0;
    return json_accept(r, '"');
}
static int number(Reader *r, int64_t *out)
{
    int64_t x = 0;
    while (r->p < r->end && white(*r->p))
        r->p++;
    if (r->p == r->end || *r->p < '1' || *r->p > '9')
        return 0;
    while (r->p < r->end && *r->p >= '0' && *r->p <= '9') {
        int d = *r->p++ - '0';
        if (x > (INT64_MAX - d) / 10)
            return 0;
        x = x * 10 + d;
    }
    *out = x;
    return 1;
}
static int hexstr(const char *s, size_t n) { return strlen(s) == n && strspn(s, "0123456789abcdef") == n; }
static int version_parts(const char *s, int parts[4], int dev)
{
    parts[3] = INT_MAX;
    for (int i = 0; i < 3 + dev; i++) {
        int x = 0;
        if (*s < '0' || *s > '9' || (*s == '0' && s[1] >= '0' && s[1] <= '9'))
            return 0;
        while (*s >= '0' && *s <= '9') {
            int d = *s++ - '0';
            if (x > (INT_MAX - d) / 10)
                return 0;
            x = x * 10 + d;
        }
        parts[i] = x;
        if (i < 2 && *s++ != '.')
            return 0;
        if (i == 2 && dev) {
            if (strncmp(s, "-dev.", 5))
                return 0;
            s += 5;
        }
    }
    return !*s;
}
static int compare_release(const Release *a, const Release *b)
{
    for (int i = 0; i < 3; i++)
        if (a->parts[i] != b->parts[i])
            return a->parts[i] > b->parts[i] ? 1 : -1;
    if (a->dev != b->dev)
        return b->dev - a->dev;
    return a->parts[3] - b->parts[3];
}
static int utc(const char *s, int64_t *out)
{
    if (strlen(s) != 20)
        return 0;
    const char *form = "####-##-##T##:##:##Z";
    for (int i = 0; i < 20; i++)
        if (form[i] == '#' ? s[i] < '0' || s[i] > '9' : s[i] != form[i])
            return 0;
    int y, m, d, h, min, sec;
    if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2dZ", &y, &m, &d, &h, &min, &sec) != 6 || y < 1970 || y > 3000)
        return 0;
    struct tm tm = {0};
    tm.tm_year = y - 1900;
    tm.tm_mon = m - 1;
    tm.tm_mday = d;
    tm.tm_hour = h;
    tm.tm_min = min;
    tm.tm_sec = sec;
#ifdef _WIN32
    time_t t = _mkgmtime(&tm);
#else
    time_t t = timegm(&tm);
#endif
    char check[32];
    if (t < 0 || !strftime(check, sizeof(check), "%Y-%m-%dT%H:%M:%SZ", gmtime(&t)) || strcmp(s, check))
        return 0;
    *out = t;
    return 1;
}
static int key(Reader *r, unsigned *mask, const char *const names[], int n)
{
    char k[32];
    if ((*mask && !json_accept(r, ',')) || !string(r, k, sizeof(k)) || !json_accept(r, ':'))
        return -1;
    for (int i = 0; i < n; i++)
        if (!strcmp(names[i], k) && !(*mask & (1u << i))) {
            *mask |= 1u << i;
            return i;
        }
    return -1;
}
static int targets(Reader *r, Release *out)
{
    const char *names[] = {"linux-x64", "windows-x64"}, *fields[] = {"asset", "size", "sha256"};
    unsigned mask = 0;
    if (!json_accept(r, '{'))
        return 0;
    for (int i = 0; i < 2; i++) {
        int target = key(r, &mask, names, 2);
        if (target < 0 || !json_accept(r, '{'))
            return 0;
        char asset[64], hash[65];
        int64_t size = 0;
        unsigned seen = 0;
        for (int k = 0; k < 3; k++) {
            switch (key(r, &seen, fields, 3)) {
            case 0:
                if (!string(r, asset, sizeof(asset)) ||
                    strcmp(asset, target ? "qyc-windows-x64.exe" : "qyc-linux-x64"))
                    return 0;
                break;
            case 1:
                if (!number(r, &size) || size > MAX_PACKAGE)
                    return 0;
                break;
            case 2:
                if (!string(r, hash, sizeof(hash)) || !hexstr(hash, 64))
                    return 0;
                break;
            default:
                return 0;
            }
        }
        if (!json_accept(r, '}'))
            return 0;
        if (target == WINDOWS_BUILD) {
            out->size = size;
            strcpy(out->hash, hash);
        }
    }
    return json_accept(r, '}');
}
static int verify_release(const unsigned char *data, size_t n, const unsigned char sig[64], int dev,
                          int fresh, Release *out)
{
    if (!n || n > 65536)
        return 0;
    unsigned char pub[32];
    const char *pk = dev ? DEV_PUBLIC_KEY : STABLE_PUBLIC_KEY;
    if (!hexstr(pk, 64) || sodium_hex2bin(pub, 32, pk, 64, NULL, NULL, NULL) ||
        crypto_sign_verify_detached(sig, data, n, pub))
        return 0;
    Reader input = {data, data + n}, *r = &input;
    unsigned seen = 0;
    const char *names[] = {"schema", "channel", "version", "sequence", "tag",
                           "commit", "issued",  "expires", "targets"};
    memset(out, 0, sizeof(*out));
    out->dev = dev;
    if (!json_accept(r, '{'))
        return 0;
    for (int i = 0; i < 9; i++) {
        int64_t val;
        char s[32];
        switch (key(r, &seen, names, 9)) {
        case 0:
            if (!number(r, &val) || val != 1)
                return 0;
            break;
        case 1:
            if (!string(r, s, sizeof(s)) || strcmp(s, dev ? "dev" : "stable"))
                return 0;
            break;
        case 2:
            if (!string(r, out->version, sizeof(out->version)) ||
                !version_parts(out->version, out->parts, dev))
                return 0;
            break;
        case 3:
            if (!number(r, &out->sequence))
                return 0;
            break;
        case 4:
            if (!string(r, out->tag, sizeof(out->tag)))
                return 0;
            break;
        case 5:
            if (!string(r, out->commit, sizeof(out->commit)) || !hexstr(out->commit, 40))
                return 0;
            break;
        case 6:
            if (!string(r, s, sizeof(s)) || !utc(s, &out->issued))
                return 0;
            break;
        case 7:
            if (!string(r, s, sizeof(s)) || !utc(s, &out->expires))
                return 0;
            break;
        case 8:
            if (!targets(r, out))
                return 0;
            break;
        default:
            return 0;
        }
    }
    if (!json_accept(r, '}') || out->tag[0] != 'v' || strcmp(out->tag + 1, out->version))
        return 0;
    while (r->p < r->end && white(*r->p))
        r->p++;
    int64_t now = time(NULL);
    return r->p == r->end && out->expires > out->issued && out->expires - out->issued <= 90 * 86400 &&
           (!fresh || (out->issued <= now + 300 && out->expires > now));
}

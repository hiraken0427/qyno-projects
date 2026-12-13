/* Strict Unicode and RFC 4648. Byte arrays are vectors of 64-bit slots. */
static int utf8(const U8 *s, Word n, Word *i)
{
    if (*i >= n)
        return -1;
    int c = s[(*i)++];
    if (c < 128)
        return c;
    if (c < 194 || c > 244)
        return -1;
    int count = c < 224 ? 1 : c < 240 ? 2 : 3;
    c &= 127 >> (count + 1);
    for (int k = 0; k < count; k++) {
        if (*i == n || (s[*i] & 192) != 128)
            return -1;
        c = c * 64 + (s[(*i)++] & 63);
    }
    if ((count == 2 && c < 2048) || (count == 3 && c < 65536) || (c >= 55296 && c <= 57343) || c > 1114111)
        return -1;
    return c;
}
static int valid_utf8(const U8 *s, Word n)
{
    for (Word i = 0; i < n;)
        if (utf8(s, n, &i) < 0)
            return 0;
    return 1;
}
static int put_utf8(U8 *p, int c)
{
    if (c < 128) {
        *p = c;
        return 1;
    }
    int n = c < 2048 ? 2 : c < 65536 ? 3 : 4;
    for (int j = n - 1; j > 0; j--) {
        p[j] = 128 + (c & 63);
        c >>= 6;
    }
    *p = (n == 2 ? 192 : n == 3 ? 224 : 240) + c;
    return n;
}
static int match(const U8 *s, Word n, const char *name)
{
    if (length(name) != n)
        return 0;
    for (Word i = 0; i < n; i++)
        if (lower(s[i]) != lower(name[i]))
            return 0;
    return 1;
}
static void position_error(NetRequest *q, Word domain, Word code, Word at)
{
    q->domain = domain;
    q->status = code;
    const char *msg = q->jp ? "不正なデータ、バイト位置 " : "Invalid data at byte ";
    char s[96];
    int n = length(msg);
    copy(s, msg, n);
    n += decimal(s + n, at);
    q->message = bytes(q, s, n);
}
static Bytes *packed(NetRequest *q, Vector *a)
{
    Bytes *b = buffer(q, a->n);
    for (Word i = 0; i < a->n; i++)
        b->s[i] = a->v[i];
    b->s[b->n = a->n] = 0;
    return b;
}
static Vector *unpack(NetRequest *q, const U8 *s, Word n)
{
    Vector *a = vector(q, n, q->shape);
    for (Word i = 0; i < n; i++)
        a->v[i] = s[i];
    return a;
}
static int b64(int c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (digit(c))
        return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}
static void codec(NetRequest *q)
{
    q->domain = 0;
    int input_array = q->op == NET_DECODE || q->op == NET_B64_ENCODE;
    Bytes *b = input_array ? packed(q, (Vector *)q->arg[0]) : (Bytes *)q->arg[0];
    Word i = 0, n = b->n, at = 0;
    U8 *s = b->s;
    Word cap = n * 2 + 4;
    if (q->op == NET_B64_ENCODE)
        cap = ((n + 2) / 3) * 4;
    if (q->op == NET_B64_DECODE)
        cap = n / 4 * 3;
    if (cap > 2147483647) {
        q->status = 13;
        q->message = str(q, q->jp ? "出力が大きすぎます" : "Output too large");
        return;
    }
    Bytes *out = buffer(q, cap);
    U8 *p = out->s;
    if (q->op == NET_B64_ENCODE) {
        const char *abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (; i < n; i += 3) {
            unsigned x = s[i] << 16;
            if (i + 1 < n)
                x |= s[i + 1] << 8;
            if (i + 2 < n)
                x |= s[i + 2];
            *p++ = abc[x >> 18];
            *p++ = abc[x >> 12 & 63];
            *p++ = i + 1 < n ? abc[x >> 6 & 63] : '=';
            *p++ = i + 2 < n ? abc[x & 63] : '=';
        }
    } else if (q->op == NET_B64_DECODE) {
        if (n % 4) {
            at = n;
            goto invalid;
        }
        for (; i < n; i += 4) {
            int a = b64(s[i]), b2 = b64(s[i + 1]), c = b64(s[i + 2]), d = b64(s[i + 3]);
            if (a < 0 || b2 < 0) {
                at = i + (a >= 0);
                goto invalid;
            }
            *p++ = (a << 2) | (b2 >> 4);
            if (c < 0) {
                at = i + 2;
                if (i + 4 != n || s[i + 2] != '=' || s[i + 3] != '=')
                    goto invalid;
                if (b2 & 15) {
                    at--;
                    goto invalid;
                }
                break;
            }
            *p++ = (b2 << 4) | (c >> 2);
            if (d < 0) {
                at = i + 3;
                if (i + 4 != n || s[i + 3] != '=')
                    goto invalid;
                if (c & 3) {
                    at--;
                    goto invalid;
                }
                break;
            }
            *p++ = (c << 6) | d;
        }
    } else {
        Bytes *enc = (Bytes *)q->arg[1];
        int bom = q->arg[2];
#define ENC(name) match(enc->s, enc->n, name)
        int mode = !enc || ENC("utf-8") || ENC("utf8") ? 0
                   : ENC("utf-16le") || ENC("utf16le") ? 1
                   : ENC("utf-16be") || ENC("utf16be") ? 2
                   : ENC("ascii")                      ? 3
                                                       : -1;
#undef ENC
        if (mode < 0 || (mode == 3 && bom))
            goto invalid;
        int wide = mode == 1 || mode == 2, be = mode == 2;
        if (q->op == NET_ENCODE && bom) {
            if (wide) {
                p[be] = 255;
                p[1 - be] = 254;
                p += 2;
            } else
                p += put_utf8(p, 65279);
        }
        while (i < n) {
            at = i;
            int c;
            if (q->op == NET_DECODE && wide) {
                if (n - i < 2)
                    goto invalid;
                c = s[i + be] + 256 * s[i + 1 - be];
                i += 2;
                if (!at && c == 65534)
                    goto invalid;
                if (c >= 55296 && c <= 57343) {
                    if (c >= 56320 || n - i < 2)
                        goto invalid;
                    int lo = s[i + be] + 256 * s[i + 1 - be];
                    i += 2;
                    if (lo < 56320 || lo > 57343)
                        goto invalid;
                    c = 65536 + (c - 55296) * 1024 + lo - 56320;
                }
            } else
                c = utf8(s, n, &i);
            if (c < 0 || (mode == 3 && c >= 128))
                goto invalid;
            if (q->op == NET_DECODE && bom && !at && c == 65279)
                continue;
            if (q->op == NET_ENCODE && wide) {
                if (c > 65535) {
                    int hi = 55296 + ((c - 65536) >> 10);
                    p[be] = hi;
                    p[1 - be] = hi >> 8;
                    p += 2;
                    c = 56320 + (c & 1023);
                }
                p[be] = c;
                p[1 - be] = c >> 8;
                p += 2;
            } else
                p += put_utf8(p, c);
        }
    }
    *p = 0;
    out->n = p - out->s;
    q->result = input_array ? (Word)out : (Word)unpack(q, out->s, out->n);
    return;
invalid:
    position_error(q, 0, 17, at);
}

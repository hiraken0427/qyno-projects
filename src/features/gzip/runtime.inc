#include "inflate.inc"

#include "deflate.inc"
static void gzip_run(NetRequest *q, Word limit) {
    int write = q->op == NET_GZ_WRITE, compress = write || q->op == NET_GZ_COMPRESS;
    Bytes *src = 0;
    if (q->op == NET_GZ_READ)
        src = binary_file(q, 0, JSON_MAX);
    else {
        Vector *v = (Vector *)q->arg[write];
        if (v->n > JSON_MAX) {
            q->status = 13;
            return;
        }
        src = packed(q, v);
    }
    if (!src || q->status)
        return;
    Bytes *out = compress ? gzip_pack(q, src, q->mask & 8 ? q->arg[3] : 6, limit) : gunzip(q, src, limit);
    if (!out || q->status)
        return;
    if (write) {
        binary_file(q, out, limit);
        q->result = out->n;
    } else
        q->result = (Word)unpack(q, out->s, out->n);
}

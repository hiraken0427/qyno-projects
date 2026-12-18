/* Use the same validated local files, exclusive staging and atomic commit
 * as HTTP transfers. No request is sent. */
static Bytes *binary_file(NetRequest *q, Bytes *src, Word limit) {
    Bytes *path = (Bytes *)q->arg[0];
    q->host = path;
    if (!db_string(path) || path->n > 131072) {
        q->status = 4;
        return 0;
    }
    Transfer t = {.q = q, .deadline = UINT64_MAX, .expected = UINT64_MAX, .upload_limit = limit, .send = src};
    t.absolute = alloc(q, 131072);
    Word op = q->op;
    q->op = src ? NET_DOWNLOAD : NET_UPLOAD;
    q->arg[8] = (Word)path;
    q->arg[9] = op==NET_PLOT_FILE ? q->arg[1] : 1;
    if (q->linux_call) {
        q->platform = 3;
        q->transfer = &t;
        q->linux_call(q);
        q->transfer = 0;
        q->platform = 0;
    } else {
        void *kernel = q->load((const uint16_t *)u"kernel32.dll", 0, 2048);
        WinFile f = {0};
        if (kernel && win_prepare(&t, &f, kernel) && (!src || win_begin(&t, &f))) {
            if (!src) {
                t.send = buffer(q, t.upload_size);
                t.send->n = t.upload_size;
                t.send->s[t.upload_size] = 0;
            }
            while (t.size < t.send->n) {
                unsigned n = 0, left = t.send->n - t.size;
                U8 *p = t.send->s + t.size;
                int ok = src ? f.write(f.handle, p, left, &n, 0) : f.read(f.handle, p, left, &n, 0);
                if (!ok || !n) {
                    win_file_error(&t, ok ? 0 : f.last());
                    break;
                }
                t.size += n;
            }
        } else if (!q->status)
            q->status = 11;
        win_finish(&t, &f);
        if (kernel)
            q->unload(kernel);
    }
    q->op = op;
    return t.send;
}

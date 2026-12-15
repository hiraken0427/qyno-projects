#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <sys/random.h>
#include <sys/stat.h>
typedef struct {
    int dir, fd, temp;
    char name[NAME_MAX + 1], pending[64];
} LocalFile;
static void file_error(Transfer *t, int e)
{
    NetRequest *q = t->q;
    q->domain = 0;
    q->os = e;
    q->status = e == ENOENT                                                     ? 1
                : e == EACCES || e == EPERM                                     ? 2
                : e == EEXIST                                                   ? 3
                : e == EINVAL || e == ELOOP || e == EISDIR || e == ENAMETOOLONG ? 4
                : e == ENOSPC                                                   ? 7
                : e == EROFS                                                    ? 8
                : e == EFBIG                                                    ? 13
                : e == ENOTDIR                                                  ? 15
                                                                                : 11;
}
static int check_destination(Transfer *t, LocalFile *f)
{
    struct stat st;
    if (!fstatat(f->dir, f->name, &st, AT_SYMLINK_NOFOLLOW)) {
        if (!S_ISREG(st.st_mode)) {
            file_error(t, EINVAL);
            return 0;
        }
        if (!t->q->arg[9]) {
            file_error(t, EEXIST);
            return 0;
        }
    } else if (errno != ENOENT) {
        file_error(t, errno);
        return 0;
    }
    return 1;
}
static int prepare_local(Transfer *t, LocalFile *f)
{
    NetRequest *q = t->q;
    Bytes *b = (Bytes *)q->arg[8];
    char path[PATH_MAX + 1];
    if (b->n >= PATH_MAX) {
        file_error(t, ENAMETOOLONG);
        return 0;
    }
    memcpy(path, b->s, b->n);
    path[b->n] = 0;
    if (q->op == NET_UPLOAD) {
        f->fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (f->fd < 0) {
            file_error(t, errno);
            return 0;
        }
        struct stat st;
        if (fstat(f->fd, &st) || !S_ISREG(st.st_mode)) {
            file_error(t, EINVAL);
            return 0;
        }
        t->upload_size = st.st_size;
        if (t->upload_size > t->upload_limit) {
            file_error(t, EFBIG);
            return 0;
        }
        return 1;
    }
    char *slash = strrchr(path, '/');
    const char *name = slash ? slash + 1 : path;
    if (!*name || strlen(name) > NAME_MAX) {
        file_error(t, EINVAL);
        return 0;
    }
    strcpy(f->name, name);
    if (slash)
        *slash = 0;
    const char *dir = !slash ? "." : slash == path ? "/" : path;
    f->dir = open(dir, O_DIRECTORY | O_PATH | O_CLOEXEC);
    if (f->dir < 0) {
        file_error(t, errno);
        return 0;
    }
    if (!check_destination(t, f))
        return 0;
    char link[64];
    snprintf(link, sizeof(link), "/proc/self/fd/%d", f->dir);
    ssize_t len = readlink(link, t->absolute, PATH_MAX);
    if (len < 0 || len >= PATH_MAX) {
        file_error(t, errno);
        return 0;
    }
    if (len > 1)
        t->absolute[len++] = '/';
    strcpy(t->absolute + len, f->name);
    return 1;
}
static int start_download(Transfer *t)
{
    LocalFile *f = t->file;
    for (int i = 0; i < 16; i++) {
        unsigned long long nonce;
        if (getrandom(&nonce, sizeof(nonce), 0) != sizeof(nonce)) {
            file_error(t, EIO);
            return 0;
        }
        snprintf(f->pending, sizeof(f->pending), ".qyno-%016llx.tmp", nonce);
        f->fd = openat(f->dir, f->pending, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (f->fd >= 0) {
            f->temp = 1;
            return 1;
        }
        if (errno != EEXIST)
            break;
    }
    file_error(t, errno);
    return 0;
}
static size_t send_file(char *s, size_t a, size_t b, void *data)
{
    Transfer *t = data;
    LocalFile *f = t->file;
    size_t n = a * b;
    if (n > 65536)
        n = 65536;
    if (n > t->upload_size - t->sent)
        n = t->upload_size - t->sent;
    if (!n)
        return 0;
    ssize_t got;
    do {
        got = read(f->fd, s, n);
    } while (got < 0 && errno == EINTR);
    if (got <= 0) {
        file_error(t, got ? errno : EIO);
        return CURL_READFUNC_ABORT;
    }
    t->sent += got;
    return got;
}
static int save_chunk(Transfer *t, const char *s, size_t n)
{
    LocalFile *f = t->file;
    while (n) {
        ssize_t wrote = write(f->fd, s, n);
        if (wrote < 0 && errno == EINTR)
            continue;
        if (wrote <= 0) {
            file_error(t, errno);
            return 0;
        }
        s += wrote;
        n -= wrote;
    }
    return 1;
}
static void finish_local(Transfer *t, LocalFile *f)
{
    NetRequest *q = t->q;
    if (f->temp && !q->status) {
        if (t->expected != UINT64_MAX && t->size != t->expected)
            q->status = LOST;
        else if (fsync(f->fd))
            file_error(t, errno);
    }
    if (f->fd >= 0 && close(f->fd) && !q->status)
        file_error(t, errno);
    if (f->temp && !q->status && check_destination(t, f)) {
        if (net_cancelled(q) || now_ms() >= t->deadline)
            q->status = TIMEOUT;
        else if (renameat2(f->dir, f->pending, f->dir, f->name, q->arg[9] ? 0 : RENAME_NOREPLACE))
            file_error(t, errno);
        else
            f->temp = 0;
    }
    if (f->temp)
        unlinkat(f->dir, f->pending, 0);
    if (f->dir >= 0)
        close(f->dir);
}

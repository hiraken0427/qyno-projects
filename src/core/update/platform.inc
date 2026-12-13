/* All filenames below are constants under the running compiler's directory.
 * A separate installation directory is required for each official compiler. */
#define STATE ".qyc-update/"
#ifdef _WIN32
#define PROGRAM "qyc.exe"
#define PACKAGE "qyc-windows-x64.exe"
#define WINDOWS_BUILD 1
#else
#define PROGRAM "qyc"
#define PACKAGE "qyc-linux-x64"
#define WINDOWS_BUILD 0
#endif
#define CURRENT PROGRAM
#define STAGE STATE "candidate.exe"
#define RESTORE STATE "restore.exe"
#define HELPER STATE "replace.exe"
#define BACKUP STATE "previous.bin"
#define JOURNAL STATE "pending"
#define META STATE "installed"
#define OLD_META STATE "previous"
#define OLD_COPY STATE "backup.bin"
#define OLD_RECORD STATE "backup"
#define NEW_RECORD STATE "candidate"
#define COMPLETE STATE "result"
static char root[4096];
static int path(char *dst, const char *name)
{
    int n = snprintf(dst, 4096, "%s%s", root, name);
    return n > 0 && n < 4096;
}
#ifdef _WIN32
#include <aclapi.h>
/* Reject broadly writable installations, including inherited ACLs. */
static int protected_path(WCHAR *path)
{
    PACL acl = NULL;
    PSECURITY_DESCRIPTOR descriptor = NULL;
    DWORD err = GetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &acl, NULL,
                                      &descriptor);
    if (err != ERROR_SUCCESS)
        return 0;
    int ok = acl != NULL;
    for (unsigned i = 0; ok && i < acl->AceCount; i++) {
        ACCESS_ALLOWED_ACE *ace = NULL;
        if (!GetAce(acl, i, (void **)&ace)) {
            ok = 0;
            break;
        }
        if ((ace->Header.AceFlags & INHERIT_ONLY_ACE) || ace->Header.AceType != ACCESS_ALLOWED_ACE_TYPE)
            continue;
        PSID id = (PSID)&ace->SidStart;
        if ((ace->Mask & (GENERIC_WRITE | GENERIC_ALL | DELETE | WRITE_DAC | WRITE_OWNER | FILE_WRITE_DATA |
                          FILE_APPEND_DATA | FILE_DELETE_CHILD)) &&
            (IsWellKnownSid(id, WinWorldSid) || IsWellKnownSid(id, WinBuiltinUsersSid) ||
             IsWellKnownSid(id, WinAuthenticatedUserSid)))
            ok = 0;
    }
    LocalFree(descriptor);
    return ok;
}
static HANDLE lock_handle = INVALID_HANDLE_VALUE;
static uint64_t ticks(void) { return GetTickCount64(); }
static int wpath(WCHAR *out, const char *name)
{
    char p[4096];
    if (!path(p, name))
        return 0;
    for (char *s = p; *s; s++)
        if (*s == '/')
            *s = '\\';
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p, -1, out, 4096) > 0;
}
static int local_file(const char *name, int dir)
{
    WCHAR p[4096];
    if (!wpath(p, name))
        return 0;
    DWORD a = GetFileAttributesW(p);
    if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_REPARSE_POINT) ||
        !!(a & FILE_ATTRIBUTE_DIRECTORY) != dir)
        return 0;
    if (!protected_path(p))
        return 0;
    if (dir)
        return 1;
    HANDLE h = CreateFileW(p, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_DELETE | FILE_SHARE_WRITE,
                           NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    BY_HANDLE_FILE_INFORMATION info;
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    int ok =
        GetFileInformationByHandle(h, &info) && info.nNumberOfLinks == 1 && GetFileType(h) == FILE_TYPE_DISK;
    CloseHandle(h);
    return ok;
}
static int init_root(int helper)
{
    WCHAR w[4096];
    DWORD n = GetModuleFileNameW(NULL, w, 4096);
    if (!n || n >= 4096 || !WideCharToMultiByte(CP_UTF8, 0, w, -1, root, 4096, NULL, NULL))
        return 0;
    for (char *p = root; *p; p++)
        if (*p == '\\')
            *p = '/';
    const char *tail = helper ? HELPER : PROGRAM;
    size_t z = strlen(root), k = strlen(tail);
    if (z <= k || root[z - k - 1] != '/' || _stricmp(root + z - k, tail) || root[1] != ':' || z > 3900)
        return 0;
    root[z - k] = 0;
    return local_file("", 1) && local_file(CURRENT, 0);
}
static int acquire(void)
{
    WCHAR p[4096];
    if (!wpath(p, ".qyc-update"))
        return 0;
    if (!CreateDirectoryW(p, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return 0;
    if (!local_file(".qyc-update", 1) || !wpath(p, STATE "lock"))
        return 0;
    lock_handle = CreateFileW(p, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                              FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    return lock_handle != INVALID_HANDLE_VALUE;
}
static int exists(const char *name)
{
    WCHAR p[4096];
    return wpath(p, name) && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}
static FILE *reader(const char *name)
{
    WCHAR p[4096];
    return wpath(p, name) && local_file(name, 0) ? _wfopen(p, L"rb") : NULL;
}
static void discard(const char *name)
{
    WCHAR p[4096];
    if (wpath(p, name))
        DeleteFileW(p);
}
static int replace(const char *from, const char *to)
{
    WCHAR a[4096], b[4096];
    if (!wpath(a, from) || !wpath(b, to))
        return 0;
    if (strcmp(to, CURRENT))
        return MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    for (int i = 0; i < 300; i++) {
        if (ReplaceFileW(b, a, NULL, 0, NULL, NULL))
            return 1;
        DWORD e = GetLastError();
        /* Some Windows filesystems do not implement ReplaceFile. Never allow
         * a cross-volume copy/delete fallback. The verified backup is separate. */
        if (e == ERROR_NOT_SAME_DEVICE || e == ERROR_NOT_SUPPORTED)
            return MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED)
            break;
        Sleep(100);
    }
    return 0;
}
static int create_file(const char *name, const void *p, size_t n, int executable)
{
    (void)executable;
    WCHAR file[4096];
    if (!wpath(file, name))
        return 0;
    HANDLE h = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    DWORD wrote;
    int ok = WriteFile(h, p, (DWORD)n, &wrote, NULL) && wrote == n && FlushFileBuffers(h);
    if (!CloseHandle(h))
        ok = 0;
    if (!ok)
        discard(name);
    return ok;
}
static int probe(const char *name, const char *version)
{
    WCHAR file[4096], cmd[4200];
    if (!wpath(file, name))
        return 0;
    swprintf(cmd, 4200, L"\"%ls\" --version", file);
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 4096))
        return 0;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    int started = CreateProcessW(file, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    CloseHandle(wr);
    int ok = 0;
    if (started) {
        DWORD code, n;
        char text[512] = {0}, expected[120];
        snprintf(expected, sizeof(expected), "QYNO version %s (PROTOTYPE)", version);
        if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0)
            TerminateProcess(pi.hProcess, 1);
        else
            ok = GetExitCodeProcess(pi.hProcess, &code) && code == 0 &&
                 ReadFile(rd, text, sizeof(text) - 1, &n, NULL) && !strncmp(text, expected, strlen(expected));
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
    CloseHandle(rd);
    return ok;
}
#else
static int lock_fd;
static uint64_t ticks(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
static int local_file(const char *name, int dir)
{
    struct stat st;
    char p[4096];
    return path(p, name) && !lstat(p, &st) && st.st_uid == geteuid() && !(st.st_mode & 0022) &&
           (dir ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode) && st.st_nlink == 1);
}
static int init_root(int helper)
{
    (void)helper;
    ssize_t n = readlink("/proc/self/exe", root, sizeof(root) - 1);
    if (n <= 4 || n > 3900 || strcmp(root + n - 4, "/qyc"))
        return 0;
    root[n - 3] = 0;
    char p[4096];
    struct stat a, b;
    return local_file("", 1) && local_file(CURRENT, 0) && path(p, CURRENT) && !stat(p, &a) &&
           !stat("/proc/self/exe", &b) && a.st_ino == b.st_ino && a.st_dev == b.st_dev;
}
static int acquire(void)
{
    char p[4096];
    if (!path(p, ".qyc-update"))
        return 0;
    if (mkdir(p, 0700) && errno != EEXIST)
        return 0;
    struct stat st;
    if (!local_file(".qyc-update", 1) || stat(p, &st) || (st.st_mode & 0077) || !path(p, STATE "lock"))
        return 0;
    lock_fd = open(p, O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    return lock_fd >= 0 && !flock(lock_fd, LOCK_EX | LOCK_NB) && local_file(STATE "lock", 0);
}
static int exists(const char *name)
{
    char p[4096];
    struct stat st;
    return path(p, name) && !lstat(p, &st);
}
static FILE *reader(const char *name)
{
    char p[4096];
    if (!path(p, name) || !local_file(name, 0))
        return NULL;
    int fd = open(p, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    return fd < 0 ? NULL : fdopen(fd, "rb");
}
static void discard(const char *name)
{
    char p[4096];
    if (path(p, name))
        unlink(p);
}
static int replace(const char *from, const char *to)
{
    char a[4096], b[4096];
    if (!path(a, from) || !path(b, to) || rename(a, b))
        return 0;
    int ok = 1;
    for (int i = 0; i < 2; i++) {
        int fd = open(i ? root : dirname(a), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0)
            return 0;
        if (fsync(fd))
            ok = 0;
        close(fd);
    }
    return ok;
}
static int create_file(const char *name, const void *p, size_t n, int executable)
{
    char file[4096];
    if (!path(file, name))
        return 0;
    int fd = open(file, O_WRONLY | O_NOFOLLOW | O_CLOEXEC | O_CREAT | O_EXCL, 0600);
    if (fd < 0)
        return 0;
    size_t off = 0;
    while (off < n) {
        ssize_t k = write(fd, (const char *)p + off, n - off);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0)
            break;
        off += k;
    }
    int ok = off == n && (!executable || !fchmod(fd, 0700)) && !fsync(fd);
    if (close(fd))
        ok = 0;
    if (!ok)
        discard(name);
    return ok;
}
static int probe(const char *name, const char *version)
{
    int fds[2];
    char file[4096];
    if (!path(file, name) || pipe(fds))
        return 0;
    pid_t pid = fork();
    if (pid == 0) {
        close(fds[0]);
        dup2(fds[1], STDOUT_FILENO);
        close(fds[1]);
        execl(file, file, "--version", (char *)NULL);
        _exit(127);
    }
    close(fds[1]);
    int ok = 0, status;
    if (pid > 0) {
        uint64_t end = ticks() + 5000;
        while (ticks() < end) {
            if (waitpid(pid, &status, WNOHANG) == pid) {
                char text[512] = {0}, expected[120];
                snprintf(expected, sizeof(expected), "QYNO version %s (PROTOTYPE)\n", version);
                ok = WIFEXITED(status) && !WEXITSTATUS(status) && read(fds[0], text, sizeof(text) - 1) > 0 &&
                     !strncmp(text, expected, strlen(expected));
                pid = 0;
                break;
            }
            usleep(10000);
        }
        if (pid) {
            kill(pid, SIGKILL);
            waitpid(pid, NULL, 0);
        }
    }
    close(fds[0]);
    return ok;
}
#endif
static int save(const char *name, const void *data, size_t n)
{
    discard(STATE "temp");
    return create_file(STATE "temp", data, n, 0) && replace(STATE "temp", name);
}
static int read_file(const char *name, void *data, size_t cap, size_t *n)
{
    FILE *fp = reader(name);
    if (!fp)
        return 0;
    *n = fread(data, 1, cap, fp);
    int ok = fgetc(fp) == EOF && !ferror(fp);
    fclose(fp);
    return ok;
}

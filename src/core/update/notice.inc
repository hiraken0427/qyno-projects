/* Automatic checks only read signed stable metadata. The cache is never
 * consulted by installation, rollback, or explicit checks. */
typedef struct {
    int64_t checked, retry, shown;
    char notified[64];
    size_t len;
    Proof proof;
} Notice;
static Notice cache;
static int fetch_stable(Notice *out) {
    for (int i = 0; i < 2; i++) {
        size_t n;
        if (download("latest/download", "manifest.json", candidate.proof.data, 65536, &candidate.n) ||
            download("latest/download", "manifest.sig", candidate.proof.sig, 64, &n))
            return 0;
        if (n == 64 && validate(&candidate, 0, 1)) {
            out->proof = candidate.proof;
            out->len = candidate.n;
            return 1;
        }
    }
    return 0;
}

/* Isolate DNS and OS transport calls so the two second budget also applies
 * when the resolver ignores its timeout. Only the parent updates the cache. */
#ifdef _WIN32
#include <shlobj.h>
static int notice_child(const char *value) {
    char *end;
    HANDLE mapping = (HANDLE)(uintptr_t)strtoull(value, &end, 10);
    DWORD flags;
    if (!*value || *end || !GetHandleInformation(mapping, &flags) || !(flags & HANDLE_FLAG_INHERIT) ||
        sodium_init() < 0)
        return 1;
    Notice *dest = MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(Notice));
    if (!dest)
        return 1;
    int ok = fetch_stable(dest);
    UnmapViewOfFile(dest);
    return !ok;
}
static int notice_fetch(void) {
    uint64_t deadline = ticks() + 2000;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, &sa, PAGE_READWRITE, 0, sizeof(Notice), NULL);
    if (!mapping)
        return 0;
    int ok = 0;
    HANDLE job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {0};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    WCHAR exe[4096], cmd[4200];
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof(si);
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
        !GetModuleFileNameW(NULL, exe, 4096))
        goto end;
    swprintf(cmd, 4200, L"\"%ls\" --notice-stable %llu", exe, (unsigned long long)(uintptr_t)mapping);
    if (CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL, &si, &pi)) {
        DWORD code;
        uint64_t now = ticks();
        if (AssignProcessToJobObject(job, pi.hProcess) && now < deadline &&
            ResumeThread(pi.hThread) != (DWORD)-1 &&
            WaitForSingleObject(pi.hProcess, (DWORD)(deadline - now)) == WAIT_OBJECT_0 &&
            GetExitCodeProcess(pi.hProcess, &code) && code == 0) {
            Notice *p = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(Notice));
            if (p) {
                cache.proof = p->proof;
                cache.len = p->len;
                UnmapViewOfFile(p);
                ok = 1;
            }
        } else
            TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
end:
    if (job)
        CloseHandle(job);
    CloseHandle(mapping);
    return ok;
}
static int cache_location(void) {
    WCHAR p[4096];
    if (SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, p) != S_OK)
        return 0;
    wcscat(p, L"\\qyno");
    if (!CreateDirectoryW(p, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return 0;
    if (GetFileAttributesW(p) & FILE_ATTRIBUTE_REPARSE_POINT)
        return 0;
    wcscat(p, L"\\cache");
    if (!CreateDirectoryW(p, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return 0;
    if (GetFileAttributesW(p) & FILE_ATTRIBUTE_REPARSE_POINT)
        return 0;
    wcscat(p, L"\\");
    return WideCharToMultiByte(CP_UTF8, 0, p, -1, root, 4096, NULL, NULL) && local_file("", 1);
}
static int interactive(void) {
    DWORD mode;
    return GetConsoleMode(GetStdHandle(STD_ERROR_HANDLE), &mode);
}
#else
#include <sys/mman.h>
#include <sys/prctl.h>
static int notice_fetch(void) {
    uint64_t deadline = ticks() + 2000;
    Notice *p = mmap(NULL, sizeof(*p), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED)
        return 0;
    pid_t parent = getpid(), child = fork();
    if (!child) {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent)
            _exit(1);
        _exit(!fetch_stable(p));
    }
    int ok = 0, status;
    if (child > 0) {
        while (ticks() < deadline) {
            pid_t done = waitpid(child, &status, WNOHANG);
            if (done == child) {
                if (WIFEXITED(status) && !WEXITSTATUS(status)) {
                    cache.proof = p->proof;
                    cache.len = p->len;
                    ok = 1;
                }
                child = 0;
                break;
            }
            if (done < 0 && errno != EINTR) {
                child = 0;
                break;
            }
            usleep(5000);
        }
        if (child) {
            kill(child, SIGKILL);
            while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {
            }
        }
    }
    munmap(p, sizeof(*p));
    return ok;
}
static int cache_location(void) {
    const char *xdg = getenv("XDG_CACHE_HOME"), *base = xdg && *xdg == '/' ? xdg : getenv("HOME");
    if (!base || *base != '/' || strlen(base) > 3800)
        return 0;
    snprintf(root, sizeof(root), "%s%s", base, base == xdg ? "" : "/.cache");
    if (mkdir(root, 0700) && errno != EEXIST)
        return 0;
    if (!local_file("", 1))
        return 0;
    strcat(root, "/qyno");
    if (mkdir(root, 0700) && errno != EEXIST)
        return 0;
    if (!local_file("", 1))
        return 0;
    strcat(root, "/");
    return 1;
}
static int interactive(void) { return isatty(STDERR_FILENO); }
#endif
static int cached_proof(void) {
    if (!cache.len || cache.len > 65536)
        return 0;
    candidate.proof = cache.proof;
    candidate.n = cache.len;
    return validate(&candidate, 0, 1);
}
static void notice_run(void) {
    char dir[4096], key[100];
    const char id[] = "1:" PACKAGE ":" STABLE_PUBLIC_KEY ":" QYC_RELEASE_VERSION ":" QYC_COMMIT;
    unsigned char hash[32];
    crypto_hash_sha256(hash, (const unsigned char *)id, sizeof(id) - 1);
    strcpy(key, STATE "notice-");
    sodium_bin2hex(key + strlen(key), 65, hash, sizeof(hash));
    strcpy(dir, root);
    if (!cache_location() || !acquire())
        return;
    size_t n;
    int64_t now = time(NULL);
    if (exists(key) && !local_file(key, 0))
        return;
    if (!read_file(key, &cache, sizeof(cache), &n) || n != sizeof(cache) || cache.checked > now ||
        cache.shown > now || cache.retry > now + 21600 || cache.notified[63])
        memset(&cache, 0, sizeof(cache));
    if (cache.retry > now && !cache.len)
        return;
    int refresh = cache.retry <= now || !cached_proof();
    if (refresh) {
        cache.checked = now;
        if (!notice_fetch() || !cached_proof()) {
            cache.retry = now + 900;
            cache.len = 0;
            save(key, &cache, sizeof(cache));
            return;
        }
        cache.retry = now + 21600;
        if (cache.retry > candidate.release.expires)
            cache.retry = candidate.release.expires;
    }
    char cache_dir[4096];
    strcpy(cache_dir, root);
    strcpy(root, dir);
    Release *r = &candidate.release;
    if (!exists(JOURNAL) && permitted(r) && compare_release(r, &installed.release) > 0 &&
        (strcmp(cache.notified, r->version) || now - cache.shown >= 86400)) {
        fflush(stdout);
        if (fprintf(stderr,
                    diagnostic_japanese
                        ? "QYNO %s が公開されています。現在は %s です。更新するには qyc --update --jp "
                          "を実行してください。\n"
                        : "QYNO %s is available (current version %s). Run qyc --update to update.\n",
                    r->version, QYC_RELEASE_VERSION) > 0) {
            strcpy(cache.notified, r->version);
            cache.shown = now;
            refresh = 1;
        }
    }
    strcpy(root, cache_dir);
    if (refresh)
        save(key, &cache, sizeof(cache));
}

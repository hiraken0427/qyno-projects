typedef struct {
    unsigned char sig[64], data[65536];
} Proof;
typedef struct {
    Proof proof;
    size_t n;
    Release release;
} Record;
static Record installed, candidate, highest, previous;
static int validate(Record *r, int dev, int fresh)
{
    return verify_release(r->proof.data, r->n, r->proof.sig, dev, fresh, &r->release);
}
static int load_record(const char *file, Record *r)
{
    if (!read_file(file, &r->proof, sizeof(r->proof), &r->n) || r->n <= 64)
        return 0;
    r->n -= 64;
    return validate(r, 0, 0) || validate(r, 1, 0);
}
static int store_record(const char *file, const Record *r) { return save(file, &r->proof, r->n + 64); }
static int matches(const Release *r, const unsigned char *data)
{
    unsigned char digest[32];
    char actual[65];
    crypto_hash_sha256(digest, data, r->size);
    sodium_bin2hex(actual, sizeof(actual), digest, 32);
    if (strcmp(actual, r->hash) || r->size < 64)
        return 0;
#ifdef _WIN32
    uint32_t pe;
    memcpy(&pe, data + 60, 4);
    return data[0] == 'M' && data[1] == 'Z' && pe <= (uint32_t)r->size - 6 &&
           !memcmp(data + pe, "PE\0\0\x64\x86", 6);
#else
    return !memcmp(data,
                   "\x7f"
                   "ELF\x02\x01",
                   6) &&
           data[18] == 62 && data[19] == 0;
#endif
}
static unsigned char *checked_file(const char *file, const Release *r)
{
    size_t n;
    unsigned char *buf = malloc(r->size);
    if (!buf)
        return NULL;
    if (read_file(file, buf, r->size, &n) && n == (size_t)r->size && matches(r, buf))
        return buf;
    free(buf);
    return NULL;
}
static int check_file(const char *file, const Release *r)
{
    unsigned char *p = checked_file(file, r);
    if (!p)
        return 0;
    free(p);
    return 1;
}
static int verified_copy(const char *src, const char *dst, const Release *r, int executable)
{
    unsigned char *buf = checked_file(src, r);
    if (!buf)
        return 0;
    discard(dst);
    int ok = create_file(dst, buf, r->size, executable) && check_file(dst, r);
    free(buf);
    return ok;
}
#include "portable.inc"
static int current_record(int offline)
{
    if (exists(META))
        return load_record(META, &installed);
    size_t n;
    if (!offline && !exists("manifest.json") && !exists("manifest.sig")) {
        const char *ref = "download/v" QYC_RELEASE_VERSION;
        if(!QYC_CHANNEL_DEV)return !portable_fetch(ref,&installed,NULL,0);
        return !download(ref, "manifest.json", installed.proof.data, 65536, &installed.n) &&
               !download(ref, "manifest.sig", installed.proof.sig, 64, &n) && n == 64 &&
               validate(&installed, QYC_CHANNEL_DEV, 0);
    }
    return read_file("manifest.json", installed.proof.data, 65536, &installed.n) &&
           read_file("manifest.sig", installed.proof.sig, 64, &n) && n == 64 &&
           validate(&installed, QYC_CHANNEL_DEV, 0);
}
static int build_matches(const Release *r)
{
    return !strcmp(r->version, QYC_RELEASE_VERSION) && r->dev == QYC_CHANNEL_DEV &&
           r->sequence == QYC_SEQUENCE && !strcmp(r->commit, QYC_COMMIT);
}
static const char *watermark(int dev) { return dev ? STATE "dev" : STATE "stable"; }
static int monotonic(const Release *next, const Release *last)
{
    if (next->dev != last->dev)
        return 0;
    if (next->sequence == last->sequence)
        return !strcmp(next->tag, last->tag) && !strcmp(next->commit, last->commit) &&
               !strcmp(next->hash, last->hash) && next->size == last->size;
    return next->sequence > last->sequence && compare_release(next, last) > 0;
}
static int permitted(const Release *r)
{
    const char *file = watermark(r->dev);
    if (exists(file) && (!load_record(file, &highest) || !monotonic(r, &highest.release)))
        return 0;
    if (r->dev == installed.release.dev && !monotonic(r, &installed.release))
        return 0;
    return compare_release(r, &installed.release) >= 0;
}
static int record_version(const Record *r)
{
    const char *file = watermark(r->release.dev);
    if (exists(file)) {
        if (!load_record(file, &highest) || highest.release.dev != r->release.dev)
            return 0;
        if (r->release.sequence < highest.release.sequence)
            return 1;
        if (!monotonic(&r->release, &highest.release))
            return 0;
    }
    return store_record(file, r);
}
static int fetch_manifest(int dev)
{
    const char *ref = dev ? "download/dev-channel" : "latest/download";
    if (!dev) {
        int rc = portable_fetch(ref, &candidate, NULL, 1);
        return rc ? rc : permitted(&candidate.release) ? 0 : 3;
    }
    for (int attempt = 0; attempt < 2; attempt++) {
        int rc = download(ref, "manifest.json", candidate.proof.data, 65536, &candidate.n);
        if (rc)
            return rc;
        size_t n;
        rc = download(ref, "manifest.sig", candidate.proof.sig, 64, &n);
        if (rc)
            return rc;
        if (n == 64 && validate(&candidate, dev, 1))
            return permitted(&candidate.release) ? 0 : 3;
    }
    return 3;
}
static void clean_stage(void)
{
    discard(STAGE);
    discard(RESTORE);
    discard(OLD_COPY);
    discard(OLD_RECORD);
    discard(NEW_RECORD);
}
static int finish_install(int rollback)
{
    const Release *r = &candidate.release;
    if (!check_file(CURRENT, r))
        return 5;
    if (!probe(CURRENT, r->version)) {
        if (verified_copy(OLD_COPY, RESTORE, &previous.release, 1) && replace(RESTORE, CURRENT) &&
            check_file(CURRENT, &previous.release) && probe(CURRENT, previous.release.version)) {
            discard(JOURNAL);
            clean_stage();
        }
        return 5;
    }
    if (!rollback) {
        if (!verified_copy(OLD_COPY, BACKUP, &previous.release, 0) || !store_record(OLD_META, &previous) ||
            !record_version(&candidate))
            return 5;
    } else {
        discard(BACKUP);
        discard(OLD_META);
    }
    if (!store_record(META, &candidate) || !save(COMPLETE, r->version, strlen(r->version)))
        return 5;
    if(!rollback) discard(STATE "auto-hold");
    discard(JOURNAL);
    clean_stage();
    printf(jp ? "QYNO %s をインストールしました。\n" : "QYNO %s installed successfully.\n", r->version);
    return 0;
}
/* The hashes in both signed records identify the side of the atomic rename
 * even if power was lost before the next journal write. */
static int resume_install(int apply)
{
    char action;
    size_t n;
    if (!read_file(JOURNAL, &action, 1, &n) || n != 1 || (action != 'U' && action != 'R') ||
        !load_record(OLD_RECORD, &previous) || !load_record(NEW_RECORD, &candidate) ||
        !check_file(OLD_COPY, &previous.release))
        return 5;
    if (check_file(CURRENT, &candidate.release))
        return finish_install(action == 'R');
    if (!check_file(CURRENT, &previous.release))
        return 5;
    if (!apply) {
        discard(JOURNAL);
        clean_stage();
        return 0;
    }
    if (!check_file(STAGE, &candidate.release))
        return 5;
    if (action == 'U') {
        if (!validate(&candidate, candidate.release.dev, 1) || !permitted(&candidate.release))
            return 3;
    } else if (!check_file(BACKUP, &candidate.release))
        return 5;
    if (!replace(STAGE, CURRENT))
        return 5;
    return finish_install(action == 'R');
}
#ifdef _WIN32
#include "handoff.inc"
#endif
static int space_available(uint64_t required)
{
#ifdef _WIN32
    WCHAR dir[4096];
    ULARGE_INTEGER bytes;
    return wpath(dir, "") && GetDiskFreeSpaceExW(dir, &bytes, NULL, NULL) && bytes.QuadPart >= required;
#else
    struct statvfs st;
    return statvfs(root, &st) == 0 && st.f_frsize &&
           st.f_bavail >= (required + st.f_frsize - 1) / st.f_frsize;
#endif
}
/* An offline installer supplies a length, a signed record and the exact
 * executable on stdin. The installed compiler remains the trust anchor. */
static int bundle_manifest(void)
{
    unsigned char len[4];
    if (fread(len, 1, 4, stdin) != 4)
        return 3;
    candidate.n = le32(len);
    if (!candidate.n || candidate.n > sizeof(candidate.proof.data) ||
        fread(&candidate.proof, 1, candidate.n + 64, stdin) != candidate.n + 64 ||
        !validate(&candidate, 0, 1) || !permitted(&candidate.release))
        return 3;
    return 0;
}

static int run_update(int command, int dev)
{
    int rollback = command == 3, check = command == 1;
    if (sodium_init() < 0 || !init_root(0))
        return 4;
    if (exists(".qyc-update") && !local_file(".qyc-update", 1))
        return 4;
    if (!check) {
        if (!acquire())
            return 4;
        if(command==4 && (QYC_CHANNEL_DEV || exists(STATE "auto-hold"))) return 0;
        discard(HELPER);
        if (exists(JOURNAL)) {
            int completed = load_record(NEW_RECORD, &candidate) && check_file(CURRENT, &candidate.release);
            int rc = resume_install(0);
            if (rc || completed)
                return rc;
        }
        clean_stage();
    }
    if (!current_record(rollback || command == 5) || !build_matches(&installed.release) ||
        !check_file(CURRENT, &installed.release))
        return 3;
    if (rollback) {
        if (!exists(OLD_META) && !exists(BACKUP))
            return 6;
        if (!load_record(OLD_META, &candidate) || !verified_copy(BACKUP, STAGE, &candidate.release, 1))
            return 5;
    } else {
        int rc = command == 5 ? bundle_manifest() : fetch_manifest(dev);
        if (rc)
            return rc;
        printf(jp ? "現在のバージョン  %s\n最新のバージョン  %s\n"
                  : "Current version  %s\nLatest version   %s\n",
               QYC_RELEASE_VERSION, candidate.release.version);
        if (!compare_release(&candidate.release, &installed.release)) {
            puts(jp ? "最新のバージョンです。" : "Already up to date.");
            return 0;
        }
        if (check) {
            printf(jp ? "更新できます。qyc --update%s を実行してください。\n"
                      : "Update available. Run qyc --update%s.\n",
                   dev ? " --dev" : "");
            return 0;
        }
        char tag[100];
        snprintf(tag, sizeof(tag), "download/%s", candidate.release.tag);
        size_t size = candidate.release.size, n;
        if (!space_available((uint64_t)size + installed.release.size * 3 + 1048576))
            return 4;
        unsigned char *data = malloc(size);
        if (!data)
            return 4;
        n=size;
        if (command == 5)
            rc = fread(data, 1, size, stdin) == size && fgetc(stdin) == EOF && !ferror(stdin) ? 0 : 3;
        else
            rc = dev ? download(tag, PACKAGE, data, size, &n) : portable_fetch(tag, &candidate, data, 1);
        if (!rc && (n != size || !matches(&candidate.release, data)))
            rc = 3;
        if (!rc && !create_file(STAGE, data, n, 1))
            rc = 4;
        free(data);
        if (rc)
            return rc;
    }
    if (!check_file(STAGE, &candidate.release) || !probe(STAGE, candidate.release.version))
        return 5;
    if (!record_version(&installed) || !store_record(META, &installed) ||
        !verified_copy(CURRENT, OLD_COPY, &installed.release, 0) || !store_record(OLD_RECORD, &installed) ||
        !store_record(NEW_RECORD, &candidate))
        return 4;
    if (rollback && !save(STATE "auto-hold", "1", 1))return 4;
    discard(COMPLETE);
    if (!save(JOURNAL, rollback ? "R" : "U", 1))
        return 4;
#ifdef _WIN32
    return handoff();
#else
    return resume_install(1);
#endif
}

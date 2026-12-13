#include "qyc.h"
#include "gui_png.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <windows.h>
/* The CLI and module loader use narrow CRT paths. Convert their directory
 * prefix separately from the UTF-8 path written in the program. */
static wchar_t *wide_path(const char *path, UINT cp)
{
    int n = MultiByteToWideChar(cp, 0, path, -1, NULL, 0);
    if (!n) fatal(QMSG_0635);
    wchar_t *wide = malloc(n * sizeof(*wide));
    if (!wide) fatal(QMSG_0635);
    MultiByteToWideChar(cp, 0, path, -1, wide, n);
    return wide;
}

static char *utf8_path(const char *path)
{
    wchar_t *wide = wide_path(path, CP_ACP);
    int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    char *utf8 = malloc(n);
    if (!n || !utf8) fatal(QMSG_0635);
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, n, NULL, NULL);
    free(wide);
    return utf8;
}
#endif

/* Resolve relative to the module containing the call, even for -I imports.
 * The target is Windows, but the compiler host determines path syntax. */
static char *asset_path(EmbeddedPng *png)
{
    const char *file = png->tok->source->canonical_path;
#ifdef _WIN32
    char *utf8 = utf8_path(file);
    file = utf8;
#endif
    const char *end = strrchr(file, '/');
    int absolute = png->path[0] == '/';
#ifdef _WIN32
    const char *back = strrchr(file, '\\');
    if (back && (!end || back > end)) end = back;
    absolute |= png->path[0] == '\\' || png->path[1] == ':';
#endif
    size_t prefix = !absolute && end ? (size_t)(end - file + 1) : 0;
    char *path = malloc(prefix + strlen(png->path) + 1);
    if (!path) fatal(QMSG_0635);
    memcpy(path, file, prefix);
    strcpy(path + prefix, png->path);
#ifdef _WIN32
    free(utf8);
#endif
    return path;
}

#ifdef _WIN32
static int file_info(const char *path, int asset, EmbeddedPng *info)
{
    BY_HANDLE_FILE_INFORMATION id;
    wchar_t *wide = wide_path(path, asset ? CP_UTF8 : CP_ACP);
    HANDLE h = CreateFileW(wide, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE |
                           FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wide);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int ok = GetFileType(h) == FILE_TYPE_DISK && GetFileInformationByHandle(h, &id);
    CloseHandle(h);
    if (!ok || (id.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    info->device = id.dwVolumeSerialNumber;
    info->file_id = ((uint64_t)id.nFileIndexHigh << 32) | id.nFileIndexLow;
    info->size = ((uint64_t)id.nFileSizeHigh << 32) | id.nFileSizeLow;
    return 1;
}

static FILE *open_asset(const char *path)
{
    wchar_t *wide = wide_path(path, CP_UTF8);
    FILE *fp = _wfopen(wide, L"rb");
    free(wide);
    return fp;
}
#else
static int file_info(const char *path, int asset, EmbeddedPng *info)
{
    struct stat st;
    (void)asset;
    if (stat(path, &st) || !S_ISREG(st.st_mode)) return 0;
    info->device = st.st_dev;
    info->file_id = st.st_ino;
    info->size = st.st_size;
    return 1;
}

static FILE *open_asset(const char *path)
{
    return fopen(path, "rb");
}
#endif

static int same_file(const EmbeddedPng *a, const EmbeddedPng *b)
{
    return a->device == b->device && a->file_id == b->file_id;
}

static void read_png(EmbeddedPng *png, const char *path)
{
    if (png->size > 64u * 1024 * 1024) error_tok(png->tok, QMSG_1090, png->path, path);
    FILE *fp = open_asset(path);
    if (!fp) error_tok(png->tok, QMSG_1088, png->path, path);
    png->bytes = malloc(png->size + 1);
    if (!png->bytes) fatal(QMSG_0635);
    size_t count = fread(png->bytes, 1, png->size + 1, fp);
    int failed = ferror(fp);
    fclose(fp);
    if (failed || count != png->size) error_tok(png->tok, QMSG_1088, png->path, path);
    uint32_t w, h;
    int status = png_check((const unsigned char *)png->bytes, count, &w, &h);
    if (status) error_tok(png->tok, status == GUI_IMAGE_LIMIT ? QMSG_1090 : QMSG_1089, png->path, path);
    png->hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < count; i++)
        png->hash = (png->hash ^ (unsigned char)png->bytes[i]) * UINT64_C(1099511628211);
}

void load_embedded_images(Ast *ast, const char *output)
{
    if (!ast->images) return;
    EmbeddedPng dest = {0};
    int exists = file_info(output, 0, &dest);
    size_t total = 0;
    for (EmbeddedPng *p = ast->images; p; p = p->next) {
        char *path = asset_path(p);
        if (!file_info(path, 1, p)) error_tok(p->tok, QMSG_1088, p->path, path);
        if (exists && same_file(&dest, p)) error_tok(p->tok, QMSG_1092, p->path, path);
        for (EmbeddedPng *q = ast->images; q != p; q = q->next) {
            if (same_file(p, q)) {
                p->shared = q->shared ? q->shared : q;
                break;
            }
        }
        if (!p->shared) {
            read_png(p, path);
            for (EmbeddedPng *q = ast->images; q != p; q = q->next) {
                if (!q->shared && p->size == q->size && p->hash == q->hash &&
                    !memcmp(p->bytes, q->bytes, p->size)) {
                    p->shared = q;
                    free(p->bytes);
                    p->bytes = NULL;
                    break;
                }
            }
        }
        if (!p->shared) total += p->size;
        if (total > 128u * 1024 * 1024) error_tok(p->tok, QMSG_1091, p->path, path);
        free(path);
    }
}

/* One JSON Lines record per primary diagnostic, including its notes. */
static int json_notes;

static void json_string(const char *s)
{
    size_t n = strlen(s);
    fputc('"', stderr);
    while (n) {
        unsigned char c = (unsigned char)*s;
        size_t width = 1;
        uint32_t scalar;
        if (c == '"' || c == '\\') fprintf(stderr, "\\%c", c);
        else if (c < 32) fprintf(stderr, "\\u%04x", (unsigned)c);
        else if (c < 128) fputc(c, stderr);
        else if (utf8_next((const unsigned char *)s, n, &scalar, &width))
            fwrite(s, 1, width, stderr);
        else {
            fputs("\\ufffd", stderr);
            width = 1;
        }
        s += width;
        n -= width;
    }
    fputc('"', stderr);
}

static const char *json_location(SourceFile *src, int line, int col, int span,
                                 size_t *start, size_t *end)
{
    const char *p;
    size_t len;
    fputs("\"path\":", stderr);
    if (!src || !src->input || !src->text || line < 1 || col < 1) {
        fputs("null,\"range\":null", stderr);
        return NULL;
    }
    json_string(diagnostic_path(src));
    line_text(src, line, &p, &len);
    size_t offset = (size_t)col - 1;
    if (offset > len) offset = len;
    size_t stop = offset + (span > 0 ? (size_t)span : 0);
    if (stop > len) stop = len;
    while (stop < len && (p[stop] & 0xc0) == 0x80) stop++;
    *start = (size_t)(p - src->text) + offset;
    *end = (size_t)(p - src->text) + stop;
    fprintf(stderr, ",\"range\":{\"start\":%zu,\"end\":%zu}", *start, *end);
    return p + offset;
}

static int registered_diagnostic(const char *fmt)
{
    static const char *const ids[] = {
#include "diagnostics.def"
    };
    if (fmt[0]!='[') return 0;
    for (size_t i=0; i<sizeof(ids)/sizeof(*ids); ++i)
        if (!strncmp(fmt,ids[i],strlen(ids[i]))) return 1;
    return 0;
}

static void json_report(SourceFile *src, int line, int col, int span, int warning,
                        const char *fmt, const char *message)
{
    char code[64];
    size_t start = 0, end = 0;
    const char *stop = strchr(message, ']');
    int id = diagnostic_message_id(fmt);
    if (registered_diagnostic(fmt) &&
        stop && (size_t)(stop - message) < sizeof(code)) {
        snprintf(code, sizeof(code), "%.*s", (int)(stop - message - 1), message + 1);
        message = stop + 1;
        if (*message == ' ') message++;
    } else if (id >= 0) snprintf(code, sizeof(code), "QMSG_%04d", id);
    else strcpy(code, warning ? "QYC-WARNING" : "QYC-ERROR");
    fprintf(stderr, "{\"schema\":1,\"code\":\"%s\",\"severity\":\"%s\",\"message\":",
            code, warning ? "warning" : "error");
    json_string(message);
    fputc(',', stderr);
    const char *token = json_location(src, line, col, span, &start, &end);
    fputs(",\"fixes\":[", stderr);
    char base[] = ":#d";
    const char *text = NULL;
    if (token && !strcmp(code,"D39-FILE-TYPE") && end-start==4 && !memcmp(token,"file",4))
        text = "io.File";
    if (token && !strcmp(code, "D37-VOID") && end-start == 4 && !memcmp(token, "Void", 4))
        text = "void";
    if (token && !strcmp(code, "D37-BASE") && end-start == 3 &&
        !memcmp(token, ":0", 2) && strchr("bodx", token[2])) {
        base[2] = token[2];
        text = base;
    }
    if (text) {
        fprintf(stderr, "{\"title\":\"%s%s%s\",\"edits\":[{\"start\":%zu,\"end\":%zu,\"text\":\"%s\"}]}",
                diagnostic_japanese ? "" : "Use ", text, diagnostic_japanese ? " に変更" : "",
                start, end, text);
    }
    fputs("],\"related\":[", stderr);
    json_notes = 0;
}

static void json_note(Token *tok, const char *message)
{
    size_t start, end;
    if (json_notes++) fputc(',', stderr);
    fputc('{', stderr);
    json_location(tok->source, tok->line, tok->col, tok->len, &start, &end);
    fputs(",\"message\":", stderr);
    json_string(message);
    fputc('}', stderr);
}

static void json_finish(void)
{
    if (diagnostic_json) fputs("]}\n", stderr);
}

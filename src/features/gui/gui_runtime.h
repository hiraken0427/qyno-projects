#ifndef QYNO_GUI_RUNTIME_H
#define QYNO_GUI_RUNTIME_H

/* All ABI slots are eight bytes even when qyc is cross-compiling a PE. */
enum { GUI_LOG = GUI_HEIGHT + 1, GUI_REPORT };
typedef struct {
    uint64_t load, lookup, last_error, decode;
    uint64_t user, controls, kernel, instance, registered, hwnd;
    uint64_t width, height, event, event_width, event_height;
    uint64_t pending_size, pending_close, close_first, confirming, waiting;
    uint64_t def_subclass, post, rect, begin, end;
    uint64_t error_length;
    char message[384];
    uint64_t log_length;
    char log[4096];
    uint16_t report[4097];
} GuiRuntime;

#endif

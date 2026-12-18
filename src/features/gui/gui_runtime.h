#ifndef QYNO_GUI_RUNTIME_H
#define QYNO_GUI_RUNTIME_H

#include "gui_api.h"
#define GUI_COOPERATIVE 4096
#include "gui_png.h"
enum { GUI_LOG = GUI_CANVAS_HEIGHT + 1, GUI_REPORT, GUI_REQUEST, GUI_RELEASE_RESULT, GUI_PLOT_TARGET, GUI_HANDLER_START, GUI_HANDLER_DONE };
#define EVENT_ID(name) GUI_EVENT_##name,
#define SCALE_ID(name) GUI_SCALE_##name,
#define BUTTON_ID(name) GUI_BUTTON_##name,
#define KEY_ID(name, vk) GUI_KEY_##name,
enum { GUI_EVENT_KINDS(EVENT_ID) GUI_EVENT_COUNT };
enum { GUI_BUTTONS(BUTTON_ID) GUI_BUTTON_COUNT };
enum { GUI_KEYS(KEY_ID) GUI_KEY_COUNT };
enum { GUI_SCALE_MODES(SCALE_ID) GUI_SCALE_COUNT };
#undef SCALE_ID
#undef EVENT_ID
#undef BUTTON_ID
#undef KEY_ID

typedef struct {
    uint64_t id, owner, mask, args[32];
} GuiRequest;
/* Eight-byte ABI slots. Store wheel deltas as integers and text as a
 * byte count plus one inline UTF-8 scalar until delivery to QYNO. */
typedef struct {
#define EVENT_SLOT(type, name) uint64_t name;
    GUI_FIELDS(EVENT_SLOT)
#undef EVENT_SLOT
    uint64_t utf8, bytes, handler, content;
    int raw_x, raw_y;
} GuiEvent;

typedef struct {
    uint8_t key_pressed[GUI_KEY_COUNT], key_released[GUI_KEY_COUNT];
    uint8_t mouse_pressed[GUI_BUTTON_COUNT], mouse_released[GUI_BUTTON_COUNT];
    int64_t wheel_x, wheel_y;
} GuiChanges;

typedef struct {
    GuiEvent *queue;
    uint32_t head, count, capacity;
    int failed, initializing, opened_pending, pending_close, confirming, waiting;
    int tracking, has_focus;
    uint16_t high;
    uint8_t held[GUI_KEY_COUNT];
    uint32_t pressed;
    /* Public state advances on delivery, even during nested modal loops. */
    uint64_t focused;
    uint8_t keys[GUI_KEY_COUNT], buttons[GUI_BUTTON_COUNT];
    int64_t mouse_x, mouse_y;
    int raw_x, raw_y, mouse_present;
    uint64_t mouse_inside;
    uint32_t skip_changes;
    GuiChanges pending, frame;
} GuiInput;

/* Resolve on the first draw. Reuse the addresses across shapes and windows. */
#define GUI_GDI_FUNCTIONS(X) \
    X(CreateCompatibleDC) X(CreateDIBSection) X(SelectObject) X(DeleteObject) X(DeleteDC) \
    X(BitBlt) X(StretchBlt) X(SetStretchBltMode) X(GetStockObject) X(SetDCBrushColor) X(CreatePen) X(MoveToEx) X(LineTo) \
    X(SetPixelV) X(Ellipse) X(SetBkMode) X(SetTextColor) X(CreateFontIndirectW) \
    X(GetTextMetricsW) X(GetGlyphIndicesW) X(TextOutW)
typedef struct {
#define GDI_ADDRESS(name) uint64_t name;
    GUI_GDI_FUNCTIONS(GDI_ADDRESS)
#undef GDI_ADDRESS
    uint64_t FillRect, InvalidateRect, SystemParametersInfoW;
} GuiGraphics;

typedef struct {
    uint64_t dc, bitmap, original;
    uint32_t *pixels;
    int width, height, background;
} GuiSurface;

typedef struct {
    GuiSurface front, back;
    uint64_t width, height;
    uint64_t active, invalid, paint_failed;
} GuiDrawing;

typedef struct {
    uint64_t fps, frequency, previous, deadline, remainder;
    uint64_t counter, peek, wait;
    uint64_t elapsed, next_index;
    uint64_t sample_start, sample_index, rate_ticks, rate_count;
    int started, paused;
    /* Number of earlier input events at the time the frame came due. */
    uint32_t ahead;
    int pending;
    GuiEvent frame;
} GuiClock;

typedef struct {
    uint64_t width, height;
    uint32_t pixels[];
} GuiImage;

/* Client pixels and logical drawing units only meet at this rectangle. */
typedef struct {
    uint64_t width, height, scaled_width, scaled_height;
    int x, y, mode;
} GuiView;

typedef struct {
    uint32_t size, flags, show;
    int min_x, min_y, max_x, max_y, left, top, right, bottom;
} GuiPlacement;

typedef struct {
    uint64_t load, lookup, last_error, decode;
    uint64_t user, controls, kernel, instance, registered, hwnd;
    uint64_t width, height, allocate_pages, release_pages;
    uint64_t open_scale, open_fullscreen, fullscreen, saved_style;
    GuiPlacement placement;
    GuiView view;
    GuiInput input;
    GuiClock clock;
    GuiEvent event;
    GuiDrawing drawing;
    uint64_t gdi;
    GuiGraphics graphics;
    uint64_t ole, image_bytes, loaded_image;
    uint64_t def_subclass, post, rect, begin, end;
    uint64_t error_length;
    char message[384];
    uint64_t log_length;
    char log[4096];
    uint16_t report[4097];
    uint64_t result, modal, shell, crt, menu, rows_result;
    struct UiControl *status;
    struct UiControl *first,*last,*root_last;
    GuiImage *icon_source;
    uint64_t previous_dpi_context;
    uint64_t icon_big,icon_small,opacity,notify_icon,theme_lib,dwm,dark_brush,ui_font;
    int theme,dark,topmost,layered,notify_added,applying_theme;
    uint32_t shell_restart;
    int dpi,pad,gap,scroll[2],layout_busy;
    uint64_t next_id, started, dispatching, dispatch_slot, handlers, control_count, running;
    uint64_t *strings;
    uint64_t clipboard_error, accept_files, queued_bytes;
} GuiRuntime;

#endif

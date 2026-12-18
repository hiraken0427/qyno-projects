#pragma once
#include "../network/net_runtime.h"
#include "../numeric/wide_runtime.h"
#include "../gui/gui_runtime.h"
typedef uint64_t PlotWord;
typedef struct {
    PlotWord n;
    unsigned char s[];
} PlotString;
typedef struct {
    PlotWord n, capacity, shape, *v, refs;
} PlotArray;
typedef struct PlotFigure PlotFigure;
enum {
    PA_0,
    PA_1,
    PA_2,
    PA_3,
    PA_4,
#define PLOT_OPT(id, name, kind) PA_##id,
#include "plot_options.def"
#undef PLOT_OPT
    PA_END
};
enum { PT_STRING = 2000, PT_BOOL, PT_TABLE, PT_DATE, PT_FUNC };
typedef struct PlotRequest {
    NetRequest net;
    struct Surface *surface;
    void (*wide)(WideRequest *);
    int (*gui)(GuiRuntime *, int, const void *, int, int, int);
    GuiRuntime *window;
    PlotFigure **root;
    PlotWord view_id;
    PlotFigure *local;
    PlotWord op, result, error, jp;
    PlotWord sampling, count, current, *xs, *ys;
    PlotString *message;
    PlotWord a[PA_END], rank[PA_END];
    int64_t tag[PA_END];
} PlotRequest;

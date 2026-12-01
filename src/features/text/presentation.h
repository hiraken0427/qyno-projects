/* Serialized, pointer-free formatting descriptor shared with the runtime. */
#ifndef QYNO_PRESENTATION_H
#define QYNO_PRESENTATION_H
#include <stdint.h>
enum { PF_PLUS=1, PF_PREFIX=2, PF_ZERO=4 };
typedef struct {
    int64_t width, precision, align, flags, type, fill_length;
    /* UTF-8 fill bytes follow this header. */
} Presentation;
#endif

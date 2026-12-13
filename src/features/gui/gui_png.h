#ifndef QYNO_GUI_PNG_H
#define QYNO_GUI_PNG_H

#include <stdint.h>

enum { GUI_BAD_PNG = 1001, GUI_IMAGE_LIMIT };

static uint32_t png_uint(const unsigned char *p)
{
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}

/* Some WIC decoders accept a stream truncated after the last scanline.
 * Check chunk boundaries and the mandatory end marker before decoding. */
static int complete_png(const unsigned char *bytes, uint32_t size)
{
    int data = 0;
    for (uint32_t offset = 33; size - offset >= 12;) {
        uint32_t length = png_uint(bytes + offset);
        if (length > size - offset - 12) return 0;
        uint32_t type = png_uint(bytes + offset + 4);
        if (type == 0x49484452) return 0; /* duplicate IHDR */
        if (type == 0x49444154 && length) data = 1; /* IDAT */
        if (type == 0x49454e44) /* IEND */
            return data && length == 0 && png_uint(bytes + offset + 8) == 0xae426082;
        offset += length + 12;
    }
    return 0;
}

static inline int png_check(const unsigned char *bytes, uint32_t size,
                            uint32_t *width, uint32_t *height)
{
    if (size < 33 || png_uint(bytes) != 0x89504e47 || png_uint(bytes+4) != 0x0d0a1a0a ||
        png_uint(bytes+8) != 13 || png_uint(bytes+12) != 0x49484452) return GUI_BAD_PNG;
    uint32_t w = png_uint(bytes+16), h = png_uint(bytes+20);
    if (!w || !h) return GUI_BAD_PNG;
    if (w > 16384 || h > 16384 || (uint64_t)w*h > 16777216) return GUI_IMAGE_LIMIT;
    unsigned depth = bytes[24], color = bytes[25];
    if ((depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16) ||
        (color != 0 && color != 2 && color != 3 && color != 4 && color != 6) ||
        (color == 3 && depth == 16) || (color != 0 && color != 3 && depth < 8) ||
        bytes[26] || bytes[27] || bytes[28] > 1 || !complete_png(bytes, size))
        return GUI_BAD_PNG;
    *width = w;
    *height = h;
    return 0;
}

#endif

#ifndef QYNO_ERROR_CODES_H
#define QYNO_ERROR_CODES_H
/* Native records retain their ABI. Only user-visible comparisons use these IDs. */
enum {
#define PUBLIC_CODE(name, id) PUBLIC_##name = id,
#define NATIVE_CODE(domain, raw, id)
#include "codes.def"
#undef PUBLIC_CODE
#undef NATIVE_CODE
};
static const unsigned char error_classes[5][32] = {
#define PUBLIC_CODE(name, id)
#define NATIVE_CODE(domain, raw, id) [domain][raw] = id,
#include "codes.def"
#undef PUBLIC_CODE
#undef NATIVE_CODE
};
#endif

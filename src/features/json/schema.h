#pragma once
/* Little-endian, position-independent preorder tree. Child offsets use bytes. */
enum { JS_BOOL = 3000, JS_STR, JS_CHAR, JS_ARRAY, JS_MODEL, JS_OPTION, JS_MAP, JS_ENUM, JS_VALUE, JS_DATE, JS_TABLE };
enum {
    JV_NONE,
    JV_KIND_LENGTH,
    JV_KEYS,
    JV_CONTAINS,
    JV_KEY,
    JV_INDEX,
    JV_READ,
    HR_BODY,
    HR_BYTES,
    HR_LENGTH,
    HR_HEADER,
    HR_HEADERS, HR_TEXT
};
typedef struct __attribute__((packed)) {
    int tag;
    unsigned bytes;
    long long count;
} Schema;

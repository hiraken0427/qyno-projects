#ifndef QYNO_WIDE_RUNTIME_H
#define QYNO_WIDE_RUNTIME_H
#include <stdint.h>
typedef struct { uint64_t lo, hi; } WideBits;
/* Integer tags encode sign and width; real tags encode their binary format. */
enum { W_HALF=1016, W_FLOAT=1032, W_DOUBLE=1064, W_QUAD=1128, NM_C32=2032, NM_C64=2064, NM_C128=2128, NM_C256=2256 };
enum { W_CONVERT, W_ADD, W_SUB, W_MUL, W_DIV, W_MOD, W_NEG, W_ABS,
       W_POW, W_AND, W_OR, W_XOR, W_NOT, W_SHL, W_SHR, W_CMP,
       W_SQRT, W_ROUND, W_READ, W_FORMAT, W_NEXT, W_TEXT, W_CURSOR, W_DIGITS, W_PATH, W_TIME, W_ARGUMENTS, W_RANDOM, W_TEXT_METHOD, W_PRESENT, W_TABLE, W_AGGREGATE, W_MAP, W_MATH, W_PAIR, W_PAIR_READ };
static inline int complex_number(int t) {
    return t == NM_C32 || t == NM_C64 || t == NM_C128 || t == NM_C256;
}
static inline int component_tag(int t) { return 1000 + (t - 2000) / 2; }
enum { PAIR_CAST, PAIR_MAKE, PAIR_REAL, PAIR_IMAG, PAIR_EQUAL, PAIR_SIGN, PAIR_MAG };
enum {
#define MATH_API(id, ns, name, arity) NM_##id,
#include "math_api.def"
#undef MATH_API
    NM_COUNT, NM_POW_REAL,NM_EADD,NM_ESUB,NM_EMUL,NM_EDIV,NM_ENEG,NM_EPOW,NM_EABS,NM_ESQRT,NM_ECLAMP,NM_NORMAL,NM_CHOICE,NM_SHUFFLE
};
enum { NM_OK, NM_DOMAIN, NM_ZERO, NM_FINITE, NM_OVERFLOW,NM_SHAPE,NM_EMPTY,NM_SINGULAR,NM_RANK };
typedef struct MathRequest {
    void *(*allocate)(struct MathRequest *,uint64_t);
    uint64_t saved[4],shape,detail,pool,remaining;
    int64_t rank[6],out_rank,flags;
    uint64_t arg[6];
    int64_t tag[6], op, to, status;
    WideBits result, imaginary;
} MathRequest;
typedef struct {
    WideBits a, b, out;
    int64_t op, ty, from, aux;
    int64_t status, length, used, base;
    const char *input;
    char *buffer;
} WideRequest;
/* No host allocation, OS calls, mutable globals, locale, or host long-double format. */
void wide_execute(WideRequest *r);
#endif

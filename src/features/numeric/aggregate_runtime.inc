#include "aggregate_runtime.h"

/* Add a significand in units of the source format's smallest subnormal.
 * Positive and negative terms are accumulated separately, so even transient
 * overflow and cancellation cannot change the result. BIG_WORDS also leaves
 * room for the maximum array length and the final rounding shift. */
static int aggregate_add(Big *total, U magnitude, unsigned bit)
{
    unsigned limb = bit / 32, offset = bit % 32;
    uint64_t carry = 0;
    for (; magnitude || carry; limb++) {
        uint64_t value = ((uint64_t)(uint32_t)magnitude << offset) + carry;
        if (limb >= BIG_WORDS) return 0;
        while ((unsigned)total->n <= limb) total->v[total->n++] = 0;
        value += total->v[limb];
        total->v[limb] = (uint32_t)value;
        carry = value >> 32;
        magnitude >>= 32;
    }
    return 1;
}

static WideBits aggregate_item(const AggregateRequest *q, uint64_t index)
{
    uint64_t slot = q->items[index];
    if (q->from == -128 || q->from == 128 || q->from == W_QUAD)
        return slot ? *(const WideBits *)(uintptr_t)slot : (WideBits){0, 0};
    return (WideBits){slot, 0};
}

static int aggregate_real_result(Big *num, uint64_t divisor, int unit, int sign,
                                 int type, WideBits *out)
{
    Big den, comparison;
    int p, emin, emax, bias;
    U significand, sign_bit = (U)sign << signbit_pos(type);
    if (!num->n) {
        *out = parts(0);
        return 1;
    }
    big_u(&den, divisor);
    format_info(type, &p, &emin, &emax, &bias);
    int exponent = bitlen(num) - bitlen(&den);
    if (exponent >= 0) {
        copy(&comparison, &den);
        if (!shift(&comparison, exponent)) return 0;
        if (cmp(num, &comparison) < 0) exponent--;
    } else {
        copy(&comparison, num);
        if (!shift(&comparison, -exponent)) return 0;
        if (cmp(&comparison, &den) < 0) exponent--;
    }
    exponent += unit;
    if (exponent > emax) return 0;
    int scale = p - 1 - (exponent < emin ? emin : exponent) + unit;
    if (scale >= 0) {
        if (!shift(num, scale)) return 0;
    } else if (!shift(&den, -scale)) return 0;

    significand = quotient(num, &den);
    if (!shift(num, 1)) return 0;
    int remainder = cmp(num, &den);
    if (remainder > 0 || (remainder == 0 && (significand & 1))) significand++;

    if (exponent < emin) exponent = emin;
    if (significand == (U)1 << p) {
        significand >>= 1;
        exponent++;
    }
    if (exponent > emax) return 0;
    if (significand >= (U)1 << (p - 1))
        significand = (significand & (((U)1 << (p - 1)) - 1)) |
                      ((U)(exponent + bias) << (p - 1));
    *out = parts(significand | sign_bit);
    return 1;
}

static int aggregate_integer_result(const Big *magnitude, int sign, int type, WideBits *out)
{
    int size = width(type);
    U limit = (type > 0) ? mask(type) : (((U)1 << (size - 1)) - 1 + sign);
    if (bitlen(magnitude) > size) return 0;
    U value = 0;
    for (int i = magnitude->n - 1; i >= 0; i--) value = (value << 32) | magnitude->v[i];
    if (value > limit) return 0;
    *out = parts(integer(parts(sign ? 0 - value : value), type));
    return 1;
}

static int aggregate_less(WideBits left, WideBits right, int type)
{
    if (type >= 1000) return real(left, type) < real(right, type);
    U a = integer(left, type), b = integer(right, type);
    if (type < 0) return (I)a < (I)b;
    return a < b;
}

static void aggregate_execute(AggregateRequest *q)
{
    q->status = AGG_OK;
    q->result = parts(0);
    if (!q->length) {
        if (q->operation != AGG_SUM) q->status = AGG_EMPTY;
        return;
    }

    Big pos, neg;
    zero(&pos);
    zero(&neg);
    int p = 0, emin = 0, emax = 0, bias = 0, unit = 0;
    int real_input = q->from >= 1000;
    int extremum = q->operation == AGG_MIN || q->operation == AGG_MAX;
    if (real_input) {
        format_info(q->from, &p, &emin, &emax, &bias);
        unit = emin - (p - 1);
    }
    for (uint64_t i = 0; i < q->length; i++) {
        WideBits item = aggregate_item(q, i);
        U value = bits(item), magnitude;
        int sign, bit = 0;
        if (real_input) {
            unsigned exponent = (unsigned)((value & (((U)1 << signbit_pos(q->from)) - 1)) >> (p - 1));
            if (exponent > (unsigned)(emax + bias)) {
                q->status = AGG_NONFINITE;
                return;
            }
            sign = (int)(value >> signbit_pos(q->from)) & 1;
            magnitude = value & (((U)1 << (p - 1)) - 1);
            if (exponent) {
                magnitude |= (U)1 << (p - 1);
                bit = exponent - 1;
            }
        } else {
            value = integer(item, q->from);
            sign = negative(value, q->from);
            magnitude = sign ? 0 - value : value;
        }
        if (extremum) {
            if (!i || (q->operation == AGG_MIN ? aggregate_less(item, q->result, q->from)
                                              : aggregate_less(q->result, item, q->from)))
                q->result = item;
        } else if (!aggregate_add(sign ? &neg : &pos, magnitude, (unsigned)bit)) {
            q->status = AGG_RANGE;
            return;
        }
    }
    if (extremum) return;

    int sign = cmp(&pos, &neg) < 0;
    Big *magnitude = sign ? &neg : &pos;
    sub(magnitude, sign ? &pos : &neg);
    int fits_result = q->to < 1000 ? aggregate_integer_result(magnitude, sign, q->to, &q->result)
        : aggregate_real_result(magnitude, q->operation == AGG_MEAN ? q->length : 1,
                                unit, sign, q->to, &q->result);
    if (!fits_result) q->status = AGG_RANGE;
}

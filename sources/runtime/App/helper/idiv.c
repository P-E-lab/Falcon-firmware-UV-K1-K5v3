/* Signed division for the compiler's calls (__aeabi_idiv, __aeabi_idivmod) on top
 * of the unsigned one the firmware links anyway (libgcc's __aeabi_uidiv): libgcc's
 * own signed one (__divsi3) is 468 bytes of unrolled code for a few dozen
 * divisions, none of them hot. Same results as C: the quotient truncated toward
 * zero, the remainder with the dividend's sign; a division by zero gives what the
 * unsigned one gives (0).
 * Built without LTO (CMakeLists.txt): the compiler emits these calls after LTO. */

#include <stdint.h>

static uint32_t Mag(int32_t v)
{
    return v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
}

int32_t __aeabi_idiv(int32_t a, int32_t b)
{
    const uint32_t q = Mag(a) / Mag(b);
    return (a ^ b) < 0 ? (int32_t)(0u - q) : (int32_t)q;
}

/* The quotient in r0, the remainder in r1 (a 64-bit return value). */
uint64_t __aeabi_idivmod(int32_t a, int32_t b)
{
    const int32_t q = __aeabi_idiv(a, b);
    const uint32_t r = (uint32_t)a - (uint32_t)q * (uint32_t)b;
    return (uint64_t)r << 32 | (uint32_t)q;
}

"""Actual ARM: the firmware's signed division (App/helper/idiv.c), which replaces
libgcc's __divsi3 (libgcc's unsigned one kept), against C's own rules (quotient
truncated toward zero, remainder with the dividend's sign), for edge values and
random ones; and the unsigned division it relies on."""
import random
from harness import *

M = 0xFFFFFFFF


def s32(v):
    v &= M
    return v - (1 << 32) if v >> 31 else v


def c_div(a, b):
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


EDGE = [0, 1, -1, 2, -2, 3, -3, 5, -5, 6, -6, 7, -7, 10, -10, 93, -93, 147, -147, 1000, -1000,
        32767, -32768, 65535, -65536, 0x7FFFFFFF, -0x7FFFFFFF, -0x80000000]
random.seed(11)
pairs = [(a, b) for a in EDGE for b in EDGE if b]
pairs += [(random.randint(-2**31, 2**31 - 1), random.choice([1, -1]) * random.randint(1, 2**random.randint(1, 31)))
          for _ in range(3000)]
pairs += [(random.randint(-300, 300), random.choice([-1, 1]) * random.randint(1, 20)) for _ in range(2000)]

for a, b in pairs:
    if a == -0x80000000 and b == -1:
        continue  # overflow: undefined in C
    q, r = c_div(a, b), a - c_div(a, b) * b
    got = s32(call('__aeabi_idiv', a & M, b & M))
    assert got == q, ('idiv', a, b, got, q)
    gq = s32(call('__aeabi_idivmod', a & M, b & M))
    gr = s32(u.reg_read(UC_ARM_REG_R1))
    assert (gq, gr) == (q, r), ('idivmod', a, b, gq, gr, q, r)
print('PASS signed division: %d pairs (edges, negatives, random) as C: truncated toward zero, '
      'remainder with the dividend\'s sign' % len(pairs), flush=True)

UEDGE = [0, 1, 2, 3, 7, 9, 10, 99, 100, 1000, 100000, 1300000, 0xFFFF, 0x10000, 0x7FFFFFFF, 0x80000000,
         0x80000001, 0xFFFFFFFE, 0xFFFFFFFF]
upairs = [(a, b) for a in UEDGE for b in UEDGE]
upairs += [(random.getrandbits(32), random.getrandbits(random.randint(1, 32))) for _ in range(4000)]
for a, b in upairs:
    q, r = (a // b, a % b) if b else (0, a)
    assert call('__aeabi_uidiv', a, b) == q, ('uidiv', a, b)
    assert call('__aeabi_uidivmod', a, b) == q and u.reg_read(UC_ARM_REG_R1) == r, ('uidivmod', a, b)
print('PASS unsigned division: %d pairs, divisors with the top bit set and zero included' % len(upairs), flush=True)

assert '__divsi3' not in sym and '__udivsi3' in sym, 'libgcc: __divsi3 dropped, __udivsi3 kept'
print('PASS libgcc __divsi3 no longer linked, its fast __udivsi3 kept', flush=True)

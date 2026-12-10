"""Actual ARM: the VFO's TX/RX label is drawn pixel for pixel as the former
generic GUI_DisplaySmallestDark("TX"/"RX", 2, 23, false, false) did, over any
frame content; the temperature read (boot module) sets the ADC registers as the
LL calls did (rank 1: SQR3 bits 0..4; sampling time: CH16 SMPR2 bit 18, CH17
SMPR2 bit 21, 239.5 cycles) and gives the battery channel back (CH8, SMPR3
bit 24, 41.5 cycles), the other register bits untouched."""
import random

from harness import *

FB = addr('gFrameBuffer')
_font = store_entry(0)[0] + addr('gFont3x5') - 0x91000000


def old_dark(fb, text, x=2, y=23):
    """GUI_DisplaySmallestDark(text, x, y, statusbar false, wide_spacing false)."""
    def pixel(px, py, black):
        if black:
            fb[py // 8][px] |= 1 << (py % 8)
        else:
            fb[py // 8][px] &= ~(1 << (py % 8)) & 0xFF
    end = x
    for ch in text.encode():
        glyph = store[_font + (ch - 0x20) * 3:_font + (ch - 0x20) * 3 + 3]
        for dx in range(4):
            pixel(end + dx, y - 1, False)
        for dy in range(6):
            for dx in range(4):
                pixel(end + dx, y + dy, False)
        for col in range(3):
            bits = glyph[col]
            for row in range(6):
                if bits & 1:
                    pixel(end + col, y + row, True)
                bits >>= 1
        end += 4
    for dy in range(7):
        line = y + dy - 1
        pixel(x - 2, line, False)
        pixel(x - 1, line, False)
        pixel(end, line, False)


TEXT = 0x20005800
rng = random.Random(4)
for label in ('TX', 'RX'):
    for fill in (0x00, 0xFF, None, None, None):
        frame = bytes(rng.randrange(256) if fill is None else fill for _ in range(7 * 128))
        u.mem_write(FB, frame)
        u.mem_write(TEXT, label.encode() + b'\0')
        call('GUI_DisplayTxRxLabel', TEXT)
        expected = [bytearray(frame[i * 128:(i + 1) * 128]) for i in range(7)]
        old_dark(expected, label)
        assert bytes(u.mem_read(FB, 7 * 128)) == b''.join(expected), label
print('PASS TX/RX label: same pixels as the former generic dark label, any frame')

ADC = 0x40012400
SMPR2, SMPR3, SQR3 = ADC + 0x10, ADC + 0x14, ADC + 0x38
writes = []
u.hook_add(UC_HOOK_MEM_WRITE, lambda uc, acc, a, size, value, d: writes.append((a, value)),
           begin=SMPR2, end=SQR3 + 3)
junk = 0x5A5A5A40  # other bits set, rank 1 and the channels' fields arbitrary
for reg in (SMPR2, SMPR3, SQR3):
    put32(reg, junk)
assert call('APP_NativeBegin', 10)  # NATIVE_BOOT
call('CpuTemp_Format', 0x20005800, count=20000000)  # the welcome screen's read
call('APP_NativeEnd')


def field(value, shift, bits=3):
    return value >> shift & ((1 << bits) - 1)


sq = [v for a, v in writes if a == SQR3]
sm2 = [v for a, v in writes if a == SMPR2]
sm3 = [v for a, v in writes if a == SMPR3]
# temperature (CH16), back to CH8, VREFINT (CH17), back to CH8
assert [field(v, 0, 5) for v in sq] == [16, 8, 17, 8], [hex(v) for v in sq]
assert all(v & ~0x1F == junk & ~0x1F for v in sq)
assert field(sm2[0], 18) == 7 and field(sm2[-1], 21) == 7  # 239.5 cycles
assert all(v & ~(7 << 18 | 7 << 21) == junk & ~(7 << 18 | 7 << 21) for v in sm2)
assert sm3 and all(field(v, 24) == 5 for v in sm3)          # 41.5 cycles
assert get32(SMPR3) & ~(7 << 24) == junk & ~(7 << 24)
assert field(get32(SQR3), 0, 5) == 8
print('PASS ADC: internal channels and battery channel set as the LL did, other bits kept')

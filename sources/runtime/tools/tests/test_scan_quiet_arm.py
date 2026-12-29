"""Actual ARM: the main screen's 500 ms slice during a reception. The LCD's SPI is
heard in the speaker: a scan that listens keeps its arrow and its dBm steady, and
the meter sends only the columns that changed. The panel always equals the frame
buffer; while the scan searches, SCAN and the dBm still blink."""
import random
from harness import *

FB = addr('gFrameBuffer')
sent, lcd, rssi = [], [bytearray(128) for _ in range(8)], [180]


def draw(col, line, p, n, *_):
    lcd[line][col:col + n] = u.mem_read(p, n)
    sent.append((line, col, n))
    ret()


for n in list(sym):
    if n.startswith(('BK1080_', 'BACKLIGHT_', 'BK4819_')) and typ[n] == 'STT_FUNC' and n != 'BK4819_GetRSSI_dBm':
        stub(n, lambda *a: ret(0))
stub('ST7565_DrawLine', draw)
stub('ST7565_BlitLine', lambda line, *a: draw(0, line + 1, FB + 128 * line, 128))
stub('BK4819_GetRSSI', lambda *a: ret(rssi[0]))
for n in ['gRxVfo', 'gTxVfo', 'gCurrentVfo']:
    put32(addr(n), eep + vfooff)
put32(eep + vfooff + prx, eep + vfooff)
put32(eep + vfooff + ptx, eep + vfooff)
put32(eep + vfooff + frx, 14550000)
put8(addr('gScreenToDisplay'), 0)
put8(addr('isInitialized'), 1)


def slice500(t, listening, scan=1, level=None):
    put8(addr('vfoScan'), scan)
    put8(addr('isListening'), listening)
    put8(addr('gCurrentFunction'), 4 if listening else 0)
    put8(addr('center_line'), 4 if listening else 0)      # CENTER_LINE_RSSI
    put32(addr('gGlobalSysTickCounter'), 1000 + 50 * t)
    if level is not None:
        rssi[0] = level
    sent.clear()
    call('UI_MAIN_TimeSlice500ms', count=30000000)
    for line in range(7):
        assert lcd[line + 1] == u.mem_read(FB + 128 * line, 128), ('panel and frame buffer differ', line, sent)
    return sum(n for _, _, n in sent)


def run(mode):
    put8(eep + rxmode, mode)
    slice500(0, 1, level=180)
    steady = [slice500(t, 1) for t in range(1, 9)]
    assert not any(steady), ('steady signal, the screen is quiet', mode, steady)
    random.seed(1)
    moving = [slice500(t, 1, level=180 + 2 * random.randrange(-3, 4)) for t in range(9, 40)]
    assert any(moving) and max(moving) < 100, moving
    return sum(moving) / len(moving)


print('PASS a scan that listens: nothing sent on a steady signal; %s bytes a slice on average on a moving one (was 153 to 160)'
      % ' and '.join('%.0f' % run(m) for m in (0, 1)))
blink = [slice500(t, 0) for t in range(40, 46)]
assert all(blink), blink
print('PASS while it searches, the scan still blinks', blink)
put8(eep + rxmode, 1)
slice500(50, 1, scan=0)
normal = [slice500(t, 1, scan=0) for t in range(51, 57)]
assert set(normal) == {7}, normal
print('PASS an ordinary reception: the arrow still blinks (7 bytes), the meter quiet on a steady signal')

"""Actual ARM: VFODBM (5.0). In DUAL, the averaged level of each VFO in dBm stands between
the two VFOs, in the font of their parameters, at equal margins; hidden while receiving,
during a scan, in the other RX modes and with the option off. A level is read at the end
of each visit, never from a sleeping receiver. The option is bit 1 of 0xA15C, off when
never written or written by 4.1.0. PNG screens when given an output directory."""
import sys
from harness import *

fields = {'fg': 'FUNCTION_FOREGROUND', 'tx': 'FUNCTION_TRANSMIT', 'rx': 'FUNCTION_RECEIVE', 'mon': 'FUNCTION_MONITOR',
          'ps': 'FUNCTION_POWER_SAVE', 'single': 'RX_MODE_SIMPLE', 'dual': 'RX_MODE_DUAL', 'full': 'RX_MODE_FULL',
          'ml': 'RX_MODE_ML', 'band': 'offsetof(VFO_Info_t,Band)', 'bsave': 'offsetof(EEPROM_Config_t,BATTERY_SAVE)',
          'screen': 'offsetof(EEPROM_Config_t,ScreenChannel)', 'f0': 'FREQ_CHANNEL'}
probe = B / 'vfodbm_probe.c'
probe.write_text('#include <stddef.h>\n#include "settings.h"\n#include "radio.h"\n#include "functions.h"\n#include "misc.h"\n'
                 'const unsigned vfodbm_layout[]={' + ','.join(fields.values()) + '};')
cmd = out[:]
cmd[cmd.index('-c') + 1] = str(probe)
cmd[cmd.index('-o') + 1] = str(B / 'vfodbm_probe.o')
subprocess.run(cmd, cwd=c['directory'], check=True)
with open(B / 'vfodbm_probe.o', 'rb') as f:
    Q = dict(zip(fields, struct.unpack('<%dI' % len(fields), ELFFile(f).get_section_by_name('.rodata.vfodbm_layout').data())))

save_channel = save  # harness: offset of CHANNEL_SAVE
rssi, reads, blits = [0], [], []
for n in list(sym):
    if n.startswith(('BK4819_', 'BK1080_', 'BACKLIGHT_')):
        stub(n, lambda *a: ret(0))
for n in ['RADIO_SetupRegisters', 'ST7565_BlitFullScreen', 'ST7565_BlitStatusLine', 'ST7565_DrawLine', 'SYSTEM_DelayMs',
          'GPIO_DisableAudioPath', 'GPIO_EnableAudioPath', 'SETTINGS_SaveVfoIndices']:
    if n in sym or any(k.startswith(n + '.') for k in sym):
        stub(n, lambda *a: ret())
stub('ST7565_BlitLine', lambda l, *a: (blits.append(l), ret()))
stub('ST7565_DrawLine', lambda x, l, *a: (l - 1 in blits or blits.append(l - 1), ret()))  # the meters' strip: its changed columns
stub('BK4819_GetRSSI', lambda *a: (reads.append(1), ret(rssi[0])))


def store_write(a, p, n, *_):
    flash[a:a + n] = u.mem_read(p, n)
    ret()


stub('PY25Q16_WriteBuffer', store_write)
get8 = lambda n: u.mem_read(addr(n), 1)[0]
levels = lambda: struct.unpack('<2h', u.mem_read(addr('gVFO_RSSI'), 4))
page = lambda n: bytes(u.mem_read(addr('gFrameBuffer') + 128 * n, 128))

# --- the option: erased, 4.1.0's byte, then set in the menu and kept
rows = []
o = store_entry(0)[0] + addr('MenuList') - 0x91000000
rows = [store[o + i * 8:o + i * 8 + 7].split(b'\0')[0] for i in range(menu_count)]
at = rows.index(b'VFODBM')
assert rows[at - 1] == b'SetMet'
for byte in (0xFF, 0x00, 0x05):
    flash[0xA15C] = byte
    init_eeprom(count=6000000)
    assert get8('gSetting_vfo_dbm') == 0, hex(byte)
put8(addr('gCurrentFunction'), Q['fg'])
for value in (1, 0, 1):
    put8(addr('gMenuCursor'), at)
    put32(addr('gSubMenuSelection'), value)
    call('MENU_AcceptSetting')
    call('SETTINGS_SaveSettings')
    assert flash[0xA15C] == 0x05 | value << 1, hex(flash[0xA15C])
    put8(addr('gSetting_vfo_dbm'), 1 - value)
    init_eeprom(count=6000000)
    assert get8('gSetting_vfo_dbm') == value
print('PASS VFODBM after SetMet: off when never written or from 4.1.0, set, saved (0xA15C bit 1), its neighbours kept')

# --- two VFOs
for v, (f, band) in enumerate([(14550000, 2), (43350000, 5)]):
    base = eep + vfooff + v * vfosize
    put16(eep + Q['screen'] + 2 * v, Q['f0'])
    put32(base + prx, base + frx); put32(base + ptx, base + ftx)
    put32(base + frx, f); put32(base + ftx, f)
    put8(base + Q['band'], band); put16(base + save_channel, Q['f0'])
put8(eep + txindex, 0); put8(eep + rxindex, 0)
put32(addr('gRxVfo'), eep + vfooff); put32(addr('gTxVfo'), eep + vfooff)
put8(eep + rxmode, Q['dual']); put8(addr('gSingleScope'), 0); put8(addr('gScreenToDisplay'), 0)
corr = struct.unpack('<7b', u.mem_read(addr('dBmCorrTable'), 7))


def dbm(v):
    return int(levels()[v] / 2) - 160 + corr[(2, 5)[v]]


# --- sampling: DualVfoAlternate is the change of VFO (the main loop itself is inlined in main)
def loop():
    call('DualVfoAlternate', count=5000000)


u.mem_write(addr('gVFO_RSSI'), bytes(4))
put8(addr('gCurrentFunction'), Q['fg'])
for i in range(40):
    v = u.mem_read(eep + rxindex, 1)[0]
    rssi[0] = (90, 140)[v]
    loop()
    assert u.mem_read(eep + rxindex, 1)[0] == v ^ 1
assert levels() == (90, 140), levels()
rssi[0] = 200
loop()
assert levels()[0] == 118 and levels()[1] == 140, levels()     # one visit in four
for i in range(40):
    rssi[0] = (90, 140)[u.mem_read(eep + rxindex, 1)[0]]
    loop()
print('PASS each VFO keeps its own level, averaged over four visits')


# --- power save: nothing read asleep or waking, both VFOs read in a cycle
put8(addr('gCurrentFunction'), Q['ps'])
got = {0: 0, 1: 0}


def step(function, asleep):
    v = u.mem_read(eep + rxindex, 1)[0]
    put8(addr('gRxIdleMode'), asleep)
    rssi[0] = 0xFFF if asleep else (90, 140)[v]
    reads.clear()
    call(function, count=5000000)
    assert len(reads) == (not asleep)
    got[v] += len(reads)


for i in range(4):                       # as the main loop: wake up on the next VFO, then the other, then sleep
    step('DualVfoAlternate', 1)
    step('DualVfoAlternate', 0)
    step('SampleVfoLevel', 0)
# rounding of the average: at most 2 raw, 1 dB
assert got == {0: 4, 1: 4} and abs(levels()[0] - 90) <= 2 and abs(levels()[1] - 140) <= 2, (got, levels())
put8(addr('gCurrentFunction'), Q['fg']); put8(addr('gRxIdleMode'), 0)
print('PASS power save: both VFOs measured in each cycle, never asleep or waking')


# --- the screen
def draw():
    call('UI_DisplayMain', count=50000000)
    return page(3)


def shot(name):
    if len(sys.argv) < 2:
        return
    from PIL import Image
    fb = b''.join(page(i) for i in range(7))
    img = Image.new('1', (128, 64), 1)
    for x in range(128):
        for p in range(7):
            for y in range(8):
                if fb[p * 128 + x] >> y & 1:
                    img.putpixel((x, 8 + p * 8 + y), 0)
    img.resize((768, 384), Image.NEAREST).save(Path(sys.argv[1]) / (name + '.png'))


put8(addr('gSetting_vfo_dbm'), 0)
without = [draw()] + [page(i) for i in (0, 1, 2, 4, 5, 6)]
assert not any(without[0])
put8(addr('gSetting_vfo_dbm'), 1)
row = draw()
assert [page(i) for i in (0, 1, 2, 4, 5, 6)] == without[1:]     # nothing else moves
shot('dual')
ink = [x for x in range(128) if row[x]]
assert ink and not any(b & 0xC1 for b in row)                     # y 25..29 only
mid = [x for x in ink if x < 64][-1], [x for x in ink if x >= 64][0]
margins = ink[0], mid[1] - mid[0] - 1, 127 - ink[-1]
assert max(margins) - min(margins) <= 2, margins
print('PASS dual screen: A%d B%d dBm, margins %s, the VFO blocks unchanged' % (dbm(0), dbm(1), margins))

u.mem_write(addr('gVFO_RSSI'), struct.pack('<2h', 0, 160)); draw(); shot('not_measured')
u.mem_write(addr('gVFO_RSSI'), struct.pack('<2h', 90, 140)); draw()

# refresh twice a second: sent only when a level changed
stub('PAGER_Busy', lambda *a: ret(0))
blits.clear(); call('UI_MAIN_TimeSlice500ms', count=5000000); assert blits == [], blits
u.mem_write(addr('gVFO_RSSI'), struct.pack('<2h', 100, 140))
call('UI_MAIN_TimeSlice500ms', count=5000000); assert blits == [3], blits
assert page(3) != row and page(3) == draw()
for v in (0, 1):
    stub('APP_GetScanningVfo', lambda *a: ret(v)); assert not any(draw())
stub('APP_GetScanningVfo', lambda *a: ret(255)); assert any(draw())
print('PASS refresh: page 3 alone, only when a level changes; nothing during a scan')

put8(addr('gSetting_vfo_dbm'), 0); put8(addr('gCurrentFunction'), Q['rx']); plain = draw()
put8(addr('gSetting_vfo_dbm'), 1); assert draw() == plain and any(plain); shot('rx')
put8(addr('gCurrentFunction'), Q['fg'])
for mode in ('full', 'ml', 'single'):
    put8(eep + rxmode, Q[mode])
    put8(addr('gSetting_vfo_dbm'), 0); plain = draw()
    put8(addr('gSetting_vfo_dbm'), 1); assert draw() == plain, mode
    before = levels(); rssi[0] = 300
    if mode != 'single':
        loop()
    assert levels() == before
print('PASS hidden while receiving (the RX meter in its place), in FULL WATCH, ML WATCH and SINGLE')

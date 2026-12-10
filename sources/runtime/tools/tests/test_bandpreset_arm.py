"""Actual ARM: band presets on the band selection screen. 1 and 3 recall the
previous / next preset (four bits in each band memory's attributes: compander
and the two unused bits), 7 saves the checked bands into the shown preset, and
the title shows the preset while the checked bands are exactly its bands."""
from harness import *

fields = {'k1': 'KEY_1', 'k3': 'KEY_3', 'k4': 'KEY_4', 'k7': 'KEY_7', 'blist': 'BAND_LIST_SELECT',
          'be': 'offsetof(SpectrumSettings,bandEnabled)'}
probe = B / 'bandpreset_probe.c'
probe.write_text('#include <stddef.h>\n#include "' + str(ROOT / 'App/app/spectrum.c') +
                 '"\nconst unsigned bandpreset_layout[]={' + ','.join(fields.values()) + '};')
cmd = out[:]; cmd[cmd.index('-c') + 1] = str(probe); cmd[cmd.index('-o') + 1] = str(B / 'bandpreset_probe.o')
subprocess.run(cmd, cwd=c['directory'], check=True)
with open(B / 'bandpreset_probe.o', 'rb') as f:
    data = ELFFile(f).get_section_by_name('.rodata.bandpreset_layout').data()
Q = dict(zip(fields, struct.unpack('<%dI' % (len(data) // 4), data)))

FIRST, BANDS = MR_MAX - 30, 4
def word(bits):  # compander 3..4, unused_1 5, unused_2 6: a band's presets
    return (bits & 3) << 3 | (bits >> 2 & 1) << 5 | (bits >> 3 & 1) << 6
def bits_of(w):
    return (w >> 3 & 3) | (w >> 5 & 1) << 2 | (w >> 6 & 1) << 3
presets = [0b0001, 0b0011, 0b0010, 0b0000]  # band 0: P1; band 1: P1+P2; band 2: P2; band 3: none
words = {FIRST + i: word(b) | 0x0700 | 2 for i, b in enumerate(presets)}  # a scan list and a band number stay
writes = []
def get_attr(ch, *a):
    u.mem_write(0x20005000, struct.pack('<H', words[ch]))
    ret(0x20005000)
def get8(a): return u.mem_read(a, 1)[0]
def set_attr(ch, p, *a):  # like MR_SetChannelAttributes: only a changed attribute reaches the flash
    w = struct.unpack('<H', bytes(u.mem_read(p, 2)))[0]
    if w != words[ch]:
        writes.append(ch)
    words[ch] = w
    ret()
stub('MR_GetChannelAttributes', get_attr)
stub('MR_SetChannelAttributes', set_attr)
for f in ['ST7565_BlitFullScreen', 'ST7565_BlitStatusLine', 'ST7565_BlitLine', 'SYSTEM_DelayMs']:
    stub(f, lambda *a: ret())
titles = []
stub('DrawListTitle', lambda t, cnt, *a: titles.append(bytes(u.mem_read(cnt, 16)).split(b'\0')[0]))
stub('UI_DrawText5x5', lambda *a: ret())

put8(addr('bandCount'), BANDS)
for i in range(BANDS):
    put16(addr('bandChannels') + 2 * i, FIRST + i)
put8(addr('currentState'), Q['blist']); put8(addr('bandPreset'), 0)
put8(addr('bandListSelectedIndex'), 0); put32(addr('bandListScrollOffset'), 0)
BE = addr('settings') + Q['be']
def checked():
    return [i for i in range(BANDS) if u.mem_read(BE + i, 1)[0]]
def press(key):
    assert call('APP_NativeBegin', 8)  # NATIVE_LISTS
    call('HandleKeyBandList', key, count=5000000)
    call('APP_NativeEnd')
def title():
    titles.clear()
    assert call('APP_NativeBegin', 8)
    call('RenderBandSelectNative', count=50000000)
    call('APP_NativeEnd')
    return titles[-1]

press(Q['k3']); assert checked() == [1, 2] and get8(addr('bandPreset')) == 1, checked()   # P2: bands 1, 2
assert title() == b'P2 2/4', title()
press(Q['k1']); assert checked() == [0, 1] and get8(addr('bandPreset')) == 0              # P1: bands 0, 1
assert title() == b'P1 2/4', title()
press(Q['k1']); assert checked() == [] and get8(addr('bandPreset')) == 3                  # back round: P4, empty
assert title() == b'0/4', title()                                                           # an empty preset is not shown
press(Q['k3']); assert checked() == [0, 1] and get8(addr('bandPreset')) == 0
put8(BE + 2, 1)                                                                            # check band 2 by hand
assert checked() == [0, 1, 2] and title() == b'3/4', title()                                # no longer P1
press(Q['k7'])                                                                              # save into P1
assert [bits_of(words[FIRST + i]) for i in range(BANDS)] == [0b0001, 0b0011, 0b0011, 0b0000], words
assert all(words[FIRST + i] & 0x0707 == 0x0702 for i in range(BANDS)), 'list, band and the rest stay'
assert writes == [FIRST + 2], writes                                                       # only the changed attribute is written
assert title() == b'P1 3/4', title()
print('PASS band presets: 1/3 recall (wrapping), the title shows the preset when the checks match it, 7 saves bit p only')

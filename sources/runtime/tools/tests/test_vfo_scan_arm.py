"""Actual ARM: the VFO scans run in Spectre's engine. A frequency scan goes up
from the VFO and back to the start past the end, on the 8.33 kHz grid without
drift; only the scanned VFO is redrawn; every rise is confirmed against the
squelch; a new scan is initialised before NO CH / LIST; the History from the VFO
never writes Spectre's settings; the scans' message; Spectre's list scan."""
from harness import *

fields = {'sf': 'offsetof(ScanInfo,f)', 'ss': 'offsetof(ScanInfo,scanStep)', 'si': 'offsetof(ScanInfo,i)'}
probe = B / 'vfoscan_probe.c'
probe.write_text('#include <stddef.h>\n#include "' + str(ROOT / 'App/app/spectrum.c') +
                 '"\nconst unsigned vfoscan_layout[]={' + ','.join(fields.values()) + '};')
cmd = out[:]; cmd[cmd.index('-c') + 1] = str(probe); cmd[cmd.index('-o') + 1] = str(B / 'vfoscan_probe.o')
subprocess.run(cmd, cwd=c['directory'], check=True)
with open(B / 'vfoscan_probe.o', 'rb') as f:
    data = ELFFile(f).get_section_by_name('.rodata.vfoscan_layout').data()
Q = dict(zip(fields, struct.unpack('<%dI' % (len(data) // 4), data)))
for f in ['ST7565_BlitFullScreen', 'ST7565_BlitStatusLine', 'ST7565_BlitLine', 'SYSTEM_DelayMs']:
    stub(f, lambda *a: ret())

# A frequency scan goes back to its start after its end.
SI = addr('scanInfo')
put8(addr('vfoScan'), 1); put8(addr('vfoRangeSession'), 1); put8(addr('scanEmpty'), 0)
put32(addr('RangeStart'), 14500000); put32(addr('RangeStop'), 14600000)
put32(SI + Q['sf'], 14500000); put32(SI + Q['ss'], 1250); put32(SI + Q['si'], 0)
def steps(count):
    seq = []
    for _ in range(count):
        call('NextScanStep', count=3000000); seq.append(get32(SI + Q['sf']))
    return seq
seq = steps(82)  # the first call starts the scan at 145.0000
assert seq[0] == 14500000 and seq[79:82] == [14598750, 14600000, 14500000], seq[78:]
put8(addr('vfoScan'), 0); put8(addr('vfoRangeSession'), 0)
print('PASS scan end: 145.9875, 146.0000, then back to 145.0000')

# While a VFO scan scans, only the scanned VFO is redrawn: title and frequency
# for a frequency scan, its block for a memory scan; whole frames at the
# start, during a reception and just after it.
modes = []
stub('UI_DisplayMain', lambda *a: (modes.append(u.mem_read(addr('gUiScanPartial'), 1)[0]), ret()))
stub('VfoScanSyncDisplay', lambda *a: ret())
put8(addr('vfoScan'), 1); put8(addr('vfoRangeSession'), 1); put8(addr('isListening'), 0)
put8(addr('vfoScanWholeFrame'), 1)
for _ in range(3):
    call('Render', count=5000000)
put8(addr('isListening'), 1); put8(addr('rxDisplayPending'), 1); call('Render', count=5000000)
put8(addr('isListening'), 0)
for _ in range(2):
    call('Render', count=5000000)
put8(addr('vfoRangeSession'), 0); call('Render', count=5000000)
assert modes == [0, 2, 2, 0, 0, 2, 1], modes
assert u.mem_read(addr('gUiScanPartial'), 1)[0] == 0
put8(addr('vfoScan'), 0)
print('PASS VFO scan display: only the scanned VFO while scanning, whole frames at start and around a reception')

# 8.33 kHz: each frequency from the scan start, on the 25/3 kHz grid (no drift).
put8(addr('vfoScan'), 1); put8(addr('vfoRangeSession'), 1); put8(addr('scanEmpty'), 0)
put32(addr('RangeStart'), 11797500); put32(addr('RangeStop'), 13700000)
put32(SI + Q['sf'], 11797500); put32(SI + Q['ss'], 833); put32(SI + Q['si'], 0)
seq = steps(2100)
assert seq[1:4] == [11798333, 11799167, 11800000], seq[:4]
assert seq[1299] == 12880000 and seq[2099] == 13546667, (seq[1299], seq[2099])  # 128.800, 135.46667

print('PASS 8.33 kHz: 117.98333, 117.99167, 118.00000 ... 128.80000, 135.46667: on the grid')

# Every rise is confirmed 10 ms later against the dBm squelch (no pre-check: AM
# envelopes dip, a first reading under the squelch must not lose the signal).
waits, readings = [], []
stub('SYSTEM_DelayMs', lambda ms, *a: (waits.append(ms), ret()))
stub('SYSTICK_DelayUs', lambda us, *a: (waits.append(us), ret()))  # SYSTEM_DelayMs may be inlined
stub('GetRssi', lambda *a: ret(readings.pop(0)))
put8(addr('vfoScan'), 1); put8(addr('vfoRangeSession'), 1); put8(addr('sentinelView'), 0)
put8(addr('historyListActive'), 0); put8(addr('isListening'), 0); put8(addr('gVfoScanSQL'), 40)  # -90 dBm
put32(SI + Q['sf'], 14550000)  # 145.5 MHz: -10 dB band correction, so raw 160 = -90 dBm
def rise(first, confirm):
    waits.clear(); readings[:] = [first, confirm]
    put8(addr('gIsPeak'), 0); put8(addr('rssiReferenceValid'), 1); u.mem_write(addr('previousRssi'), struct.pack('<h', 100))
    call('Measure', count=3000000)
    return bool(waits), u.mem_read(addr('gIsPeak'), 1)[0]
assert rise(140, 170) == (True, 1)   # -100 dBm in a dip, -85 dBm confirmed: a stop
assert rise(156, 162) == (True, 1)   # -92 dBm, within 3 dB: confirmed above the squelch
assert rise(156, 150) == (True, 0)   # confirmed under it: no stop
assert rise(170, 170) == (True, 1)   # a clear signal
put8(addr('gIsPeak'), 0); put8(addr('vfoScan'), 0); put8(addr('vfoRangeSession'), 0)
print('PASS squelch: every rise confirmed 10 ms later against SQLSCN')

# A stale "empty" from another session never keeps NO CH /
# LIST up: a new scan is initialised before the empty test.
for f in ['ST7565_BlitFullScreen', 'Render', 'RenderStatus', 'HandleUserInput', 'UpdateScan']:
    for k in list(sym):
        if k == f or k.startswith(f + '.'):
            stub(k, lambda *a: ret())
stub('GetRssi', lambda *a: ret(0x60))
a0 = addr('InitScan') if any(k.startswith('InitScan') for k in sym) else None
put8(addr('isInitialized'), 1); put8(addr('currentState'), 0); put8(addr('Spectrum_state'), 1)  # a range
put8(addr('historyListActive'), 0); put8(addr('SpectrumMonitor'), 0); put8(addr('vfoScan'), 0)
put8(addr('scanEmpty'), 1); put8(addr('newScanStart'), 1); put8(addr('historySession'), 0)
put32(addr('RangeStart'), 14400000); put32(addr('RangeStop'), 14600000)
call('Tick', count=20000000)
assert u.mem_read(addr('scanEmpty'), 1)[0] == 0 and u.mem_read(addr('newScanStart'), 1)[0] == 0
print('PASS a new scan is initialised before NO CH / LIST is decided')

# The History from the VFO never writes Spectre's settings (at power-on its
# lists are not loaded yet: a write would leave no list).
saved = []
for k in list(sym):
    if k.startswith('PY25Q16_WriteBuffer'):
        stub(k, lambda a, *x: (saved.append(hex(a)), ret()))
for flags in ({'historySession': 1}, {}):
    for f in ('historySession', 'scanListOnly', 'vfoRangeSession'):
        put8(addr(f), flags.get(f, 0))
    saved.clear(); call('SaveSettings', 0, count=5000000)
    assert bool(saved) == (not flags), (flags, saved)
put8(addr('historySession'), 0)
print('PASS Spectre settings: never written by the History from the VFO, written by Spectre')

# The VFO scans' message (BL ..., SKIPPED) lasts Spectre's popup time; 0 shows none.
P = addr('vfoPopup')
for ms, shown in ((0, False), (500, True)):
    u.mem_write(P, bytes(16)); u.mem_write(addr('vfoPopupMs'), struct.pack('<H', ms))
    T = 0x20005900; u.mem_write(T, b'SKIPPED\0')
    call('VfoScanPopup', T, count=100000)
    assert (u.mem_read(P, 1)[0] != 0) == shown, ms
end = get32(addr('vfoPopupEnd')) - get32(addr('gGlobalSysTickCounter'))
assert end == 50, end  # 500 ms in 10 ms ticks
print('PASS VFO scan message: Spectre popup time, none at 0')

# The message is drawn once; the screen stays still for its time, a new
# reception cancels it with a whole frame, its end redraws the whole screen.
shown_popups = []
for k in list(sym):
    if k == 'Render' or k.startswith('Render.'):
        handlers.pop(sym[k] & ~1, None)  # the real Render again (stubbed by the Tick test above)
stub('UI_DisplayPopup', lambda p, *a: (shown_popups.append(bytes(u.mem_read(p, 12)).split(b'\0')[0]), ret()))
put8(addr('vfoScan'), 1); put8(addr('vfoRangeSession'), 1); put8(addr('isListening'), 0)
put8(addr('rxDisplayPending'), 0); put8(addr('vfoScanWholeFrame'), 0); modes.clear()
call('VfoScanPopup', T, count=100000)
assert shown_popups == [b'SKIPPED']
call('Render', count=5000000); call('Render', count=5000000)
assert not modes and u.mem_read(P, 1)[0]                  # still, while it is shown
put8(addr('isListening'), 1); put8(addr('rxDisplayPending'), 1)
call('Render', count=5000000)
assert modes == [0] and not u.mem_read(P, 1)[0]            # a reception: cancelled, whole frame
put8(addr('isListening'), 0); modes.clear()
call('VfoScanPopup', T, count=100000)
put32(addr('gGlobalSysTickCounter'), get32(addr('vfoPopupEnd')) + 1)
call('Render', count=5000000)
assert modes == [0] and not u.mem_read(P, 1)[0]            # its end: the whole screen again
put8(addr('vfoScan'), 0); put8(addr('vfoRangeSession'), 0)
print('PASS VFO scan message: drawn once, still screen, a reception or its end redraws it all')

# Spectre list scan: the members are noted once, each step reads that table.
ATTR = 0x008000 if K1 else 0x1FE000
FAR = 900 if K1 else 3000  # a scattered member, inside the edition's memories
members = {5: 2, 100: 2, FAR: 2, 7: 0, FAR - 100: 3}
for ch in range(MR_MAX - 30):
    f = 14500000 + ch * 1250 if ch in members else 0xFFFFFFFF
    flash[CH_BASE + 16 * ch:CH_BASE + 16 * ch + 4] = struct.pack('<I', f)
    flash[ATTR + 2 * ch:ATTR + 2 * ch + 2] = struct.pack('<H', (members.get(ch, 0) << 8) if ch in members else 0xFFFF)
put8(addr('vfoScan'), 0); put8(addr('scanListOnly'), 0); put8(addr('Spectrum_state'), 0)
for k in list(sym):
    if k.startswith(('ScanListVisible', 'BuildActivityLists', 'Spectrum_Prepare_Tx')):
        stub(k, lambda *a: ret(1))
f5 = {'lists': 'offsetof(SpectrumSettings,scanListEnabled)'}
probe.write_text('#include <stddef.h>\n#include "' + str(ROOT / 'App/app/spectrum.c') +
                 '"\nconst unsigned vfoscan_layout[]={' + ','.join(f5.values()) + '};')
subprocess.run(cmd, cwd=c['directory'], check=True)
with open(B / 'vfoscan_probe.o', 'rb') as fh:
    data = ELFFile(fh).get_section_by_name('.rodata.vfoscan_layout').data()
Q.update(zip(f5, struct.unpack('<%dI' % (len(data) // 4), data)))
L = addr('settings') + Q['lists']
reads = [0]
def rd3(a, p, n, *x):
    reads[0] += 1; rd(a, p, n)
for k in ['PY25Q16_ReadBuffer', 'PY25Q16_ReadBufferSafe']:
    stub(k, rd3)
def scan(enabled):
    u.mem_write(L, bytes(1 if i + 1 in enabled else 0 for i in range(25)))
    call('LoadActiveScanFrequencies', count=200000000)
    seq, ch = [], 0
    reads[0] = 0
    for _ in range(4):
        ch = call('GetNextChannelInSelectedScanLists', ch, 1, count=5000000) & 0xFFFF; seq.append(ch)
    return seq, reads[0]
seq, n = scan({2})
assert seq == [5, 100, FAR, 5] and n <= 4, (seq, n)        # list 2, at most one read per step
seq, n = scan(set())
assert seq == [7, 7, 7, 7] and n <= 4, (seq, n)             # no list: the unlisted memory, as fast
print('PASS list scan: members noted once, steps read the table (list 2, or none checked)')

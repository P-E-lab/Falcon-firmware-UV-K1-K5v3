"""Actual ARM: POCSAG on the VFO (app/pager.c, module "fm"). The BK4829's FSK
modem is played by a stub: after its sync interrupt, its FIFO hands over the
transmission's words (each codeword two words, the first air byte low; the
sync codeword between two batches; noise after the transmission's end), at
1200 Bd. The decoder reads them as they fall due, decodes the batches into the
POCSAG journal and, at the end, beeps twice (800 Hz, 40 ms) and marks the page
unread. Alphanumeric and numeric pages, two pages in one transmission, the
other polarity, a page split over two modem frames, bit errors corrected."""
import random
import struct
from harness import *

SECTOR, BASE = 0x1000, 0x182000
NATIVE_FM = 4
OP_FRAME, OP_SYNC, OP_END = 0, 1, 2
SYNC, IDLE, GEN = 0x7CD215D8, 0x7A89C197, 0x769
NUMERIC = '0123456789.U -]['  # Ferrite's (multimon-ng's)


def program(a, p, n, *unused):
    data = u.mem_read(p, n)
    for i in range(n):
        flash[a + i] &= data[i]
    ret()


def erase(a, *unused):
    a -= a % SECTOR
    flash[a:a + SECTOR] = b'\xff' * SECTOR
    ret()


fifo, beeps, writes = [], [], []


def read_reg(reg, *unused):
    ret((fifo.pop(0) if fifo else 0) if reg == 0x5F else 160 if reg == 0x67 else 0)  # REG_67 160: -80 dBm


stub('PY25Q16_ProgramRaw', program)
stub('PY25Q16_EraseRaw', erase)
stub('BK4819_ReadRegister', read_reg)
stub('BK4819_WriteRegister', lambda r, v, *a: (writes.append((r, v)), ret()))
stub('BK4819_PlayToneRaw', lambda f, ms, *a: (beeps.append((f, ms)), ret()))
for f in ['BK4819_PrepareToPlayTone', 'SYSTEM_DelayMs', 'GPIO_EnableAudioPath', 'GPIO_DisableAudioPath',
          'BACKLIGHT_TurnOn', 'ST7565_BlitStatusLine', 'ST7565_BlitFullScreen']:
    if f in sym or any(k.startswith(f + '.') for k in sym):
        stub(f, lambda *a: ret())
stub('BK4819_GetRSSI_dBm', lambda *a: ret(0xFFFFFFB0))  # -80 dBm

PG, TICK, UNREAD = addr('pg'), addr('gGlobalSysTickCounter'), addr('gPagerUnread')
PGSIZE = 64  # pg: up to afLooks (app/pager.c)


# ---- a POCSAG transmitter ----
def bch(data21):
    r = data21 << 10
    for i in range(30, 9, -1):
        if r & (1 << i):
            r ^= GEN << (i - 10)
    cw = (data21 << 10 | r) << 1
    return cw | bin(cw).count('1') & 1


def address(ric, func):
    return bch((ric >> 3) << 2 | func)


def message(bits20):
    return bch(1 << 20 | bits20)


def page_words(ric, func, text, numeric=False):
    bits = []
    for c in text:
        v = NUMERIC.index(c) if numeric else ord(c)
        bits += [(v >> i) & 1 for i in range(4 if numeric else 7)]
    while len(bits) % 20:  # numeric pads with spaces (0xC, LSB first 0011), text with zeros
        bits.append((0xC >> (len(bits) % 4)) & 1 if numeric else 0)
    words = []
    for k in range(0, len(bits), 20):
        v = 0
        for b in bits[k:k + 20]:
            v = v << 1 | b
        words.append(message(v))
    return [address(ric, func)] + words


def transmission(pages):
    """Codewords after the first sync: batches of 16 (each address in its frame), syncs between them."""
    cws = []
    for ric, func, text, numeric in pages:
        frame = ric & 7
        while len(cws) % 16 != 2 * frame:
            cws.append(IDLE)
        cws += page_words(ric, func, text, numeric)
    cws.append(IDLE)
    while len(cws) % 16:
        cws.append(IDLE)
    out = []
    for i in range(0, len(cws), 16):
        if i:
            out.append(SYNC)
        out += cws[i:i + 16]
    return out


def to_fifo(cws, invert=False):
    w = []
    for cw in cws:
        if invert:
            cw ^= 0xFFFFFFFF
        b = cw.to_bytes(4, 'big')  # first byte off the air first
        w += [b[0] | b[1] << 8, b[2] | b[3] << 8]
    return w


def run(op):
    assert call('APP_NativeBegin', NATIVE_FM)
    call('PAGER_RunNative', op, count=50000000)
    call('APP_NativeEnd')


CLOCK = [1000]


def receive(words, t0=None):
    """The modem's sync, then the words read as they fall due, then the end. Each transmission 610 s after
    the last unless t0 is given: the same page again is then no repeat."""
    if t0 is None:
        CLOCK[0] += 61000
        t0 = CLOCK[0]
    fifo[:] = words + [random.getrandbits(16) for _ in range(80)]
    beeps.clear()
    put8(UNREAD, 0)
    u.mem_write(PG, bytes([1, 1, 0, 0, 0, 0, 0, 0]))  # want, hw: a POCSAG VFO, the modem set up
    put32(PG + 24, 17351250)                    # freq
    put16(PG + 28, 41)                          # channel
    put32(TICK, t0)
    run(OP_SYNC)
    t = t0
    while struct.unpack('<H', u.mem_read(PG + 8, 2))[0] and t < t0 + 3000:  # left
        t += 1
        put32(TICK, t)
        run(OP_FRAME)
    put32(TICK, t + 130)
    run(OP_END)
    return t - t0


def newest(n=1):
    out, a = [], call('PLOG_Prev', 0, count=20000000)
    while a and len(out) < n:
        r = call('PLOG_Read', a, 0x20003C00, 1024)
        if r < 0x80000000:
            d = bytes(u.mem_read(0x20003C00, r))
            ric, t, freq, rssi, ch, func, pad, chars = struct.unpack_from('<IIIhHBBH', d)
            out.append((ric, func, d[20:20 + chars].decode(), freq, rssi, ch))
        a = call('PLOG_Prev', a, count=20000000)
    return out


random.seed(7)
TEXT = 'ALERTE CO RUE HAUTE 14H, VSAV 2 EN ROUTE'
ticks = receive(to_fifo(transmission([(1234567, 3, TEXT, False)])))
p = newest()
assert p == [(1234567, 3, TEXT, 17351250, -80, 41)], p
assert beeps == [(800, 40), (800, 40)] and u.mem_read(UNREAD, 1)[0] == 1, beeps
print('PASS an alphanumeric page: journal (RIC, function, text, frequency, RSSI, channel), '
      'two beeps 800 Hz 40 ms, unread; frame over after %d ticks' % ticks, flush=True)

receive(to_fifo(transmission([(1234567, 3, TEXT, False)]), invert=True))
assert newest()[0][:3] == (1234567, 3, TEXT), newest()
print('PASS the other polarity (idle codewords tell it)', flush=True)

receive(to_fifo(transmission([(42, 0, '0612345678', True), (2097151, 2, 'SECOND PAGE', False)])))
got = [x[:3] for x in newest(2)]
assert got == [(2097151, 2, 'SECOND PAGE'), (42, 0, '0612345678')], got
print('PASS a numeric page and an alphanumeric one in the same transmission', flush=True)

cws = transmission([(777, 3, 'BIT ERRORS ARE CORRECTED BY THE BCH CODE', False)])
for i in (1, 5, 9):
    cws[i] ^= 1 << (3 + i)  # one wrong bit in three codewords
receive(to_fifo(cws))
assert newest()[0][:3] == (777, 3, 'BIT ERRORS ARE CORRECTED BY THE BCH CODE'), newest()
print('PASS one wrong bit per codeword corrected', flush=True)

cws = transmission([(778, 3, 'TWO BIT ERRORS IN EVERY CODEWORD, ADDRESS TOO', False)])
for i in range(len(cws)):
    if cws[i] != SYNC:
        a, b = random.sample(range(32), 2)
        cws[i] ^= 1 << a | 1 << b  # two wrong bits everywhere, parity bit included
receive(to_fifo(cws))
assert newest()[0][:3] == (778, 3, 'TWO BIT ERRORS IN EVERY CODEWORD, ADDRESS TOO'), newest()
print('PASS two wrong bits per codeword corrected (Ferrite\'s BCH), the address\'s too', flush=True)

before = newest(1)[0]
receive([random.getrandbits(16) for _ in range(80)])
got = newest(3)
assert before in got[:2], got  # one batch read at most: the frame over at the first missing sync
print('PASS noise after a false sync: read no further than its first batch (as Ferrite, whose first '
      'batch\'s codewords may make a page: the modem\'s sync wants a preamble first)', flush=True)

# ---- function 0 with 7-bit text behind it (POCSAG RX 0.9's choice) ----
for ric, text in [(332450, 'CAVSAV sur VTUB'), (337265, 'CODB sur VTUB'), (338909, 'EQID sur VTUB')]:
    receive(to_fifo(transmission([(ric, 0, text, False)])))
    assert newest()[0][:3] == (ric, 0, text), newest()
print('PASS function 0 carrying text: read as text (the three pages POCSAG RX 0.9 observed)', flush=True)

for digits in ['0612345678', '0145 67-89', '112 18 15 17', '0151-234.56']:
    receive(to_fifo(transmission([(340000, 0, digits, True)])))
    assert newest()[0][:3] == (340000, 0, digits), (digits, newest())
print('PASS real function-0 digits stay digits', flush=True)

TXT = 'INCENDIE VEHICULE SUR AUTOROUTE SORTIE NORD'
cws = transmission([(1234560, 0, TXT, False)])
cws[3] ^= 0b10101 << 12  # three wrong bits: a codeword lost inside the text (characters 5 to 8)
receive(to_fifo(cws))
got = newest()[0]
assert got[:2] == (1234560, 0) and got[2].startswith(TXT[:5]) and got[2].endswith(TXT[9:]), got
print('PASS function-0 text with a lost codeword: text, the codeword\'s bits kept as they came', flush=True)

receive(to_fifo(transmission([(1234561, 0, 'THE QUICK BROWN FOX\x04\0\0', False)])))
assert newest()[0][:3] == (1234561, 0, 'THE QUICK BROWN FOX'), newest()
receive(to_fifo(transmission([(1234562, 3, 'OK', False)])))
assert newest()[0][:3] == (1234562, 3, 'OK'), newest()
print('PASS Ferrite\'s DEC-4.1 cases: function-0 text padded with EOT and NUL, a short function-3 text',
      flush=True)

cws = transmission([(1234563, 3, 'FADE AT THE END', False)])
k = 2 * (1234563 & 7) + len(page_words(1234563, 3, 'FADE AT THE END'))  # the idle codeword after it
assert cws[k] == IDLE and cws[k + 1] == IDLE
cws[k] ^= 0b10101; cws[k + 1] ^= 0b10101 << 7  # two lost codewords before the next idle one
receive(to_fifo(cws))
assert newest()[0][:3] == (1234563, 3, 'FADE AT THE END'), newest()
print('PASS bad codewords at a page\'s end dropped', flush=True)

before = call('PLOG_Prev', 0, count=20000000)
receive(to_fifo(transmission([(1234564, 1, '', False)])))
receive(to_fifo(transmission([(1234565, 3, ' -.,;', False)])))
assert call('PLOG_Prev', 0, count=20000000) == before and beeps == []
print('PASS a tone-only page, a page without a letter or digit: not shown, no beep (Ferrite\'s DEC-4.2)',
      flush=True)

receive(to_fifo(transmission([(1234566, 3, 'SENT TWICE', False)])))
before = call('PLOG_Prev', 0, count=20000000)
receive(to_fifo(transmission([(1234566, 3, 'SENT TWICE', False)])), t0=CLOCK[0] + 30000)  # 5 min later
assert call('PLOG_Prev', 0, count=20000000) == before and beeps == []
receive(to_fifo(transmission([(1234566, 2, 'SENT TWICE', False)])), t0=CLOCK[0] + 31000)
assert newest()[0][:3] == (1234566, 2, 'SENT TWICE')
print('PASS the same page within 10 minutes not shown again; another function is another page (DEC-4.3)',
      flush=True)

receive(to_fifo(transmission([(1234567, 3, TEXT, False), (42, 0, '0612345678', True)])))
assert [x[:3] for x in newest(2)] == [(42, 0, '0612345678'), (1234567, 3, TEXT)], newest(2)
print('PASS function 3 text unchanged next to function-0 digits', flush=True)

# ---- Ferrite 0.9.10's DEC-4.4: a busy network's batch with no idle codeword, after a frame of either way up ----
BUSY = 'TEMPERATURE ALERT: FRIDGE 3 AT 20.3C'
busy = [address(2012512 + f, 3) for f in range(6) for _ in (0, 1)] + page_words(1313022, 2, BUSY)
while len(busy) % 16:
    busy.append(IDLE)
busy_tx = []
for i in range(0, len(busy), 16):
    busy_tx += ([SYNC] if i else []) + busy[i:i + 16]
assert IDLE not in busy[:16]  # the first batch: no idle codeword
for before, inv in [(True, False), (False, True), (False, False), (True, True)]:
    receive(to_fifo([IDLE] * 16, invert=before))  # another transmission first, the other way up or not
    first = call('PLOG_Prev', 0, count=20000000)
    receive(to_fifo(busy_tx, invert=inv))
    got = newest(3)
    assert got[0][:3] == (1313022, 2, BUSY), (before, inv, got)
    assert call('PLOG_Prev', got[0] and call('PLOG_Prev', 0, count=20000000), count=20000000) == first, (before, inv, got)
print('PASS a busy batch with no idle codeword, either way up after a frame of the other: the text page '
      'once, no repeated "message" (each batch the way up its sync shows, DEC-4.4)', flush=True)

LONG = 'X' * 30 + ' THE END'
words = to_fifo(transmission([(1000, 3, LONG, False)]))
receive(words)
assert newest()[0][2] == LONG
print('PASS a page over several batches', flush=True)

# ---- the chip's registers as the modem leaves them: FMessage relies on the chip's own sync word ----
chip = {0x5A: 0x1234, 0x5B: 0x5678, 0x5E: 0x3204,  # an app's leftovers: FMessage's FIFO thresholds
        0x2B: 0x0000, 0x28: 0x0B40, 0x73: 0x4681}  # the voice set-up RADIO_SetupRegisters writes for FM
BOOT = (0x85CF, 0xAB45, 0x0101)  # the chip's own values, as BK4819_Init reads them after the reset
u.mem_write(addr('gBK4819_FskBoot'), struct.pack('<3H', *BOOT))
gpio = []


def model_read(reg, *unused):
    ret((fifo.pop(0) if fifo else 0) if reg == 0x5F else chip.get(reg, 0))


def model_write(reg, value, *unused):
    chip[reg] = value
    ret()


stub('BK4819_ReadRegister', model_read)
stub('BK4819_WriteRegister', model_write)
stub('BK4819_ToggleGpioOut', lambda pin, on, *a: (gpio.append((pin, on)), ret()))
FOREGROUND = 0
u.mem_write(PG, b'\0' * PGSIZE)
put8(PG + 0, 1)  # want: a POCSAG VFO, the modem not set up yet
put8(addr('gCurrentFunction'), FOREGROUND)
put32(TICK, 5000)
call('PAGER_Tick', count=5000000)
assert chip[0x5A] == 0x7CD2 and chip[0x5B] == 0x15D8 and chip[0x58] == 0x00C1, chip
assert chip[0x5E] == BOOT[2], hex(chip[0x5E])  # FMessage's thresholds replaced by the chip's own
assert u.mem_read(PG + 1, 1)[0] == 1  # hw
assert (chip[0x2B], chip[0x28], chip[0x73]) == (0x0500, 0x0A40, 0x4691), chip  # data: Ferrite's pager chip
put8(PG + 4, 1)  # rearm, as after the double beep
call('PAGER_Tick', count=5000000)
assert chip[0x5A] == 0x7CD2 and chip[0x58] == 0x00C1
call('PAGER_Stop', count=5000000)  # before an app (FMessage), TX or Spectre
assert (chip[0x5A], chip[0x5B], chip[0x5E], chip[0x58], chip[0x70]) == BOOT + (0, 0), chip
assert (chip[0x2B], chip[0x28], chip[0x73]) == (0x0000, 0x0B40, 0x4681), chip  # the voice set-up back
print('PASS the modem set up (the chip\'s own FIFO thresholds, not an app\'s) with the receive set-up for '
      'data (REG_2B high-pass and de-emphasis off, noise gate off, AFC off), set up again after a beep, then '
      'stopped: the chip\'s own sync word and thresholds, the voice set-up given back', flush=True)

# after an app (PAGER_Reset): the first arm and stop still give the chip's own values back
chip.update({0x5A: 0xAAAA, 0x5B: 0xAAAA, 0x5E: 0x3204})  # a TX app and FMessage leftovers
u.mem_write(PG, b'\0' * PGSIZE)  # PAGER_Reset (inlined after the app's return)
put8(PG + 0, 1)
call('PAGER_Tick', count=5000000)
assert chip[0x5E] == BOOT[2]
call('PAGER_Stop', count=5000000)
assert (chip[0x5A], chip[0x5B], chip[0x5E]) == BOOT, chip
call('BK4819_RestoreFsk', count=5000000)
assert (chip[0x5A], chip[0x5B], chip[0x5E]) == BOOT
print('PASS after an app the chip\'s own sync word and thresholds, never an app\'s nor 0', flush=True)

# the unread flash: 100 ms a second on the main screen
put8(UNREAD, 1)
gpio.clear()
for t in range(6000, 6200):
    put32(TICK, t)
    call('PAGER_Tick', count=5000000)
ons = [on for pin, on in gpio]
assert ons.count(1) == 2 and ons.count(0) == 2, gpio  # two flashes in 2 s
put8(UNREAD, 0)
call('PAGER_Tick', count=5000000)
print('PASS the green LED flashes 100 ms a second while a page is unread', flush=True)

# BK4819_Init (boot, Spectre): after the reset it reads the chip's own sync word and FIFO thresholds
chip.update({0x5A: 0x85CF, 0x5B: 0xAB45, 0x5E: 0x0707})
u.mem_write(addr('gBK4819_FskBoot'), b'\0' * 6)
call('BK4819_Init', count=20000000)
assert struct.unpack('<3H', u.mem_read(addr('gBK4819_FskBoot'), 6)) == (0x85CF, 0xAB45, 0x0707)
print('PASS BK4819_Init keeps the chip\'s own REG_5A/5B/5E for the restores', flush=True)

# ---- the scan of the list POCSAG (long *) stops on one of its memories and leaves Spectre, its VFO
# on that memory, handed over (PAGER_HandOff) before RADIO_SetupRegisters, which calls PAGER_Setup.
# The main loop then receives it as on a VFO (interrupts from CheckRadioInterrupts: PAGER_Irq) and
# PAGER_Tick gives it back once the transmission is over and the squelch closed (app.c then starts
# the scan again). ML WATCH scans the list POCSAG as any other list: no pager there. ----
POCSAG_LIST, DUAL, ML, RECEIVE = 5, 1, 3, 4
chip[0x67] = 160  # REG_67: -80 dBm
u.mem_write(addr('gListName') + (POCSAG_LIST - 1) * 7, b'POCSAG\0')
call('RADIO_InitInfo', eep + vfooff + vfosize, 10, 44600625)  # VFO B: PMR (channel 10)
vfo = eep + vfooff  # VFO A: the POCSAG memory the scan stopped on
call('RADIO_InitInfo', vfo, 41, 17351250)
put32(addr('gRxVfo'), vfo)
RXVFO = addr('gRxVfo')
put8(eep + rxmode, ML)
put8(addr('gCurrentFunction'), FOREGROUND)
u.mem_write(PG, b'\0' * PGSIZE)
chip[0x58] = 0x1111
attrs[41] = POCSAG_LIST << 8
assert call('PAGER_Memory', 41) == 1 and call('PAGER_Memory', 42) == 0
call('RADIO_SetupRegisters', 1, count=50000000)
assert u.mem_read(PG, 1)[0] == 0  # ML WATCH: no VFO pager
put8(eep + rxmode, DUAL)
put32(RXVFO, vfo)
put32(TICK, 20000)
put8(PG + 7, 1); put32(PG + 40, 20000)  # PAGER_HandOff (inlined in Spectre): handoff, handoffAt
call('RADIO_SetupRegisters', 1, count=50000000)
assert u.mem_read(PG, 1)[0] == 1 and chip[0x3F] & 0x2002 == 0x2002, hex(chip[0x3F])  # the modem's interrupts
put32(TICK, 20001)
call('PAGER_Tick', count=50000000)
assert u.mem_read(PG, 2) == b'\x01\x01' and chip[0x58] == 0x00C1  # the modem set up at once
assert (chip[0x2B], chip[0x73] & 0x10) == (0x0500, 0x10), chip  # over RADIO_SetupRegisters' voice set-up
snap = bytes(u.mem_read(PG, PGSIZE))
call('APP_StartListening', RECEIVE, count=50000000)  # the squelch opens: RADIO_SetModulation's voice set-up
assert (chip[0x2B], chip[0x73] & 0x10) == (0x0000, 0), chip
call('PAGER_Tick', count=50000000)
assert (chip[0x2B], chip[0x28] & 0x100, chip[0x73] & 0x10) == (0x0500, 0, 0x10), chip  # data again
put8(addr('gCurrentFunction'), FOREGROUND); u.mem_write(PG, snap)  # the tick's timing left out
print('PASS the squelch\'s opening (voice set-up written again, AFC on): the data set-up back at the next tick',
      flush=True)
assert chip[0x72] == 0x3065  # 1200 Bd first
# no sync yet: at 1200 until 550 ms after the handover (the carrier's age not known: taken as new), then
# 512 Bd, the memory kept 850 ms more for its 1125 ms preamble
t = 20002
while u.mem_read(PG + 7, 1)[0] and t < 20300:
    put8(addr('gDualVfoSchedule'), 1)
    put32(TICK, t)
    call('PAGER_Tick', count=50000000)
    assert get32(RXVFO) == vfo, t
    assert chip[0x72] == (0x3065 if t <= 20057 else 0x14A6), (t, hex(chip[0x72]))
    if t == 20100:
        assert u.mem_read(addr('gDualVfoSchedule'), 1)[0] == 0  # the main loop's dual watch held
    t += 1
assert 20141 <= t <= 20145, t  # given back (PAGER_HandedOff false): the scan free to start again
call('PAGER_Tick', count=50000000)
assert chip[0x72] == 0x3065  # the channel's speed again (none heard at 512)
print('PASS the POCSAG scan hands a memory over: the VFO pager set up at once with the data set-up, '
      'at 1200 Bd, at 512 from 550 ms after the handover, the memory kept 1.4 s, given back without '
      'a sync, back to 1200; none in ML WATCH', flush=True)

put32(RXVFO, vfo)
put32(TICK, 21000)
put8(PG + 7, 1); put32(PG + 40, 21000)  # handed over again
call('RADIO_SetupRegisters', 1, count=50000000)
def handed_page(t0, sync_at, ric, text, rate, func):
    put32(RXVFO, vfo)
    put32(TICK, t0)
    put8(PG + 7, 1); put32(PG + 40, t0)  # handed over
    put8(addr('gCurrentFunction'), FOREGROUND)
    put8(UNREAD, 0)
    call('RADIO_SetupRegisters', 1, count=50000000)
    for t in range(t0 + 1, sync_at):
        put32(TICK, t)
        call('PAGER_Tick', count=50000000)
    assert chip[0x72] == rate, hex(chip[0x72])  # the modem at the page's speed when its sync comes
    fifo[:] = to_fifo(transmission([(ric, 3, text, False)])) + [random.getrandbits(16) for _ in range(80)]
    beeps.clear()
    put8(addr('gCurrentFunction'), RECEIVE)  # the squelch open
    put32(TICK, sync_at)
    run(OP_SYNC)  # the modem's sync (PAGER_Irq, inlined in CheckRadioInterrupts)
    t = sync_at + 1
    while t < sync_at + 9000 and u.mem_read(PG + 7, 1)[0]:
        put32(TICK, t)
        if t == sync_at + 1 + 600:
            put8(addr('gCurrentFunction'), FOREGROUND)  # the carrier gone, the squelch closed
        call('PAGER_Tick', count=50000000)
        t += 1
    assert newest()[0] == (ric, func, text, 17351250, -80, 41), newest()
    assert beeps == [(800, 40), (800, 40)] and u.mem_read(UNREAD, 1)[0] == 1, beeps
    assert u.mem_read(PG + 7, 1)[0] == 0  # given back
    assert t > sync_at + 1 + 600  # not before the squelch closed
    return t


TXT_ML = 'POCSAG SCAN: PAGE ON A SCANNED MEMORY'
handed_page(21000, 21030, 765432, TXT_ML, 0x3065, 3)
print('PASS the page received as on a VFO into the journal, two beeps, then the memory given back '
      '(RADIO_SelectVfos, RADIO_SetupRegisters) and the scan free to start again', flush=True)

# ---- the same page to other RICs right after (radio: Ferrite 4, Falcon 1): the memory still held after the
# first page, the next transmission at 1200 must not meet a 512 try ----
def held_page(t, ric, text):
    fifo[:] = to_fifo(transmission([(ric, 3, text, False)])) + [random.getrandbits(16) for _ in range(80)]
    beeps.clear(); put8(addr('gCurrentFunction'), RECEIVE); put32(TICK, t); run(OP_SYNC)
    t0 = t
    while not beeps and t < t0 + 4000:
        t += 1; put32(TICK, t); call('PAGER_Tick', count=50000000)  # the carrier on all along
    assert beeps and newest()[0][:3] == (ric, 3, text), (newest()[0][:3], hex(chip[0x72]))
    return t
put32(RXVFO, vfo); put32(TICK, 23000)
put8(PG + 7, 1); put32(PG + 40, 23000)
put8(addr('gCurrentFunction'), FOREGROUND); put8(UNREAD, 0)
call('RADIO_SetupRegisters', 1, count=50000000)
for t in range(23001, 23030):
    put32(TICK, t); call('PAGER_Tick', count=50000000)
TXT_MULTI = 'FEU VEGETATION LIEU-DIT LES PINS'
t = held_page(23030, 1234001, TXT_MULTI)
for k in range(30):  # 300 ms later, the memory still held
    t += 1; put32(TICK, t); call('PAGER_Tick', count=50000000)
assert u.mem_read(PG + 7, 1)[0] == 1 and chip[0x72] == 0x3065, hex(chip[0x72])  # still at 1200
t = held_page(t + 1, 1234002, TXT_MULTI)
put8(addr('gCurrentFunction'), FOREGROUND)  # the carrier gone, the squelch closed
while u.mem_read(PG + 7, 1)[0] and t < 30000:  # given back once the squelch closed: the scan takes it again
    t += 1; put32(TICK, t); call('PAGER_Tick', count=50000000)
assert u.mem_read(PG + 7, 1)[0] == 0 and chip[0x72] == 0x3065, hex(chip[0x72])
t += 30; put32(TICK, t); put8(PG + 7, 1); put32(PG + 40, t)  # the scan's next stop on it
call('RADIO_SetupRegisters', 1, count=50000000)
for k in range(30):
    t += 1; put32(TICK, t); call('PAGER_Tick', count=50000000)
t = held_page(t + 1, 1234003, TXT_MULTI + ' 12')
put8(addr('gCurrentFunction'), FOREGROUND)
print('PASS the same page to other RICs right after, the memory still held: read at 1200 (no 512 try once '
      'a page came on the carrier), then given back, the next one on the next stop; each in the journal', flush=True)

# ---- 512 Bd: no sync at 1200, the other speed; the channel starts at 512 next time ----
TXT_512 = 'SDIS 512 BAUDS: FEU DE BROUSSAILLES'
t = handed_page(30000, 30100, 765433, TXT_512, 0x14A6, 3 | 0x80)
call('PAGER_Tick', count=50000000)
assert chip[0x72] == 0x14A6, hex(chip[0x72])  # given back, set up again: still the channel's 512
handed_page(40000, 40020, 765434, TXT_512 + ' 2', 0x14A6, 3 | 0x80)  # at 512 from the start
put8(addr('gCurrentFunction'), FOREGROUND)
t = handed_page(50000, 50100, 765435, 'BACK TO 1200', 0x3065, 3)  # at 512 first, no sync: 1200
call('PAGER_Tick', count=50000000)
assert chip[0x72] == 0x3065, hex(chip[0x72])  # its page came at 1200: the channel at 1200 again
print('PASS 512 Bd found by itself: no sync at 1200 550 ms after the carrier, the page read at 512 (words '
      'due 8/25 a tick, 2.8 s gap), marked 512 in the journal (func bit 7); the channel starts at 512 next '
      'time, and back at 1200 once a page comes at 1200', flush=True)

# ---- the speed heard, the squelch open: the RX audio on PA4 (app_af_capture_*) sampled at 9.6 kHz by TIM14's
# interrupt (PAGER_AfFeed, 96 samples between two ticks: the main loop never waits on it), POCSAG Scan's rate
# finder; the modem set to the preamble's rate, the 512 try held while nothing is heard ----
AF = {'mode': 'silent', 'ph': 0.0, 'bit': 0, 'opens': 0, 'closes': 0}
rnd = random.Random(7)


def af_value():
    m = AF['mode']
    v = 2048 + rnd.randint(-6, 6)  # a quiet carrier: little audio
    if m in ('1200', '512'):
        AF['ph'] += (1200 if m == '1200' else 512) / 9600
        if AF['ph'] >= 1:
            AF['ph'] -= 1
            AF['bit'] ^= 1
        v = 2048 + (350 if AF['bit'] else -350) + rnd.randint(-40, 40)
    elif m == 'noise':  # a voice or a noisy carrier
        v = 2048 + int(rnd.gauss(0, 300))
    return max(0, min(4095, v))


stub('app_af_capture_open', lambda *a: (AF.__setitem__('opens', AF['opens'] + 1), ret()))
stub('app_af_capture_close', lambda *a: (AF.__setitem__('closes', AF['closes'] + 1), ret()))
SLOWCH = addr('slowCh')


def tick(t):
    put32(TICK, t)
    call('PAGER_Tick', count=50000000)
    if u.mem_read(PG + 60, 1)[0]:  # pg.af: TIM14's interrupts until the next tick
        for _ in range(96):
            call('PAGER_AfFeed', af_value(), count=200000)


def heard(t0, plan, until):
    """The scan hands the memory over at t0, the squelch open at once; plan: [(tick, audio)]; the modem's
    speed at each tick returned."""
    u.mem_write(SLOWCH, bytes(8))  # no channel remembered at 512
    put32(RXVFO, vfo); put32(TICK, t0)
    put8(PG + 7, 1); put32(PG + 40, t0)
    put8(addr('gCurrentFunction'), FOREGROUND)
    call('RADIO_SetupRegisters', 1, count=50000000)
    put8(addr('gCurrentFunction'), RECEIVE)
    rates = {}
    for t in range(t0 + 1, until):
        for at, m in plan:
            if at <= t:
                AF['mode'] = m
        tick(t)
        rates[t] = chip[0x72]
    return rates


r = heard(60000, [(60000, 'silent'), (60100, '1200')], 60400)  # a carrier keyed 1 s before its preamble
assert all(v == 0x3065 for v in r.values()), [t for t, v in r.items() if v != 0x3065][:3]
assert 98 <= u.mem_read(PG + 61, 1)[0] <= 103 and u.mem_read(PG + 60, 1)[0] == 0, u.mem_read(PG + 61, 1)
assert AF['opens'] == AF['closes'] == 1, AF
print('PASS a carrier keyed 1 s before its 1200 Bd preamble, the squelch open: nothing heard, no 512 try; '
      'the preamble heard within 30 ms, the modem kept at 1200, the capture closed (the blind try at 550 ms '
      'read it at 512)', flush=True)

r = heard(61000, [(61000, 'silent'), (61020, '512')], 61200)
sw = min(t for t, v in r.items() if v == 0x14A6)
assert 61020 <= sw <= 61025 and all(v == 0x14A6 for t, v in r.items() if t >= sw), sw
assert AF['opens'] == AF['closes'] == 2, AF
print('PASS a 512 Bd preamble heard: the modem at 512 within %d ms of its start, not 550 ms after the carrier'
      % ((sw - 61020) * 10), flush=True)
put8(addr('gCurrentFunction'), FOREGROUND)
for t in range(61200, 61210):  # the carrier gone: back to the channel's 1200
    tick(t)
assert chip[0x72] == 0x3065 and AF['opens'] == AF['closes'], (hex(chip[0x72]), AF)

# the channel remembered at 512 (its page came at 512): the modem set up again in the preamble all the same
call('PAGER_Stop', count=50000000)
u.mem_write(SLOWCH, struct.pack('<H', 41 + 1))
put32(RXVFO, vfo); put32(TICK, 62200); put8(PG + 7, 1); put32(PG + 40, 62200)
put8(addr('gCurrentFunction'), FOREGROUND); AF['mode'] = 'silent'
call('RADIO_SetupRegisters', 1, count=50000000)
tick(62201)
assert chip[0x72] == 0x14A6  # at 512 from the start
chip[0x5A] = 0x1111  # marks the set-up made before the carrier
put8(addr('gCurrentFunction'), RECEIVE); AF['mode'] = '512'
for t in range(62202, 62230):
    tick(t)
assert chip[0x5A] == 0x7CD2 and chip[0x72] == 0x14A6, (hex(chip[0x5A]), hex(chip[0x72]))
print('PASS a channel remembered at 512: its preamble heard, the modem set up again in it', flush=True)
put8(addr('gCurrentFunction'), FOREGROUND)
call('PAGER_Stop', count=50000000)

r = heard(63000, [(63000, 'noise')], 63400)  # a voice: nothing heard for 1.3 s, then the 512 try
sw = [t for t, v in r.items() if v == 0x14A6]
assert sw and 63180 <= sw[0] <= 63190, sw[:1]
assert AF['opens'] == AF['closes'], AF
print('PASS the carrier gone, the channel\'s speed back and the capture closed; a voice or noise: no rate '
      'heard, the 512 try after %d ms (the rule without the audio)' % ((sw[0] - 63000) * 10), flush=True)

# the modem's sync while listening: the capture stopped before the module uses the room it shares
r = heard(64000, [(64000, 'silent')], 64020)
assert u.mem_read(PG + 60, 1)[0] == 1
fifo[:] = to_fifo(transmission([(765440, 3, 'SYNC WHILE LISTENING', False)])) + [random.getrandbits(16) for _ in range(80)]
call('PAGER_Irq', 0x0002, count=50000000)
assert u.mem_read(PG + 60, 1)[0] == 0 and AF['opens'] == AF['closes'], AF
fifo.clear()
put8(addr('gCurrentFunction'), FOREGROUND)
call('PAGER_Stop', count=50000000)
u.mem_write(SLOWCH, bytes(8))
print('PASS a sync while listening: the capture stopped first', flush=True)

# ---- the POCSAG scan, Spectre scanning: ML WATCH's rule (ba8db52), 3 dB over its own noise 3 looks in a row ----
FLOORS = 25
u.mem_write(addr('flChannel'), bytes(2 * FLOORS))  # PAGER_FloorReset (inlined in Spectre)
TICK = addr('gGlobalSysTickCounter')
now = [50000]
def feed(seq):  # the looks at which the scan stops, a look every 30 ms (14 memories)
    out = []
    for i, (ch, r) in enumerate(seq):
        now[0] += 3; put32(TICK, now[0])
        if call('PAGER_Carrier', ch, r, count=5000000):
            out.append(i)
    return out
noise = lambda ch, n: [(ch, 98 + k % 5) for k in range(n)]  # 98 to 102: average 100
assert feed(noise(41, 41) + [(41, 106)] * 3) == [43]                    # 3 dB, 3 looks in a row: a carrier
assert feed(noise(41, 30) + [(41, 107)] * 2 + [(41, 100)] + [(41, 107)] * 2 + [(41, 100)]) == []  # a dip: the run starts again
assert feed([(41, 109)] * 3) == [2]                                     # still on: a new run, 3 looks again
assert feed([(42, 200)]) == []                                          # another memory: its own noise first
assert feed(noise(43, 21) + [(43, 105)] * 60) == []                     # a carrier under the margin: never
assert feed([(43, 107)] * 3) == [2]                                     # its noise not lifted by it
assert feed([(44, 130)] * 8 + noise(44, 40) + [(44, 107)] * 3) == [50]  # a carrier while learning forgotten
assert 0 < len(feed(noise(47, 9) + [(47, 108)] * 200)) <= 8            # the noise up 4 dB for good: a few stops
for k in range(40):  # more memories than floors: still no carrier on a first look
    assert call('PAGER_Carrier', 100 + k, 150, count=5000000) == 0
# the list's first 25 memories watched, the others ignored: one past them no longer clears another's noise
u.mem_write(addr('flChannel'), bytes(2 * FLOORS))
assert feed([(200 + k, 100) for k in range(FLOORS)] * (LEARN_LOOKS := 9)) == []
seq = []
for n in range(3):
    seq += [(200 + k, 107) for k in range(FLOORS)] + [(200 + FLOORS + j, 107) for j in range(10)]
hits = feed(seq)
per = FLOORS + 10
assert len(hits) == FLOORS and all(h // per == 2 and h % per < FLOORS for h in hits), hits
print('PASS more memories in the list POCSAG than its 25: the first 25 the scan meets watched (each stops), '
      'the others ignored, none clearing another\'s noise', flush=True)
print('PASS POCSAG memories\' level in the scan, ML WATCH\'s rule: 3 dB over its own noise (a running average, '
      'looks over it left out) 3 looks in a row, a dip no carrier, a weak page never lifting its threshold, a '
      'carrier while learning forgotten, a lasting rise followed after a few stops', flush=True)


# ---- a channel of the list POCSAG is received wide with no sub-tone, as Ferrite's pager; others as set ----
import subprocess
fields = {'width': 'offsetof(VFO_Info_t,CHANNEL_BANDWIDTH)', 'ctype': 'offsetof(FREQ_Config_t,CodeType)',
          'code': 'offsetof(FREQ_Config_t,Code)', 'narrow': 'BK4819_FILTER_BW_NARROW',
          'wide': 'BK4819_FILTER_BW_WIDE', 'ctcss': 'CODE_TYPE_CONTINUOUS_TONE', 'dcs': 'CODE_TYPE_DIGITAL'}
lp = B / 'pager_layout_probe.c'
lp.write_text('#include <stddef.h>\n#include "' + str(ROOT / 'App/radio.h') + '"\n#include "' +
              str(ROOT / 'App/driver/bk4819.h') + '"\n#include "' + str(ROOT / 'App/dcs.h') +
              '"\nconst unsigned pager_layout[]={' + ','.join(fields.values()) + '};')
cmd = out[:]
cmd[cmd.index('-c') + 1] = str(lp)
cmd[cmd.index('-o') + 1] = str(B / 'pager_layout_probe.o')
subprocess.run(cmd, cwd=c['directory'], check=True)
with open(B / 'pager_layout_probe.o', 'rb') as f:
    data = ELFFile(f).get_section_by_name('.rodata.pager_layout').data()
Q = dict(zip(fields, struct.unpack('<%dI' % (len(data) // 4), data)))
CODE_OFF = 0
put8(eep + rxmode, 0)  # single watch
put8(addr('gCurrentFunction'), FOREGROUND)


def setup(channel, freq, width, ctype, code=8):
    call('RADIO_InitInfo', vfo, channel, freq)
    put8(vfo + Q['width'], width)
    put8(vfo + frx + Q['ctype'], ctype)
    put8(vfo + frx + Q['code'], code)
    put32(RXVFO, vfo)
    u.mem_write(PG, b'\0' * PGSIZE)
    chip.clear()
    chip[0x67] = 160
    call('RADIO_SetupRegisters', 1, count=50000000)
    return {r: chip.get(r) for r in (0x43, 0x07, 0x51, 0x3F)}, u.mem_read(addr('gCurrentCodeType'), 1)[0]


plain, ct0 = setup(41, 17351250, Q['wide'], CODE_OFF)
for ctype in (Q['ctcss'], Q['dcs']):
    got, ct = setup(41, 17351250, Q['narrow'], ctype)
    assert got == plain and ct == CODE_OFF == ct0, (hex(ctype), got, plain, ct)
assert plain[0x43] == 0x3028, plain  # the wide filter
pmr_off, _ = setup(10, 44600625, Q['narrow'], CODE_OFF)
pmr_tone, ct = setup(10, 44600625, Q['narrow'], Q['ctcss'])
assert pmr_tone[0x43] == pmr_off[0x43] == 0x4048 and ct == Q['ctcss'], (pmr_tone, ct)
assert pmr_tone[0x3F] != pmr_off[0x3F] or pmr_tone[0x07] != pmr_off[0x07], (pmr_tone, pmr_off)  # its tone
print('PASS a POCSAG memory set narrow with a CTCSS or DCS: received wide with no sub-tone (registers as '
      'a wide one with none); a PMR memory keeps its narrow filter and its CTCSS', flush=True)

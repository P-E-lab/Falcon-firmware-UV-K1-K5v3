"""Actual ARM: APRS in Falcon 5.0 (app/aprs.c and F4HWN v8's APRS.app). Bell 202
frames synthesised at 9.6 kHz go through the resident decoder:
  - with the app open (reception, ACK, beacon, digipeater): the app's stack stays
    clear of the RX buffers under it;
  - in the background: frames logged, a direct message acknowledged by the app
    loaded silently, only on the message's own frequency;
  - RX stops before anything else uses its buffers: Spectre, a VFO scan, the
    POCSAG pager, a transmission. No other code ever writes there meanwhile.
Each scenario runs in a process of its own, from the same radio."""
from harness import *
import collections
import math

_pool = Path(__file__).with_name("test_app_pool_arm.py")
exec(compile(_pool.read_text().split('before = bytes(flash[')[0], str(_pool), 'exec'))

DEC = 2264                                       # APRS_RAM_SIZE
FLOOR, SCRATCH, EBSS, TOP = addr('__app_stack_floor'), addr('__app_scratch_start'), addr('_ebss'), 0x20004000
OPT, CALL = 0xA1CE, 0xA1D0


# --- the frames --------------------------------------------------------------
def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
    return crc ^ 0xFFFF


def frame(src, info, path=(), dst='APZK5'):
    calls = [dst, src, *path]
    f = b''
    for i, c in enumerate(calls):
        call_, _, ssid = c.partition('-')
        f += bytes(ord(x) << 1 for x in call_.ljust(6)) + bytes([0x60 | int(ssid or 0) << 1 | (i == len(calls) - 1)])
    f += b'\x03\xf0' + info.encode()
    return f + struct.pack('<H', crc16(f))


def afsk(f):
    flag, bits, ones = [0, 1, 1, 1, 1, 1, 1, 0], [], 0
    for b in f:
        for i in range(8):
            bit = b >> i & 1
            bits.append(bit)
            ones = ones + 1 if bit else 0
            if ones == 5:
                bits.append(0)
                ones = 0
    out, phase, tone = [], 0., 1200
    for bit in flag * 40 + bits + flag * 3:
        if not bit:
            tone = 3400 - tone
        for _ in range(8):
            phase += 2 * math.pi * tone / 9600
            out.append(int(2048 + 500 * math.sin(phase)))
    return out + [2048] * 2000


POSITION = afsk(frame('F4HWN-7', '!4851.50N/00221.00E>Falcon test ' + 'x' * 200, ['WIDE1-1', 'WIDE2-1']))
MESSAGE = afsk(frame('F4HWN-7', ':F4ABC-7  :hello falcon{12', ['WIDE1-1']))
ACKED = afsk(frame('F4HWN-7', ':F4ABC-7  :ack07'))

# --- the radio ---------------------------------------------------------------
reg47 = [0]
stub('BK4819_ReadRegister', lambda r, *a: ret(reg47[0] << 8 if r == 0x47 else 0))
stub('BK4819_SetAF', lambda af, *a: (reg47.__setitem__(0, af), ret()))
for n in ['BACKLIGHT_TurnOn', 'BACKLIGHT_Update', 'ST7565_BlitStatusLine', 'ST7565_BlitLine', 'RADIO_SetupRegisters',
          'RADIO_SelectVfos', 'RADIO_ConfigureChannel', 'FUNCTION_Select', 'BOARD_ADC_GetBatteryInfo', 'SPI_WriteByte',
          'ST7565_FixInterfGlitch', 'SYSTICK_DelayUs', 'AUDIO_AudioPathOff', 'AUDIO_AudioPathOn', 'GPIO_IsPttPressed',
          'TX_freq_check', 'SerialConfigInProgress']:
    if any(k == n or k.startswith(n + '.') for k in sym):
        stub(n, lambda *a: ret(0))
for n in sym:
    if n.startswith(('BK4819_', 'BK1080_')) and addr(n) not in handlers:
        stub(n, lambda *a: ret(0))
tick = addr('gGlobalSysTickCounter')
stub('SYSTEM_DelayMs', lambda ms, *a: (put32(tick, get32(tick) + max(1, ms // 10)), ret()))
clock, systick = [0], [400000]
stub('app_cycles_raw', lambda *a: (clock.__setitem__(0, clock[0] + 4000 & 0xFFFFFFFF), ret(clock[0])))


def systick_read(uc, access, a, n, v, _):
    systick[0] = (systick[0] - 39000) % 480000
    uc.mem_write(a, struct.pack('<I', systick[0]))


put32(0xE000E014, 479999)
u.hook_add(UC_HOOK_MEM_READ, systick_read, begin=0xE000E018, end=0xE000E01B)
for n in ['gRxVfo', 'gTxVfo', 'gCurrentVfo']:
    put32(addr(n), eep + vfooff)
put32(eep + vfooff + prx, eep + vfooff)
put32(eep + vfooff + ptx, eep + vfooff)
put32(eep + vfooff, 14480000)
put8(addr('gBatteryDisplayLevel'), 5)
for f in ('app_tx_state', 'tx_permitted'):
    u.hook_add(UC_HOOK_CODE, lambda *a: put8(addr('gBatteryDisplayLevel'), 5), begin=addr(f), end=addr(f))



def overlay_sector(a, *_):                      # the loader's own sector write: the app's settings
    flash[a:a + 4096] = u.mem_read(0x20000280, 4096)
    ret()


stub('PY25Q16_OverlayWriteSector', overlay_sector)
ADC_IN = {'wave': [], 'pos': 0}


def feed(uc, pc, n, _):
    """What TIM14's interrupt sampled since the last poll."""
    head = struct.unpack('<H', uc.mem_read(addr('s_head'), 2))[0]
    ring = get32(addr('s_buf')) + DEC - 1024
    part = ADC_IN['wave'][ADC_IN['pos']:ADC_IN['pos'] + 300]
    ADC_IN['pos'] += len(part)
    for v in part:
        uc.mem_write(ring + 2 * (head & 511), struct.pack('<H', v))
        head += 1
    uc.mem_write(addr('s_head'), struct.pack('<H', head & 0xFFFF))


u.hook_add(UC_HOOK_CODE, feed, begin=addr('aprs_drain'), end=addr('aprs_drain'))
sent, silent = [0], [0]
u.hook_add(UC_HOOK_CODE, lambda *a: sent.__setitem__(0, sent[0] + 1), begin=addr('app_tx_end'), end=addr('app_tx_end'))
u.hook_add(UC_HOOK_CODE, lambda *a: silent.__setitem__(0, silent[0] + 1), begin=addr('app_launch'), end=addr('app_launch'))

# Every write in the RX buffers while RX runs: the decoder's own, or a fault.
sizes = {x['st_value'] & ~1: (x['st_size'], x.name) for x in elf.get_section_by_name('.symtab').iter_symbols() if x['st_info']['type'] == 'STT_FUNC'}
starts = sorted(sizes)
foreign = collections.Counter()
ACTIVE = addr('gAprsRxActive')


def where(pc):
    if 0x20000280 <= pc < 0x20001280:
        return 'app'
    import bisect
    a = starts[bisect.bisect(starts, pc) - 1]
    return sizes[a][1]


def guard(uc, access, a, n, v, _):
    base = get32(addr('s_buf'))
    if not uc.mem_read(ACTIVE, 1)[0] or not base <= a < base + DEC:
        return
    name = where(uc.reg_read(UC_ARM_REG_PC))
    if not name.startswith(('aprs_', 'APRS_', 'hdlc', 'tone', 'Main')):
        foreign[name] += 1


u.hook_add(UC_HOOK_MEM_WRITE, guard, begin=FLOOR, end=TOP - 1)


def scenario(title, fn):
    pid = os.fork()
    if pid:
        children[pid] = title
        return
    try:
        fn()
        print('PASS', title, flush=True)
        os._exit(0)
    except BaseException as e:
        import traceback
        traceback.print_exc()
        print('FAIL', title, repr(e)[:200], flush=True)
        os._exit(1)


children = {}
assert host_install(V8 / 'APRS.app', 0) == 0
APP = {n: page_base(0) for n in ['base']}['base']


def boot(options=7, call_sign=b'F4ABC'):
    flash[OPT:OPT + 2] = bytes([options, 0xA8])
    flash[CALL:CALL + 10] = call_sign.ljust(10, b'\0')
    put32(tick, 1000)
    for n in sym:                            # the host's session is over
        if 'SerialConfigCountDown' in n:
            put8(sym[n], 0)
    call('APRS_Init', count=20000000)
    assert u.mem_read(addr('gAprsOptions'), 1)[0] == options


def rx_count():
    return struct.unpack('<H', u.mem_read(addr('s_rx'), 2))[0]


# --- the app open --------------------------------------------------------------
def app(keys, wave, want_sent, want_rx):
    boot(0)
    ADC_IN['wave'] = wave
    script = []
    for token in keys.split():
        k, n = token.split(':')
        script += [int(k)] * int(n) + [19] * 8
    polls = [0]

    def key(*a):
        i = polls[0]
        polls[0] += 1
        put32(tick, get32(tick) + 1)
        ret(script[i] if i < len(script) else 13 if i // 6 % 2 else 19)     # then EXIT

    stub('KEYBOARD_GetKey', key)
    stub('KEYBOARD_Poll', key)
    low = [TOP]

    def painted(uc, pc, n, _):
        low[0] = min(low[0], uc.reg_read(UC_ARM_REG_SP))

    u.hook_add(UC_HOOK_CODE, painted)
    rc = call('app_launch', 0, count=900000000)
    assert rc == 0, rc
    # 128 B of the interrupts and 12 words the main loop's callers hold (this bench calls the loader itself)
    room = low[0] - (FLOOR + DEC)
    assert not foreign, foreign
    assert room >= 700, room
    assert sent[0] >= want_sent, ('frames sent', sent[0])
    assert rx_count() == want_rx, ('frames received', rx_count(), ADC_IN)
    assert u.mem_read(ACTIVE, 1)[0] == 0 and u.mem_read(addr('s_held'), 1)[0] == 0
    print('  stack', TOP - low[0], 'left above the RX buffers', room, 'sent', sent[0])


# --- in the background -----------------------------------------------------------
def background(polls=1000):
    for _ in range(polls):
        put32(tick, get32(tick) + 3)
        call('APRS_BgPoll', count=60000000)


def bg_all():
    boot()
    low = [TOP]
    u.hook_add(UC_HOOK_CODE, lambda uc, *a: low.__setitem__(0, min(low[0], uc.reg_read(UC_ARM_REG_SP))))
    ADC_IN['wave'] = POSITION + MESSAGE + ACKED
    reg47[0] = 0                             # muted, as a retune leaves it
    background(1)
    assert u.mem_read(ACTIVE, 1)[0] == 1 and reg47[0] == 1, 'the AF output follows'
    assert get32(addr('s_buf')) == SCRATCH
    background(420)
    assert rx_count() == 3, rx_count()
    assert silent[0] == 1 and sent[0] == 1, ('one ACK', silent[0], sent[0])
    assert u.mem_read(addr('s_message_unread'), 1)[0] == 1 and u.mem_read(addr('s_message_ack'), 1)[0] == 7
    assert not foreign, foreign
    assert low[0] - EBSS >= 500, low[0] - EBSS
    # the speaker open with the AF muted (after the FM radio): nothing unmuted behind it
    put8(addr('gEnableSpeaker'), 1)
    reg47[0] = 0
    background(2)
    assert reg47[0] == 0
    print('  stack', TOP - low[0], 'of', TOP - EBSS)


def badge():
    """The status line on the main screen: the unread count, M for a direct message, a POCSAG page first."""
    boot(1)

    def columns():
        call('UI_DisplayStatus', count=5000000)
        b = bytes(u.mem_read(addr('gStatusLine') + 65, 10))
        if os.environ.get('SHOW'):
            print('\n'.join(''.join('.#'[c >> y & 1] for c in b) for y in range(7)) + '\n')
        return b
    put8(addr('gScreenToDisplay'), 0)
    empty = columns()
    assert len(set(empty)) == 1, empty.hex()
    ADC_IN['wave'] = POSITION
    background(200)
    one = columns()
    ADC_IN['wave'], ADC_IN['pos'] = MESSAGE, 0
    background(200)
    message = columns()
    put8(addr('gPagerUnread'), 1)
    page = columns()
    assert len({empty, one, message, page}) == 4
    assert one[9] == message[9] == empty[9] and one[0] == message[0] == empty[0] ^ 0x3E


def bg_other_frequency():
    boot()
    ADC_IN['wave'] = MESSAGE
    hop = [False]

    def on_ack(uc, pc, n, _):
        hop[0] = True
    while not u.mem_read(addr('s_message_unread'), 1)[0]:
        background(1)
    put32(eep + vfooff, 14550000)               # the VFO moved before the ACK left
    background(200)
    assert rx_count() == 1 and sent[0] == 0 and silent[0] == 0
    put32(eep + vfooff, 14480000)
    background(100)
    assert sent[0] == 0, 'dropped, not late'


def bg_options():
    boot(0)
    ADC_IN['wave'] = POSITION
    background(20)
    assert u.mem_read(ACTIVE, 1)[0] == 0 and ADC_IN['pos'] == 0
    call('APRS_SetOption', 1, 1) if 'APRS_SetOption' in sym else flash.__setitem__(slice(OPT, OPT + 2), bytes([1, 0xA8]))
    call('APRS_LoadSetting', count=20000000)
    background(200)
    assert rx_count() == 1
    assert flash[OPT:OPT + 2] == bytes([1, 0xA8]) and flash[CALL:CALL + 5] == b'F4ABC'


def beacon():
    app('19:20 18:6 19:30 3:6 19:60', [], 0, 0)        # TX screen, key 3: every minute, saved by the app
    before, launched = sent[0], silent[0]
    boot(0)
    call('APRS_SetOption', 4, 1) if 'APRS_SetOption' in sym else None
    assert flash[OPT] == 4 and struct.unpack_from('<I', flash, 0xA1DA)[0] == 14480000
    for _ in range(59):
        put32(tick, get32(tick) + 100)
        call('APRS_BgPoll', count=60000000)
    assert silent[0] == launched, 'too early'
    for _ in range(20):
        put32(tick, get32(tick) + 100)
        call('APRS_BgPoll', count=60000000)
    assert sent[0] == before + 1 and silent[0] == launched + 1, (sent[0], silent[0])
    # another frequency for five minutes: nothing leaves; back on its own, one beacon and no burst
    put32(eep + vfooff, 14550000)
    for _ in range(300):
        put32(tick, get32(tick) + 100)
        call('APRS_BgPoll', count=60000000)
    assert sent[0] == before + 1 and silent[0] == launched + 1, 'sent off its frequency'
    put32(eep + vfooff, 14480000)
    for _ in range(20):
        put32(tick, get32(tick) + 100)
        call('APRS_BgPoll', count=60000000)
    assert before + 2 <= sent[0] <= before + 3, sent[0]


# --- RX gives its buffers back -----------------------------------------------------
def stops(name, *args, setup=lambda: None):
    def run():
        boot()
        ADC_IN['wave'] = POSITION * 4
        background(30)
        assert u.mem_read(ACTIVE, 1)[0] == 1
        setup()
        seen = [False]
        u.hook_add(UC_HOOK_CODE, lambda uc, *a: (seen.__setitem__(0, True), uc.emu_stop()) if not uc.mem_read(ACTIVE, 1)[0] else None)
        try:
            call(name, *args, count=3000000)
        except AssertionError:
            pass
        assert seen[0] or not u.mem_read(ACTIVE, 1)[0], 'still receiving'
        assert not foreign, foreign
    return run


def pocsag_vfo():
    boot()
    background(3)
    assert u.mem_read(ACTIVE, 1)[0] == 1
    stub('PAGER_Awake', lambda *a: ret(1))     # the pager watches the VFO
    background(1)
    assert u.mem_read(ACTIVE, 1)[0] == 0
    background(5)
    assert u.mem_read(ACTIVE, 1)[0] == 0
    stub('PAGER_Awake', lambda *a: ret(0))
    background(1)
    assert u.mem_read(ACTIVE, 1)[0] == 1


for title, fn in [
    ('app: reception', lambda: app('19:700', POSITION + ACKED, 0, 2)),
    ('app: beacon', lambda: app('19:20 18:6 19:30 10:6 19:200', [], 1, 0)),
    ('app: digipeater', lambda: app('19:20 17:70 19:700', [2048] * 45000 + MESSAGE, 1, 1)),
    ('app: messages', lambda: app('19:20 18:6 19:20 18:6 19:20 10:6 5:6 6:6 10:6 19:300', MESSAGE, 0, 1)),
    ('background: 3 frames, one ACK by the silent app', bg_all),
    ('background: the badge', badge),
    ('background: no ACK on another frequency', bg_other_frequency),
    ('background: the options', bg_options),
    ('background: the beacon', beacon),
    ('RX stops for a VFO scan', stops('APP_RunCurrentScanList', 1)),
    ('RX stops for Spectre', stops('APP_RunSpectrum', 0)),
    ('RX stops for a transmission', stops('RADIO_SetTxParameters')),
    ('RX gives way to the POCSAG pager and comes back', pocsag_vfo),
]:
    scenario(title, fn)
bad = []
while children:
    pid, status = os.wait()
    title = children.pop(pid)
    if status:
        bad.append(title)
assert not bad, bad
print('PASS APRS')

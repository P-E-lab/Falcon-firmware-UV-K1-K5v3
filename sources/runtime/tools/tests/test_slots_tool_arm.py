"""Actual ARM: tools/falcon_slots.py app-write against Falcon 5.0's app pool,
with the Falcon apps as shipped, then each app launched by the loader."""
from harness import *

V8 = Path(__file__).with_name('apps_v8')
packets = []
stub('UART_Send', lambda p, n, *a: (packets.append(bytes(u.mem_read(p, n))), ret()))
stub('VCP_SendAsync', lambda p, n, *a: (packets.append(bytes(u.mem_read(p, n))), ret()))
stub('usbd_ep_start_write', lambda ep, p, n, *a: (packets.append(bytes(u.mem_read(p, n))), ret()))
OBF = bytes.fromhex('166c14e62e910d402135d5401303e980')
TS = 0x12345678


def request(cmd, data, answer=True):
    u.mem_write(addr('gCommand'), struct.pack('<HH', cmd, len(data)) + data)
    packets.clear()
    call('UART_HandleCommand', 1, count=30000000)
    packet = b''.join(packets)
    if not answer:
        assert not packet
        return
    size = struct.unpack_from('<H', packet, 2)[0]
    body = bytes(c ^ OBF[i % 16] for i, c in enumerate(packet[4:4 + size]))
    reply, length = struct.unpack_from('<HH', body)
    assert reply == cmd + 1 and size == length + 4, (hex(cmd), hex(reply))
    return body[4:]


erased, touched = [], []


def erase(a, *_):
    assert a % 4096 == 0
    flash[a:a + 4096] = b'\xff' * 4096
    erased.append(a)
    ret()


def program(a, p, n, *_):
    new = bytes(u.mem_read(p, n))
    assert all(x & y == y for x, y in zip(flash[a:a + n], new)), ('bits set without an erase', hex(a))
    flash[a:a + n] = new
    touched.append((a, n))
    ret()


def rewrite(a, p, n, *_):
    flash[a:a + n] = u.mem_read(p, n)
    ret()


stub('PY25Q16_EraseRaw', erase)
stub('PY25Q16_ProgramRaw', program)
stub('PY25Q16_WriteBuffer', rewrite)
stub('PY25Q16_WriteBufferSafe', rewrite) if any(k.startswith('PY25Q16_WriteBufferSafe') for k in sym) else None
request(0x0514, struct.pack('<I', TS))


# --- the store's declaration, at boot ----------------------------------------
def declare(slot):
    put8(addr('gRunningSlot'), slot)
    assert call('APP_NativeBegin', 18) == 1     # APP_DeclareStore, inlined in main
    call('store_declare', count=50000000)
    call('APP_NativeEnd')


for s in range(5):
    place_store(s)
declare(0)
bank0 = [p for p in range(192) if 0x18C000 <= page_base(p) < 0x198000]
assert len(bank0) == 12
d = request(0x0730, bytes([95]))
assert d[1] == 0 and d[2:6] == b'FAP1' and d[22:38].rstrip(b'\0') == b'FALCON DATA 0', d
assert erased == [page_base(95)]
count, pages = flash[page_base(95) + 0x66], struct.unpack_from('<12H', flash, page_base(95) + 0x68)
assert count == 12 and sorted(pages) == bank0
assert struct.unpack_from('<H', flash, page_base(95) + 0x64)[0] == \
    zlib.crc32(flash[page_base(95) + 0x66:page_base(95) + 0x80]) & 0xFFFF
erased.clear()
declare(0)
assert not erased, 'declared once'

import sys
sys.path.insert(0, str(ROOT.parents[1] / 'tools'))
import falcon_slots as fs


class Emulated(fs.Radio):
    """The tool's own Radio, over the ARM command handler instead of the USB link."""
    def __init__(self):
        self.timestamp = TS

    def send(self, cmd, data=b''):
        self.reply = struct.pack('<HH', cmd + 1, 0) + request(cmd, data)

    def recv(self, want, timeout=0):
        assert struct.unpack_from('<H', self.reply)[0] == want
        return self.reply


radio = Emulated()
apps = ROOT.parents[1] / 'Apps/Falcon apps'
assert fs.is_pool('FALCON 8.0/5.0') and not fs.is_pool('FALCON 7.0/4.0') and not fs.is_pool('F4HWN v7.0.0')
before = bytes(flash[:0x102000]), bytes(flash[0x182000:0x18A000]), bytes(flash[0x18C000:0x198000]), bytes(flash[0x1CA000:])
names = sys.argv[1:] or [p.stem for p in sorted(apps.glob('*.app'))]
for name in names:
    fs.cmd_pool_write(radio, None, str(apps / (name + '.app')))
first = fs.pool_apps(radio)
assert len(first) == len(names) + 1
flash[page_base(0) + 0x40:page_base(0) + 0x50] = b'S' * 16
fs.cmd_pool_write(radio, None, str(apps / (names[0] + '.app')))      # an update: same slot, settings kept
again = fs.pool_apps(radio)
assert set(again) == set(first) and flash[page_base(0) + 0x40:page_base(0) + 0x50] == b'S' * 16
pages = [p for s, (_, m) in again.items() for p in (s,) + m]
assert len(pages) == len(set(pages)), 'a page used twice'
flash[page_base(0) + 0x40:page_base(0) + 0x50] = b'\xff' * 16
assert before == (bytes(flash[:0x102000]), bytes(flash[0x182000:0x18A000]), bytes(flash[0x18C000:0x198000]),
                  bytes(flash[0x1CA000:]))
print('PASS tools/falcon_slots.py installs the Falcon apps in the pool, updates one in its slot; store, settings, journal untouched')
# --- the loader runs them ---
for n in ['BACKLIGHT_TurnOn', 'BACKLIGHT_Update', 'ST7565_BlitStatusLine', 'ST7565_BlitLine', 'RADIO_SetupRegisters',
          'RADIO_SelectVfos', 'RADIO_ConfigureChannel', 'FUNCTION_Select', 'BOARD_ADC_GetBatteryInfo', 'SPI_WriteByte',
          'ST7565_FixInterfGlitch', 'SYSTICK_DelayUs', 'AUDIO_AudioPathOff', 'AUDIO_AudioPathOn']:
    if any(k == n or k.startswith(n + '.') for k in sym):
        stub(n, lambda *a: ret())
for n in sym:
    if n.startswith(('BK4819_', 'BK1080_')):
        stub(n, lambda *a: ret(0))
tick = addr('gGlobalSysTickCounter')
stub('SYSTEM_DelayMs', lambda ms, *a: (put32(tick, get32(tick) + max(1, ms // 10)), ret()))
clock = [0]      # the 48 MHz cycle clock moves on with each reading
stub('app_cycles_raw', lambda *a: (clock.__setitem__(0, clock[0] + 240000 & 0xFFFFFFFF), ret(clock[0])))
stub('app_af_capture_sample', lambda *a: ret(2048))     # silence, at once
stub('UART_IsCommandAvailable', lambda *a: ret(0))
for n in ['gRxVfo', 'gTxVfo', 'gCurrentVfo']:
    put32(addr(n), eep + vfooff)
put32(eep + vfooff + prx, eep + vfooff)
put32(eep + vfooff + ptx, eep + vfooff)
polls, frames = [0], []


def key(*a):
    polls[0] += 1
    put32(tick, get32(tick) + 1)
    ret(13 if polls[0] > 4 and polls[0] // 8 % 2 else 19)     # EXIT, held 8 polls (Spectrum debounces it) again and again


stub('KEYBOARD_GetKey', key)
stub('KEYBOARD_Poll', key)
stub('ST7565_BlitFullScreen', lambda *a: (frames.append(bytes(u.mem_read(addr('gFrameBuffer'), 896))), ret()))
loads, seen = [], {}
real = addr('app_leaf_load')
u.hook_add(UC_HOOK_CODE, lambda uc, pc, n, _: loads.append(uc.reg_read(UC_ARM_REG_R0)), begin=real, end=real)
# APRSRX polls the resident receiver until its next 10 ms slot: the time goes on there too
u.hook_add(UC_HOOK_CODE, lambda *a: put32(tick, get32(tick) + 1), begin=addr('APRS_Ctl'), end=addr('APRS_Ctl'))
for slot, name in enumerate(names):
    polls[0] = 0
    frames.clear()
    put32(tick, 1000)
    rc = call('app_launch', slot, count=60000000)
    print('  %-14s rc=%d frames=%d' % (name, rc, len(frames)), flush=True)
    assert rc == 0 and frames, name
print('PASS each one launched and left with EXIT')

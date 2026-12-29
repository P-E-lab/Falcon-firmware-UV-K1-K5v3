"""Actual ARM: the firmware file in two parts. The installer brings the runtime
and the store bank; the asset pack comes from UV Studio (0x0750..0x0757), to the
running slot after a DFU or to another slot before its first start. Boot without
the pack, wrong and damaged packs, power cuts, and the file itself."""
from harness import *

packets = []
stub('UART_Send', lambda p, n, *a: (packets.append(bytes(u.mem_read(p, n))), ret()))
stub('VCP_SendAsync', lambda p, n, *a: (packets.append(bytes(u.mem_read(p, n))), ret()))
stub('usbd_ep_start_write', lambda ep, p, n, *a: (packets.append(bytes(u.mem_read(p, n))), ret()))
stub('SYSTEM_DelayMs', lambda *a: ret())
stub('PY25Q16_IsHealthy', lambda *a: ret(1))
saved, resets = [], []
stub('SETTINGS_SaveVfoNow', lambda *a: (saved.append(1), ret()))
OBF = bytes.fromhex('166c14e62e910d402135d5401303e980')
TS = 0x12345678
BUILD = struct.pack('<8sII', b'FALCON', len(fw), struct.unpack_from('<I', store, 0x4008)[0])
PACK = (B / 'assets.pack').read_bytes()


def erase(a, *_):
    assert a % 4096 == 0
    flash[a:a + 4096] = b'\xff' * 4096
    ret()


def program(a, p, n, *_):
    new = bytes(u.mem_read(p, n))
    assert all(x & y == y for x, y in zip(flash[a:a + n], new)), ('bits set without an erase', hex(a))
    flash[a:a + n] = new
    ret()


stub('PY25Q16_EraseRaw', erase)
stub('PY25Q16_ProgramRaw', program)


def sysreset(*_):
    resets.append(1)
    u.reg_write(UC_ARM_REG_PC, STOP)
    u.emu_stop()


stub('__NVIC_SystemReset', sysreset)


def request(cmd, data):
    """The reply's data, None if the radio stays silent."""
    u.mem_write(addr('gCommand'), struct.pack('<HH', cmd, len(data)) + data)
    packets.clear()
    call('UART_HandleCommand', 1, count=60000000)
    packet = b''.join(packets)
    if not packet:
        return None
    size = struct.unpack_from('<H', packet, 2)[0]
    body = bytes(c ^ OBF[i % 16] for i, c in enumerate(packet[4:4 + size]))
    reply, length = struct.unpack_from('<HH', body)
    assert reply == cmd + 1 and size == length + 4, (hex(cmd), hex(reply))
    return body[4:]


def start(slot, asset=b''):
    """The radio restarted on `slot`, its store bank in place and `asset` in the asset zone."""
    flash[store_physical(slot, 0):store_physical(slot, 0) + 0x4000] = b'\xff' * 0x4000
    flash[store_physical(slot, 0):store_physical(slot, 0) + len(asset)] = asset
    flash[store_physical(slot, 0x4000):store_physical(slot, 0x4000) + 0xC000] = store[0x4000:].ljust(0xC000, b'\xff')
    put8(addr('gRunningSlot'), slot)
    call('APP_InvalidateNative')
    call('HeaderValid')
    return u.mem_read(addr('missing'), 1)[0]


def send(target, pack, cut=None, build=True):
    """writeFirmwareAssets (UV Studio, flash.js), stopped before write number `cut`."""
    info = request(0x0750, bytes([target]))
    assert len(info) == 52
    if build:
        assert info[36:52] == pack[16:32], 'wrong firmware'
    slot = info[0]
    assert request(0x0752, struct.pack('<BxI', target, TS)) == bytes([slot, 0])
    parts = [(o, pack[o:o + 128]) for o in range(32, len(pack), 128)] + [(0, pack[:32])]
    for i, (o, part) in enumerate(parts):
        if i == cut:
            return None
        assert request(0x0754, struct.pack('<BxIHI', target, o, len(part), TS) + part) == bytes([slot, 0])
    return request(0x0756, bytes([target]))[1]


request(0x0514, struct.pack('<I', TS))

# The file, as UV Studio reads it (firmware-package.js), and its pack.
assert len(PACK) <= 0x4000 and PACK == store[:len(PACK)]
magic, version, header, size, crc = struct.unpack_from('<IHHII', PACK)
assert (magic, version, header, size) == (0x31415746, 1, 32, len(PACK) - 32) and zlib.crc32(PACK[32:]) == crc
assert PACK[16:32] == BUILD
off = store_entry(18)[0]
assert off >= 0x4100, 'the module that takes the pack is in the bank'
print('PASS pack: FWA1 header, build of this runtime, module "apps" outside of it', flush=True)

# DFU: first start without the pack; only the pack is taken, then a restart.
for slot in (0, 3):
    assert start(slot) == 2
    before = bytes(flash)
    saved.clear()
    for cmd, data in [(0x051B, struct.pack('<HBBI', 0, 16, 0, TS)), (0x051D, struct.pack('<HBBI', 0, 8, 0, TS) + bytes(8)),
                      (0x0722, struct.pack('<BxI', 1, TS)), (0x0732, struct.pack('<BBI', 0, 0, TS)), (0x05DD, b'')]:
        assert request(cmd, data) is None, hex(cmd)
    assert not saved and not resets and bytes(flash) == before
    assert request(0x0514, struct.pack('<I', TS))
    info = request(0x0750, b'\xff')
    assert info[:4] == bytes([slot, 1, slot, 0]) and info[36:52] == BUILD, info
    assert send(0xFF, PACK) == 0 and len(resets) == 1
    z = store_physical(slot, 0)
    assert flash[z:z + len(PACK)] == PACK
    assert bytes(flash[:z]) == before[:z] and bytes(flash[z + 0x4000:]) == before[z + 0x4000:]
    call('HeaderValid')
    assert u.mem_read(addr('missing'), 1)[0] == 0 and not saved
    for ident in range(1, 19):
        call('APP_InvalidateNative')
        assert call('APP_NativeBegin', ident) == 1, ident
        call('APP_NativeEnd')
    resets.clear()
print('PASS DFU: without its pack the radio only takes the pack, then restarts with its 18 modules (slots 0 and 3)', flush=True)

# Power cuts: whatever was written, the radio still waits, and the pack is sent again.
last = (len(PACK) - 32 + 127) // 128
for cut in (0, 1, 60, last):
    assert start(1) == 2
    send(0xFF, PACK, cut)
    call('HeaderValid')
    assert u.mem_read(addr('missing'), 1)[0] == 2 and not resets
    assert send(0xFF, PACK) == 0 and len(resets) == 1
    resets.clear()
print('PASS power cut during the pack: still waiting, sent again (4 cuts)', flush=True)

# Wrong and damaged packs.
other = PACK[:28] + bytes(4) + PACK[32:]
assert start(1) == 2 and send(0xFF, other, build=False) == 11 and not resets
call('HeaderValid')
assert u.mem_read(addr('missing'), 1)[0] == 2
bad = bytearray(PACK)
bad[5000] ^= 4
assert start(1) == 2 and send(0xFF, bytes(bad)) == 5 and not resets
call('HeaderValid')
assert u.mem_read(addr('missing'), 1)[0] == 2, 'a damaged pack is never started on'
assert send(0xFF, PACK) == 0 and len(resets) == 1
resets.clear()
for n, want in ((0, 4), (0x3FE1, 4)):
    assert start(1) == 2 and send(0xFF, PACK[:8] + struct.pack('<I', n) + PACK[12:]) == want and not resets
print('PASS pack of another build (11), damaged (5), wrong size (4): refused, still waiting', flush=True)

# From a healthy radio: another slot (Firmware Slots), its own store untouched, no restart.
assert start(2, PACK) == 0
start(4)
put8(addr('gRunningSlot'), 2); call('APP_InvalidateNative'); call('HeaderValid')
own = bytes(flash[store_physical(2, 0):store_physical(2, 0) + 0x4000])
fusion = PACK[:16] + b'another firmware' + PACK[32:]
assert request(0x0750, b'\x04')[:4] == bytes([4, 1, 2, 1])
assert send(4, fusion, build=False) == 0 and not resets
assert own == flash[store_physical(2, 0):store_physical(2, 0) + 0x4000]
assert request(0x0750, b'\xff')[:4] == bytes([2, 0, 2, 1])
print('PASS Firmware Slots: pack of any firmware written to another slot, no restart', flush=True)

# Refusals.
w = lambda slot, o, n, ts=TS: request(0x0754, struct.pack('<BxIHI', slot, o, n, ts) + bytes(min(n, 128)))[1]
keep = bytes(flash)
assert w(5, 0, 4) == 7 and w(4, 0, 4, TS + 1) == 8 and w(4, 0x3FFD, 4) == 4 and w(4, 0xFFFFFFFC, 4) == 4 and w(4, 0, 129) == 4
assert request(0x0752, struct.pack('<BxI', 5, TS))[1] == 7 and request(0x0752, struct.pack('<BxI', 4, 0))[1] == 8
assert request(0x0750, b'\x05')[1] == 7 and request(0x0756, b'\x05')[1] == 7
assert request(0x0750, b'') is None and request(0x0752, b'\x04') is None and request(0x0754, bytes(11)) is None
assert bytes(flash) == keep
print('PASS refused: slot, session, bounds, short commands; nothing written', flush=True)

# The boot itself: MainInit stops in the waiting loop before reading or writing any setting.
stages = []


def loop(*_):
    stages.append('wait')
    u.reg_write(UC_ARM_REG_PC, STOP)
    u.emu_stop()


def settings(*_):
    stages.append('settings')
    ret(0)


# hardware drivers; multiboot: the marker names slot 0, which runs
for name in ('SYSTICK_DelayUs', 'ST7565_WriteByte', 'ST7565_Cmd', 'ST7565_FillScreen', 'PY25Q16_Init', 'BK1080_Init0',
             'BK4819_Init', 'BOARD_ADC_GetBatteryInfo', 'BACKLIGHT_SetBrightness', 'BACKLIGHT_TurnOn', 'UART_Init', 'VCP_Init'):
    stub(name, lambda *a: ret())
stub('GPIO_IsPttPressed', lambda *a: ret(0))
stub('KEYBOARD_Poll', lambda *a: ret(19))                                      # KEY_INVALID
ADC_CR2 = 0x40012408                                                       # its calibration bit clears itself
u.hook_add(UC_HOOK_MEM_READ, lambda uc, *a: put32(ADC_CR2, get32(ADC_CR2) & ~4), begin=ADC_CR2, end=ADC_CR2)
stub('MB_ReadActiveState', lambda p, *a: (u.mem_write(p, bytes(24)), ret(0)))
stub('MB_InternalMatchesState', lambda *a: ret(1))
stub('PY25Q16_WriteBuffer', lambda *a: (stages.append('write'), ret()))
stub('SETTINGS_InitEEPROM', settings)
stub('UART_ServiceCommands', loop)
shown = []
stub('ST7565_BlitFullScreen', lambda *a: (shown.append(bytes(u.mem_read(addr('gFrameBuffer'), 1024))), ret()))
for asset, bank, want, state in [(b'', True, ['wait'], 2), (b'', False, ['wait'], 1), (PACK, True, ['settings', 'wait'], 1)]:
    start(0, asset)
    if not bank:
        flash[store_physical(0, 0x4000)] ^= 1
    stages.clear()
    u.reg_write(UC_ARM_REG_SP, 0x20004000)
    u.reg_write(UC_ARM_REG_LR, STOP | 1)
    u.emu_start(addr('MainInit') | 1, 0, count=60000000)
    assert u.reg_read(UC_ARM_REG_PC) == STOP, hex(u.reg_read(UC_ARM_REG_PC))
    assert stages == want and u.mem_read(addr('missing'), 1)[0] == state, (stages, want)
assert shown[0] != shown[1] == shown[2] and any(shown[0])
print('PASS boot: waits for the pack, or asks for a reinstall, before any setting is read or written', flush=True)
if os.environ.get('SHOW'):
    for f in shown[:2]:
        for y in range(8, 48):
            print(''.join('#' if f[(y // 8) * 128 + x] >> (y & 7) & 1 else ' ' for x in range(128)).rstrip())

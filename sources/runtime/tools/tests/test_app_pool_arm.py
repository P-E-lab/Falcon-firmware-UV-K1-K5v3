"""Actual ARM: F4HWN v8's app pool in Falcon 5.0. The host commands as UV Studio
sends them (map, erase, write, read back, validate, order), the page that
declares Falcon's store, the Apps menu order, and v8's own apps (paged ones
included) run by the loader. The .app files of apps_v8/ are built from F4HWN's
v8.0.0 sources."""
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
declare(3)
bank3 = [p for p in range(192) if 0x1B0000 <= page_base(p) < 0x1BC000]
assert erased == [page_base(94)] and sorted(struct.unpack_from('<12H', flash, page_base(94) + 0x68)) == bank3
# another firmware slot's declaration can go (its Falcon may be gone), this one's cannot
declare(0)
assert request(0x0732, struct.pack('<BBI', 95, 0, TS))[1] == 9
assert request(0x0732, struct.pack('<BBI', 95, 1, TS))[1] == 9
assert request(0x0732, struct.pack('<BBI', 95, 2, TS))[1] == 9
assert request(0x0732, struct.pack('<BBI', 94, 0, TS))[1] == 0
assert flash[page_base(94):page_base(94) + 4] == b'\xff' * 4
assert request(0x0736, bytes([95]))[1] == 0
print('PASS store bank declared once per firmware slot in the last free header page; its own is not deletable', flush=True)


# --- UV Studio's install sequence ----------------------------------------------
def taken():
    used = set()
    for s in range(96):
        i = request(0x0730, bytes([s]))
        if i[1] == 0:
            raw = b''.join(request(0x0760, struct.pack('<BxIHI', s, 0x64 + o, n, TS))[8:] for o, n in [(0, 128), (128, 4)])
            crc, c = struct.unpack_from('<HB', raw)
            assert zlib.crc32(raw[2:4 + 2 * c]) & 0xFFFF == crc, s
            used |= {s} | set(struct.unpack_from('<%dH' % c, raw, 4))
    return used


def host_install(path, slot, keep=0):
    data = path.read_bytes()
    data = data[:4] + struct.pack('<H', 2) + data[6:]
    h = struct.unpack('<IHBBIIHH16s16sIIHH', data[:64])
    used = taken() - {slot} - set(app_pages.get(slot, []))
    free = [p for p in list(range(96, 192)) + list(range(95, -1, -1)) if p not in used and p != slot]
    pages = free[:needs(h)]
    app_pages[slot] = pages
    code, assets = data[64:64 + h[4]], data[64 + h[4]:]

    def write(off, blob):
        for o in range(0, len(blob), 128):
            part = blob[o:o + 128]
            r = request(0x0734, struct.pack('<BxIHI', slot, off + o, len(part), TS) + part)
            assert r[1] == 0, (path.name, hex(off + o), r)
    assert request(0x0732, struct.pack('<BBI', slot, keep, TS))[1] == 0
    write(0x64, make_map(pages))
    assert request(0x0732, struct.pack('<BBI', slot, 2, TS))[1] == 0
    write(0x1000, code)
    write(0x100, assets[:0xF00])
    write(0x1000 * (1 + (h[4] + 4095) // 4096), assets[0xF00:])
    write(0, data[:64])
    back = b''.join(request(0x0760, struct.pack('<BxIHI', slot, 0x1000 + o, min(128, len(code) - o), TS))[8:]
                    for o in range(0, len(code), 128))
    assert back == code, path.name
    return request(0x0736, bytes([slot]))[1]


before = bytes(flash[:0x102000]), bytes(flash[0x182000:0x18A000]), bytes(flash[0x18C000:0x198000]), bytes(flash[0x1CA000:])
for slot, name in enumerate(['Spectrum', 'APRSEdit', 'Sonde', 'BadApple', 'POCSAGRX']):
    assert host_install(V8 / (name + '.app'), slot) == 0, name
assert [request(0x0730, bytes([s]))[66] for s in range(5)] == [0, 1, 2, 3, 4]  # at the end of the list
assert before == (bytes(flash[:0x102000]), bytes(flash[0x182000:0x18A000]), bytes(flash[0x18C000:0x198000]),
                  bytes(flash[0x1CA000:])), 'settings, journal, store: untouched'
print('PASS UV Studio sequence: 5 apps of 1 to 45 pages written through their maps, read back; store and settings untouched',
      flush=True)

# refusals
assert request(0x0734, struct.pack('<BxIHI', 0, 0x4000 * 16, 4, TS) + b'xxxx')[1] == 5   # past the map
assert request(0x0734, struct.pack('<BxIHI', 0, 0x100, 4, TS + 1) + b'xxxx')[1] == 8     # session
assert request(0x0732, struct.pack('<BBI', 0, 3, TS))[1] == 5
assert request(0x0732, struct.pack('<BBI', 96, 0, TS))[1] == 1 and request(0x0730, bytes([96]))[1] == 1
put8(addr('app_running'), 1)
for cmd, data in [(0x0732, struct.pack('<BBI', 0, 0, TS)), (0x0734, struct.pack('<BxIHI', 0, 0, 1, TS) + b'x'),
                  (0x0760, struct.pack('<BxIHI', 0, 0, 4, TS)), (0x076A, struct.pack('<BBI', 0, 1, TS))]:
    request(cmd, data, answer=False)
put8(addr('app_running'), 0)
# order, as the drag and drop of UV Studio
for slot, order in [(0, 4), (4, 0)]:
    assert request(0x076A, struct.pack('<BBI', slot, order, TS)) == bytes([slot, 0, order])


def menu():
    assert call('APP_NativeBegin', 10) == 1
    n = call('app_scan_slots', 0x20006000, count=50000000)
    call('APP_NativeEnd')
    return list(u.mem_read(0x20006000, n))


assert menu() == [4, 1, 2, 3, 0], menu()
# the store's page stays after the apps, whatever position the host gives it,
# and a boot puts it back when an earlier Falcon let the host move it
order_at = page_base(95) + 0x60
assert flash[order_at] == 95
assert request(0x076A, struct.pack('<BBI', 95, 5, TS))[1] == 0 and request(0x0730, bytes([95]))[66] == 95
flash[order_at] = 5
erased.clear()
declare(0)
assert flash[order_at] == 95 and not erased, 'position restored, nothing declared again'
# an update keeps the settings and the order; another app does not read them
flash[page_base(1) + 0x40:page_base(1) + 0x50] = b'S' * 16
assert host_install(V8 / 'APRSEdit.app', 1) == 0 and flash[page_base(1) + 0x40:page_base(1) + 0x50] == b'S' * 16
assert request(0x0730, bytes([1]))[66] == 1
assert host_install(V8 / 'APRSEdit.app', 1, keep=1) == 0 and flash[page_base(1) + 0x40] == 0xFF
print('PASS bounds, session and running-app refusals; order set and shown by the Apps menu, store page hidden; '
      'an update keeps settings and order', flush=True)

# --- the loader runs v8's apps -------------------------------------------------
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
expect = {'AirCopy': 9}    # its raw flash service is not in Falcon: NOT SUPPORTED
loads, seen = [], {}
real = addr('app_leaf_load')
u.hook_add(UC_HOOK_CODE, lambda uc, pc, n, _: loads.append(uc.reg_read(UC_ARM_REG_R0)), begin=real, end=real)
# APRSRX polls the resident receiver until its next 10 ms slot: the time goes on there too
u.hook_add(UC_HOOK_CODE, lambda *a: put32(tick, get32(tick) + 1), begin=addr('APRS_Ctl'), end=addr('APRS_Ctl'))
for path in sorted(V8.glob('*.app')):
    for s in range(5):
        request(0x0732, struct.pack('<BBI', s, 1, TS))
    app_pages.clear()
    host_install(path, 0)
    polls[0], loads[:] = 0, []
    frames.clear()
    put32(tick, 1000)
    rc = call('app_launch', 0, count=20000000)
    print('  %-10s rc=%d frames=%d leaves=%s' % (path.stem, rc, len(frames), sorted(set(loads))), flush=True)
    seen[path.stem] = set(loads)
    assert rc == expect.get(path.stem, 0), path.name
assert seen['Sonde'] and seen['Spectrum'], 'their leaves were loaded'
print('PASS v8 apps launched and left with EXIT, paged ones included', flush=True)
# a damaged code page is refused before it runs
host_install(V8 / 'Spectrum.app', 0)
flash[page_base(app_pages[0][-1]) + 100] ^= 0xFF
assert call('app_launch', 0, count=400000000) == 6
print('PASS a damaged leaf refused at launch (CRC)')

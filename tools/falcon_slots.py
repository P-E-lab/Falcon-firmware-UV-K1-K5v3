#!/usr/bin/env python3
"""Multiboot firmware slots over the radio's serial link (same commands as UV Studio).

  falcon_slots.py info  [--port P]                  read slot headers 0..4 (read only)
  falcon_slots.py write FILE.bin --slot N [--port P] erase, program and verify slot N (1..4)
  falcon_slots.py assets FILE.bin [--port P]         send the asset pack of FILE to the running Falcon
  falcon_slots.py erase --slot N [--port P]          empty firmware slot N (1..4)
  falcon_slots.py apps  [--port P]                  list the installed apps (read only)
  falcon_slots.py app-write FILE.app [--slot N] [--port P]  install or replace an app
  falcon_slots.py app-erase --slot N [--port P]            remove the app of slot N (0..63)

Protocol: sources/runtime/App/app/uart.c (0x0514 hello, 0x0720..0x0727 slots)
and driver/mb_flash.h (slot layout, 64-byte FMB1 header). The image is written
first and the COMMITTED header last, so an interrupted write leaves an
uncommitted slot that the radio refuses to restore. Slot 0 (backup) is
refused by the radio and by this tool.

A firmware file in two parts (Falcon 5.0, F4HWN v7) ends with an asset pack,
sent to the slot's asset zone (0x0750..0x0757). A running firmware older than
that cannot take it: once the new one has started, send it with "assets".

Apps (0x0730..0x0737, apps/app_overlay.h) need the radio running Falcon, not
the boot menu. A .app is the 64-byte header + code + assets: the code goes at
slot+0x1000, the assets at slot+0x100 and the header last. Erasing keeps the
app's own settings when the name matches (APP_SlotErase).

Falcon 5.0 (F4HWN v8's pool, slots 0..95): the app goes to free 4 KiB pages
listed by a map in its header page. Without --slot, the app replaces the one of
the same name, or takes a free slot. An older Falcon has fixed slots 0..63 and
needs --slot.
"""
import argparse
import glob
import os
import re
import struct
import sys
import time
import zlib

import serial

BAUDRATE = 38400
OBFUS = bytes([0x16, 0x6C, 0x14, 0xE6, 0x2E, 0x91, 0x0D, 0x40,
               0x21, 0x35, 0xD5, 0x40, 0x13, 0x03, 0xE9, 0x80])

SLOT_COUNT = 5
SLOT_STRIDE = 0x20000
IMG_OFFSET = 0x1000
INT_APP_SIZE = 0x1D800
SLOT_MAGIC = 0x31424D46            # "FMB1"
FLAG_COMMITTED = 1
TRAILER_MAGIC = 0x54415746         # "FWAT", the last 16 bytes of a file in two parts
RUNNING = 0xFF                     # asset commands: the running slot
CHUNK = 128                        # command buffer is 256 bytes

STATUS = ['OK', 'MAGIC', 'VERSION', 'NOT_COMMITTED', 'SIZE', 'CRC']

APP_SLOT_COUNT = 64
APP_MAGIC = b'FAP1'
POOL_SLOTS, POOL_PAGES = 96, 192      # Falcon 5.0
APP_MAP_OFFSET = 0x64
APP_CODE_OFFSET = 0x1000
APP_ASSET_OFFSET = 0x100
APP_STATUS = ['OK', 'SLOT', 'MAGIC', 'ABI', 'NOT_COMMITTED', 'SIZE', 'CRC', 'VMA', 'AUTH', 'CAP',
              'ERR10', 'BUSY', 'SPI']


def crc16(data):
    c = 0
    for b in data:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021 if c & 0x8000 else c << 1) & 0xFFFF
    return c


def xor(data):
    return bytes(b ^ OBFUS[i % 16] for i, b in enumerate(data))


class Radio:
    def __init__(self, port):
        self.ser = serial.Serial(port, BAUDRATE, timeout=2, write_timeout=2)
        self.ser.reset_input_buffer()
        self.timestamp = int(time.time()) & 0xFFFFFFFF

    def send(self, cmd_id, data=b''):
        body = struct.pack('<HH', cmd_id, len(data)) + data
        if len(body) % 2:
            body += b'\x00'
        payload = xor(body + struct.pack('<H', crc16(body)))
        self.ser.write(struct.pack('<HH', 0xCDAB, len(body)) + payload + struct.pack('<H', 0xBADC))

    def recv(self, want_id, timeout=5.0):
        end = time.time() + timeout
        buf = b''
        while time.time() < end:
            buf += self.ser.read(self.ser.in_waiting or 1)
            while True:
                start = buf.find(b'\xab\xcd')
                if start < 0 or len(buf) < start + 4:
                    break
                size = struct.unpack_from('<H', buf, start + 2)[0]
                if len(buf) < start + 8 + size:
                    break
                body = xor(buf[start + 4:start + 4 + size])
                buf = buf[start + 8 + size:]
                if struct.unpack_from('<H', body)[0] == want_id:
                    return body
        raise SystemExit('no reply 0x%04X from the radio' % want_id)

    def hello(self):
        self.send(0x0514, struct.pack('<I', self.timestamp))
        body = self.recv(0x0515)
        return body[4:20].split(b'\0')[0].decode('ascii', 'replace')

    def slot_info(self, slot):
        self.send(0x0720, bytes([slot, 0]))
        body = self.recv(0x0721)
        return body[5], body[6:6 + 64]

    def slot_validate(self, slot):
        self.send(0x0726, bytes([slot, 0]))
        body = self.recv(0x0727, timeout=10)
        crc, = struct.unpack_from('<I', body, 4)
        return body[9], crc

    def slot_erase(self, slot):
        self.send(0x0722, bytes([slot, 0]) + struct.pack('<I', self.timestamp))
        return self.recv(0x0723, timeout=15)[5]

    def slot_write(self, slot, offset, data):
        self.send(0x0724, bytes([slot, 0]) + struct.pack('<IHI', offset, len(data), self.timestamp) + data)
        return self.recv(0x0725)[5]

    def assets_info(self, slot):
        """(slot, running slot, running build id), None from a firmware without assets."""
        self.send(0x0750, bytes([slot, 0]))
        try:
            body = self.recv(0x0751, timeout=1.5)
        except SystemExit:
            return None
        return body[4], body[6], body[40:56]

    def assets_erase(self, slot):
        self.send(0x0752, bytes([slot, 0]) + struct.pack('<I', self.timestamp))
        return self.recv(0x0753, timeout=30)[5]

    def assets_write(self, slot, offset, data):
        self.send(0x0754, bytes([slot, 0]) + struct.pack('<IHI', offset, len(data), self.timestamp) + data)
        return self.recv(0x0755)[5]

    def assets_validate(self, slot):
        self.send(0x0756, bytes([slot, 0]))
        return self.recv(0x0757)[5]

    def app_info(self, slot):
        self.send(0x0730, bytes([slot, 0]))
        body = self.recv(0x0731)
        return body[5], body[6:6 + 64]

    def app_erase(self, slot, mode=0):
        self.send(0x0732, bytes([slot, mode]) + struct.pack('<I', self.timestamp))
        return self.recv(0x0733, timeout=15)[5]

    def app_write(self, slot, offset, data):
        self.send(0x0734, bytes([slot, 0]) + struct.pack('<IHI', offset, len(data), self.timestamp) + data)
        return self.recv(0x0735)[5]

    def app_read(self, slot, offset, size):
        data = b''
        while len(data) < size:
            n = min(CHUNK, size - len(data))
            self.send(0x0760, struct.pack('<BxIHI', slot, offset + len(data), n, self.timestamp))
            body = self.recv(0x0761)
            if body[5] or len(body) < 12 + n:
                raise SystemExit('read of app slot %d failed: %s' % (slot, app_status_name(body[5])))
            data += body[12:12 + n]
        return data

    def app_validate(self, slot):
        self.send(0x0736, bytes([slot, 0]))
        return self.recv(0x0737)[5]


def status_name(s):
    return STATUS[s] if s < len(STATUS) else 'ERR%d' % s


def describe(hdr):
    magic, ver, flags, size, crc = struct.unpack_from('<IHHII', hdr)
    if magic != SLOT_MAGIC:
        return 'empty'
    name = hdr[16:32].split(b'\0')[0].decode('ascii', 'replace')
    fw = hdr[32:48].split(b'\0')[0].decode('ascii', 'replace')
    return '%-16s %-16s %6d bytes  crc %08X  flags %d' % (name, fw, size, crc, flags)


def find_port():
    ports = sorted(glob.glob('/dev/cu.usbserial*') + glob.glob('/dev/cu.usbmodem*'))
    if len(ports) != 1:
        raise SystemExit('pass --port (found: %s)' % (', '.join(ports) or 'none'))
    return ports[0]


def cmd_info(radio):
    for slot in range(SLOT_COUNT):
        status, hdr = radio.slot_info(slot)
        print('slot %d%s: %-13s %s' % (slot, ' (backup)' if slot == 0 else '', status_name(status),
                                      describe(hdr)))


def read_firmware(path):
    """(image, asset pack or None) of a firmware file (tools/build_payload.py, package)."""
    data = open(path, 'rb').read()
    magic, size, pack, crc = struct.unpack('<4I', data[-16:])
    if magic != TRAILER_MAGIC:
        return data, None
    if size + pack != len(data) - 16 or zlib.crc32(data[:-16]) != crc:
        raise SystemExit('%s is damaged' % path)
    return data[:size], data[size:-16]


def cmd_assets(radio, slot, pack):
    info = radio.assets_info(slot)
    if not info:
        raise SystemExit('the running firmware takes no assets')
    slot, running, build = info
    if slot == running and build != pack[16:32]:
        raise SystemExit('these assets are not those of the running firmware')
    status = radio.assets_erase(slot)
    if status:
        raise SystemExit('assets erase failed: %s' % status_name(status))
    for off in list(range(32, len(pack), CHUNK)) + [0]:        # the header last
        status = radio.assets_write(slot, off, pack[off:off + CHUNK] if off else pack[:32])
        if status:
            raise SystemExit('assets write failed at %d: %s' % (off, status_name(status)))
    status = radio.assets_validate(slot)
    print('assets: %s' % status_name(status))
    if status:
        raise SystemExit('assets NOT valid')


def cmd_write(radio, slot, path, name, version):
    if not 1 <= slot < SLOT_COUNT:
        raise SystemExit('slot must be 1..4')
    image, pack = read_firmware(path)
    if not 0 < len(image) <= INT_APP_SIZE:
        raise SystemExit('image size %d out of range' % len(image))
    # A bare Falcon 4.x runtime (falcon.data.bin) has no modules: the radio then stops on
    # MODULES MISSING. Only the installer BIN (runtime + external store) may go in a slot.
    if b'MODULES MISSING' in image:
        raise SystemExit('%s is a bare runtime without its modules: write the installer BIN '
                         '(tools/build-local.sh -> firmware/, or build/private/)' % path)
    crc = zlib.crc32(image)
    hdr = struct.pack('<IHHII16s16s16s', SLOT_MAGIC, 1, FLAG_COMMITTED, len(image), crc,
                      name.encode()[:15], version.encode()[:15], b'\0' * 16)

    status = radio.slot_erase(slot)
    if status:
        raise SystemExit('erase failed: %s' % status_name(status))
    for off in range(0, len(image), CHUNK):
        status = radio.slot_write(slot, IMG_OFFSET + off, image[off:off + CHUNK])
        if status:
            raise SystemExit('write failed at %d: %s' % (off, status_name(status)))
        print('\r%3d%%' % ((off + CHUNK) * 100 // len(image)), end='', flush=True)
    print()
    status = radio.slot_write(slot, 0, hdr)
    if status:
        raise SystemExit('header write failed: %s' % status_name(status))
    status, radio_crc = radio.slot_validate(slot)
    print('validate: %s, crc %08X (file %08X)' % (status_name(status), radio_crc, crc))
    if status or radio_crc != crc:
        raise SystemExit('slot %d NOT valid' % slot)
    if pack:
        info = radio.assets_info(slot)
        if info and info[1] != slot:
            cmd_assets(radio, slot, pack)
        else:
            print('assets NOT sent: start slot %d, then "falcon_slots.py assets %s"' % (slot, path))


def cmd_erase(radio, slot):
    if not 1 <= slot < SLOT_COUNT:
        raise SystemExit('slot must be 1..4')
    status = radio.slot_erase(slot)
    print('erase slot %d: %s' % (slot, status_name(status)))
    if status:
        raise SystemExit('erase failed')


def app_status_name(s):
    return APP_STATUS[s] if s < len(APP_STATUS) else 'ERR%d' % s


def app_describe(hdr):
    if hdr[:4] != APP_MAGIC:
        return 'empty'
    size, crc = struct.unpack_from('<II', hdr, 8)
    name = hdr[20:36].split(b'\0')[0].decode('ascii', 'replace')
    ver = hdr[36:52].split(b'\0')[0].decode('ascii', 'replace')
    return '%-16s %-8s code %4d bytes  crc %08X' % (name, ver, size, crc)


def is_pool(hello):
    m = re.match(r'FALCON \d+\.\d+/(\d+)\.', hello)
    return bool(m) and int(m.group(1)) >= 5


def pool_apps(radio):
    """{slot: (name, pages of its map)} of the valid apps of the pool."""
    apps = {}
    for slot in range(POOL_SLOTS):
        status, hdr = radio.app_info(slot)
        if status:
            continue
        raw = radio.app_read(slot, APP_MAP_OFFSET, 132)
        crc, count = struct.unpack_from('<HB', raw)
        if count > 64 or zlib.crc32(raw[2:4 + 2 * count]) & 0xFFFF != crc:
            raise SystemExit('app slot %d: damaged page map' % slot)
        apps[slot] = hdr[20:36], struct.unpack_from('<%dH' % count, raw, 4)
    return apps


def cmd_pool_write(radio, slot, path):
    header, code, assets = read_app(path)
    header = header[:4] + struct.pack('<H', 2) + header[6:]
    flags, = struct.unpack_from('<H', header, 18)
    apps = pool_apps(radio)
    if slot is None:
        slot = next((s for s in apps if apps[s][0] == header[20:36]), None)
    used = set(apps).union(*(m for s, (_, m) in apps.items() if s != slot)) - {slot}
    if slot is None:
        slot = next((s for s in range(POOL_SLOTS) if s not in used), None)
    if slot is None or not 0 <= slot < POOL_SLOTS or slot in used:
        raise SystemExit('no such free app slot')
    n_code = (len(code) + 4095) // 4096
    count = n_code + (max(len(assets) - 0xF00, 0) + 4095) // 4096 + (flags >> 4 & 15)
    free = [p for p in list(range(POOL_SLOTS, POOL_PAGES)) + list(range(POOL_SLOTS - 1, -1, -1))
            if p not in used and p != slot]
    if len(free) < count:
        raise SystemExit('the app pool is full')
    body = struct.pack('<BB%dH' % count, count, 0, *free[:count])

    def check(status, what):
        if status:
            raise SystemExit('%s failed: %s' % (what, app_status_name(status)))

    check(radio.app_erase(slot), 'erase')
    parts = [(APP_MAP_OFFSET, struct.pack('<H', zlib.crc32(body) & 0xFFFF) + body), None, (APP_CODE_OFFSET, code),
             (APP_ASSET_OFFSET, assets[:0xF00]), (APP_CODE_OFFSET + 4096 * n_code, assets[0xF00:])]
    for part in parts:
        if part is None:                                      # the pages the map lists
            check(radio.app_erase(slot, 2), 'page erase')
            continue
        base, data = part
        for off in range(0, len(data), CHUNK):
            check(radio.app_write(slot, base + off, data[off:off + CHUNK]), 'write at 0x%X' % (base + off))
        if data and radio.app_read(slot, base, len(data)) != data:
            raise SystemExit('read back differs at 0x%X' % base)
    check(radio.app_write(slot, 0, header), 'header write')   # last: it makes the app valid
    status = radio.app_validate(slot)
    print('app %2d: %s  validate: %s' % (slot, app_describe(header), app_status_name(status)))
    check(status, 'validate')


def cmd_apps(radio, count=APP_SLOT_COUNT):
    for slot in range(count):
        status, hdr = radio.app_info(slot)
        if hdr[:4] == APP_MAGIC:
            print('app %2d: %-13s %s' % (slot, app_status_name(status), app_describe(hdr)))


def read_app(path):
    blob = open(path, 'rb').read()
    if len(blob) < 64 or blob[:4] != APP_MAGIC:
        raise SystemExit('%s is not a .app file' % path)
    header = blob[:64]
    code_size, = struct.unpack_from('<I', header, 8)
    asset_size, = struct.unpack_from('<H', header, 60)
    code, assets = blob[64:64 + code_size], blob[64 + code_size:]
    if len(code) != code_size or len(assets) != asset_size:
        raise SystemExit('%s: sizes do not match its header' % path)
    return header, code, assets


def cmd_app_write(radio, slot, path):
    if not 0 <= slot < APP_SLOT_COUNT:
        raise SystemExit('app slot must be 0..63')
    header, code, assets = read_app(path)
    print('old: %s' % app_describe(radio.app_info(slot)[1]))

    status = radio.app_erase(slot)
    if status:
        raise SystemExit('erase failed: %s' % app_status_name(status))
    for base, data in ((APP_ASSET_OFFSET, assets), (APP_CODE_OFFSET, code), (0, header)):
        for off in range(0, len(data), CHUNK):
            status = radio.app_write(slot, base + off, data[off:off + CHUNK])
            if status:
                raise SystemExit('write failed at 0x%X: %s' % (base + off, app_status_name(status)))
    status = radio.app_validate(slot)
    print('new: %s  validate: %s' % (app_describe(header), app_status_name(status)))
    if status:
        raise SystemExit('app slot %d NOT valid' % slot)


def cmd_app_erase(radio, slot, count=APP_SLOT_COUNT):
    if not 0 <= slot < count:
        raise SystemExit('app slot must be 0..%d' % (count - 1))
    print('old: %s' % app_describe(radio.app_info(slot)[1]))
    status = radio.app_erase(slot)
    if status:
        raise SystemExit('erase failed: %s' % app_status_name(status))
    print('app slot %d erased' % slot)


def main():
    p = argparse.ArgumentParser()
    p.add_argument('action', choices=('info', 'write', 'assets', 'erase', 'apps', 'app-write', 'app-erase'))
    p.add_argument('file', nargs='?')
    p.add_argument('--port')
    p.add_argument('--slot', type=int)
    p.add_argument('--name', help='slot name; default from the file name: Falcon 1K or Falcon 4K')
    p.add_argument('--version', help='slot version; default from the file name, e.g. v3.1.1')
    a = p.parse_args()

    radio = Radio(a.port or find_port())
    hello = radio.hello()
    print('radio:', hello)
    pool = is_pool(hello)
    if a.action == 'info':
        cmd_info(radio)
    elif a.action == 'apps':
        cmd_apps(radio, POOL_SLOTS if pool else APP_SLOT_COUNT)
    elif a.action == 'assets':
        pack = read_firmware(a.file)[1] if a.file else p.error('assets needs FILE')
        if not pack:
            p.error('no assets in this file')
        cmd_assets(radio, RUNNING, pack)
    elif a.action == 'app-write':
        if not a.file or (a.slot is None and not pool):
            p.error('app-write needs FILE, and --slot before Falcon 5.0')
        (cmd_pool_write if pool else cmd_app_write)(radio, a.slot, a.file)
    elif a.action == 'erase':
        if a.slot is None:
            p.error('erase needs --slot')
        cmd_erase(radio, a.slot)
    elif a.action == 'app-erase':
        if a.slot is None:
            p.error('app-erase needs --slot')
        cmd_app_erase(radio, a.slot, POOL_SLOTS if pool else APP_SLOT_COUNT)
    else:
        if a.slot is None or not a.file:
            p.error('write needs --slot and FILE')
        base = os.path.basename(a.file)
        name = a.name or ('Falcon 1K' if base.startswith('Falcon1K') else 'Falcon 4K')
        m = re.search(r'[._-]v(\d+\.\d+\.\d+)', base)
        version = a.version or ('v' + m.group(1) if m else 'v0.0.0')
        cmd_write(radio, a.slot, a.file, name, version)


if __name__ == '__main__':
    sys.exit(main())

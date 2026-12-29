"""Actual linked ARM installer, hardware/NOR mocked: slot selection, store
placement, Apps protection, power cuts and damaged payloads."""
from installer_harness import *

stub('progress', lambda *_: ret())
stub('install_render', lambda *_: ret())


def fresh(target):
    flash[:] = b'\xff' * len(flash)
    flash[APPS[0]:APPS[1]] = b'\xa5' * (APPS[1] - APPS[0])      # 64 Apps of any firmware
    for s in range(5):                                           # packs UV Studio wrote before
        flash[store_physical(s, 0):store_physical(s, 0) + len(pack)] = pack
    flash[0x182000:0x18C000] = b"\x5a" * 0xA000                  # POCSAG journal + MESSAGES spot
    sim.update(target=target, internal_matches=True, cut_after=None, mark=None)
    reset()
    writes.clear()
    restores.clear()


def untouched_outside(slot):
    keep = [(0, SLOT_BASE)] + [(SLOT_BASE + s * SLOT_STRIDE, SLOT_BASE + (s + 1) * SLOT_STRIDE)
                               for s in range(5) if s != slot]
    keep += [APPS, (0x182000, 0x18C000), (0x1CA000, 0x200000)]
    for s in range(5):
        if s != slot:
            keep += [(store_physical(s, STORE_ASSET_SIZE), store_physical(s, STORE_ASSET_SIZE) + STORE_BANK_SIZE)]
    for kind, a, n in writes:
        for lo, hi in keep:
            assert not (a < hi and a + n > lo), (kind, hex(a), n, hex(lo))


# User slot (Firmware Slots tab) and Main (DFU, no multiboot marker yet).
for target, expected in [(4, 4), (1, 1), (None, 0)]:
    fresh(target)
    assert run() == 0
    assert restores == [expected] and installed(expected)
    untouched_outside(expected)
    hdr = SLOT_BASE + expected * SLOT_STRIDE
    assert bytes(flash[hdr + 32:hdr + 48]).split(b'\0')[0].startswith(b'v')
    print('PASS slot', expected, 'DFU Main' if target is None else 'Firmware Slots',
          ': runtime + store bank exact, asset packs, Apps, reserve, other slots and stores intact', flush=True)

# Power cut while writing, then the marker no longer matches: resume from the journal.
fresh(2)
sim['cut_after'] = 300
try:
    run()
    raise AssertionError('expected power cut')
except PowerCut:
    pass
sim['internal_matches'] = False
reset()
assert run() == 0 and restores == [2] and installed(2)
print('PASS power cut during the write, journal resume into the same slot', flush=True)

# A journal left by an earlier install of another slot is ignored once cleared
# by the runtime (magic programmed to zero); DFU then installs into Main.
journal = store_physical(2, STORE_JOURNAL)
flash[journal:journal + 4] = bytes(4)
sim.update(target=None, internal_matches=False)
reset(); restores.clear()
assert run() == 0 and restores == [0] and installed(0)
print('PASS cleared journal ignored: DFU installs into Main', flush=True)

# DFU over a firmware without multiboot: the marker corrupt (S3 E6). No Main in slot 0: installed there;
# a Main in slot 0: refused, nothing erased (the runtime's boot halts the same way).
fresh(None)
sim.update(mark=3, internal_matches=False)
assert run() == 0 and restores == [0] and installed(0)
untouched_outside(0)
j0 = store_physical(0, STORE_JOURNAL); flash[j0:j0 + 4] = bytes(4)  # cleared by the runtime's first boot
sim.update(mark=3, internal_matches=False)
reset(); writes.clear(); restores.clear()
assert run() == 6 and not writes and not restores
print('PASS corrupt marker: Main installed when slot 0 holds none, refused when it holds one', flush=True)

# Apps of another firmware in the store bank: refuse before erasing anything.
fresh(3)
bank = store_physical(3, STORE_ASSET_SIZE) + 0x2000
flash[bank:bank + 4] = struct.pack('<I', 0x31504146)                 # "FAP1"
assert run() == 0x10 and not writes and not restores
print('PASS Apps found in the store bank: installation refused, nothing erased', flush=True)


# The v8 app pool: an app whose map lists a page of the bank is refused, a
# Falcon store's own declaration (APP_CAP_NATIVE) and other pages are not.
def pool_app(slot, pages, caps=0):
    base = 0x102000 + 0x1000 * slot
    body = struct.pack('<BB%dH' % len(pages), len(pages), 0, *pages)
    flash[base:base + 64] = struct.pack('<IHBBIIHH16s16sIIHH', 0x31504146, 2, 1, 5, 4096 * len(pages), 0, 0, 1,
                                        b'APP', b'1', 0x20000280, caps, 0, 0)
    flash[base + 0x64:base + 0x66 + len(body)] = struct.pack('<H', zlib.crc32(body) & 0xFFFF) + body


page = 127 + (0x1CA000 - store_physical(3, STORE_ASSET_SIZE)) // 0x1000      # its first page
fresh(3)
pool_app(40, [96, page - 11])
assert run() == 0x10 and not writes and not restores
fresh(3)
pool_app(40, [96, page + 1, page - 12])
pool_app(95, [page - i for i in range(12)], 0x80000000)
kept = bytes(flash[0x102000:0x182000])
assert run() == 0 and installed(3) and bytes(flash[0x102000:0x182000]) == kept
print('PASS app pool: refused for an app with a page in the bank, not for its neighbours nor the store page', flush=True)

# Damaged embedded payload: refused before anything is erased.
fresh(3)
payload = addr('install_payload')
u.mem_write(payload + 100, bytes([u.mem_read(payload + 100, 1)[0] ^ 0x40]))
assert run() != 0 and not writes and not restores
print('PASS corrupt payload rejected before touching any slot or store', flush=True)

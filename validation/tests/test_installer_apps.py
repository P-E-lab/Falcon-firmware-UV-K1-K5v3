"""Actual linked ARM installer, NOR mocked: the Apps found in the slot's store
bank are moved in the v8 pool (same number, order, settings, content), a pool
too full is refused untouched, and no power cut loses an App."""
import random
from installer_harness import *

MAGIC = 0x31504146
NATIVE = 0x80000000
rnd = random.Random(5)
moved_only = {'on': True}


class Moved(Exception):
    pass


def progress(stage, error, *_):
    if stage == 5 and moved_only['on']:
        raise Moved()                       # bank erased, just before the payload is written
    ret()


stub('progress', progress)
stub('install_render', lambda *_: ret())


def base(p):
    return 0x102000 + 0x1000 * p if p < 128 else 0x1CA000 - 0x1000 * (p - 127)


def bank_pages(slot):
    first = 127 + (0x1CA000 - store_physical(slot, STORE_ASSET_SIZE)) // 0x1000
    return [first - i for i in range(12)]


HOST = [*range(96, 192), *range(95, -1, -1)]          # the order UV Studio takes pages in


def app(slot, pages, caps=0, version=2):
    assert slot not in pages
    body = struct.pack('<BB%dH' % len(pages), len(pages), 0, *pages)
    h = bytearray(rnd.randbytes(0x1000))
    h[0:64] = struct.pack('<IHBBIIHH16s16sIIHH', MAGIC, version, 1, 5, 4096 * len(pages), 0, 0, 1,
                          b'APP%d' % slot, b'1', 0x20000280, caps, 0, 0)
    h[0x60:0x100] = bytes([(slot * 7) % 96]) + b'\xff' * 0x9F
    h[0x64:0x66 + len(body)] = struct.pack('<H', zlib.crc32(body) & 0xFFFF) + body
    flash[base(slot):base(slot) + 0x1000] = h
    for p in pages:
        if not caps:
            flash[base(p):base(p) + 0x1000] = rnd.randbytes(0x1000)


def page_map(slot):
    h = flash[base(slot):base(slot) + 0x1000]
    if struct.unpack_from('<IH', h) != (MAGIC, 2):
        return None
    n = h[0x66]
    if n > 64 or zlib.crc32(bytes(h[0x66:0x68 + 2 * n])) & 0xFFFF != struct.unpack_from('<H', h, 0x64)[0]:
        return None
    return list(struct.unpack_from('<%dH' % n, h, 0x68))


def view(slot):
    """All an App is, but where its pages are."""
    m = page_map(slot)
    if m is None:
        return None
    h = bytes(flash[base(slot):base(slot) + 0x1000])
    return h[:0x64] + h[0xE8:] + b''.join(bytes(flash[base(p):base(p) + 0x1000]) for p in m)


def views():
    return {s: v for s in range(96) if (v := view(s)) is not None}


def blank(target):
    flash[:] = b'\xff' * len(flash)
    for p in range(192):                             # never erased, as in a used radio
        flash[base(p):base(p) + 0x1000] = rnd.randbytes(0x1000)
    for s in range(96):
        flash[base(s):base(s) + 4] = b'\xff' * 4
    sim.update(target=target, internal_matches=True, cut_after=None, mark=None)
    writes.clear(); restores.clear()


def fill(sizes):
    """Apps of `sizes` pages past the header, as UV Studio lays them out."""
    taken = set(range(len(sizes)))
    for slot, n in enumerate(sizes):
        pages = [p for p in HOST if p not in taken][:n]
        assert len(pages) == n
        taken.update(pages)
        app(slot, pages)
    return taken


def install():
    reset()
    try:
        return run()
    except Moved:
        return 'moved'


def check(before, slot):
    after = views()
    assert after == before, [s for s in before if after.get(s) != before[s]]
    maps = {s: page_map(s) for s in after}
    listed = [p for s, m in maps.items() for p in m]
    assert len(listed) == len(set(listed)) and not set(listed) & set(maps)
    bank = set(bank_pages(slot))
    for s, m in maps.items():
        caps = struct.unpack_from('<I', flash, base(s) + 52)[0]
        assert caps & NATIVE or not bank & set(m), s


# v8 with many Apps, then Falcon, in every slot.
for slot in range(5):
    blank(slot)
    fill([2] * 40 + [8, 1, 0, 12])           # 101 pages past the headers
    before = views()
    hit = sum(bool(set(page_map(s)) & set(bank_pages(slot))) for s in before)
    outside = bytes(flash[:0x102000]), bytes(flash[0x182000:0x18A000]), bytes(flash[0x1CA000:])
    assert hit and install() == 'moved'
    check(before, slot)
    assert outside == (bytes(flash[:0x102000]), bytes(flash[0x182000:0x18A000]), bytes(flash[0x1CA000:]))
    n = len(writes)
    assert install() == 'moved' and len(writes) == n + 3  # only the bank, its journal, the slot
    print('PASS slot %d: %d Apps moved out of the bank, all %d identical, same numbers' % (slot, hit, len(before)), flush=True)

# The whole install, Apps first; then no App in the bank: nothing written in the pool but the bank.
moved_only['on'] = False
for sizes in ([2] * 40 + [8, 1, 0, 12], [1] * 10):
    blank(3)
    fill(sizes)
    before = views()
    assert install() == 0 and installed(3) and restores == [3]
    check(before, 3)
lo = store_physical(3, STORE_ASSET_SIZE)
assert all(a < 0x102000 or lo <= a < lo + STORE_BANK_SIZE for _, a, _ in writes)
print('PASS whole install with and without Apps in the bank', flush=True)
moved_only['on'] = True

# Another Falcon's bank (declared or not), and a v7 App are respected.
blank(1)
fill([1] * 30)                                                 # pages 96..125
app(95, bank_pages(4), NATIVE)
flash[SLOT_BASE + 2 * SLOT_STRIDE:SLOT_BASE + 2 * SLOT_STRIDE + 64] = \
    struct.pack('<IHHII', 0x31424d46, 1, 1, 4096, 0) + b'Falcon 4K'.ljust(16, b'\0') + b'v4.1.0'.ljust(16, b'\0') + bytes(16)
flash[base(80):base(80) + 6] = struct.pack('<IH', MAGIC, 1)    # v7 fixed slot 40: pages 80, 81
app(60, [126, *bank_pages(1)])
keep = {p: bytes(flash[base(p):base(p) + 0x1000]) for p in [80, 81, 95, *bank_pages(2), *bank_pages(4)]}
before = views()
assert install() == 'moved'
check(before, 1)
assert keep == {p: bytes(flash[base(p):base(p) + 0x1000]) for p in keep}
print('PASS other Falcon banks, v7 Apps and the declarations untouched', flush=True)

# Pool too full: refused before any write, with the exact number of pages to free.
for spare in range(-1, 14):
    blank(4)
    fill([2] * 30 + [40])                                      # 100 pages past 31 headers: the bank is full
    used = set(range(31)) | {p for s in range(31) for p in page_map(s)}
    free = [p for p in range(191, -1, -1) if p not in used]
    need = len(used & set(bank_pages(4))) + 1
    keep_free = max(0, need + spare - 6)
    extra = free[keep_free:]
    slots = [p for p in extra if p < 96]
    rest = [p for p in extra if p >= 96]
    for s in slots:
        app(s, [])
    while rest:
        n, rest = rest[:60], rest[60:]
        s = next(x for x in range(31) if len(page_map(x)) == 2)
        app(s, page_map(s) + n)
    lacking = max(0, need - keep_free)
    before, image = views(), bytes(flash)
    code = install()
    if lacking:
        assert code == 0x10 and bytes(flash) == image and not writes and not restores
        assert u.mem_read(addr('install_missing'), 1)[0] == lacking, (u.mem_read(addr('install_missing'), 1)[0], lacking)
    else:
        assert code == 'moved'
        check(before, 4)
print('PASS pool full: untouched, exact number of pages to free; the last free page is enough', flush=True)


# Power cuts at every write and erase, whole or torn, then again during the next run.
def cut_write(a, p, n, *_):
    data = bytes(u.mem_read(p, n))
    k = n
    if cut['at'] is not None:
        cut['at'] -= 1
        if cut['at'] < 0:
            k = cut['part'] * n // 4
    assert valid_range(a, n) and all((o & v) == v for o, v in zip(flash[a:a + n], data)), hex(a)
    flash[a:a + k] = data[:k]
    if cut['at'] is not None and cut['at'] < 0:
        raise PowerCut()
    ops[0] += 1
    ret()


def cut_erase(a, n, *_):
    assert valid_range(a, n) and not (a | n) & 4095
    k = n
    if cut['at'] is not None:
        cut['at'] -= 1
        if cut['at'] < 0:
            k = cut['part'] * n // 4
    if k < n and cut['part'] == 2:                             # weak cells: every other byte erased
        flash[a:a + n:2] = b'\xff' * len(range(0, n, 2))
    else:
        flash[a:a + k] = b'\xff' * k
    if cut['at'] is not None and cut['at'] < 0:
        raise PowerCut()
    ops[0] += 1
    ret()


cut, ops = {'at': None, 'part': 0}, [0]
# The same CRC, computed here: hundreds of runs (the scenes above ran the ARM code).
if any(k.startswith('crc_update') for k in syms):
    stub('crc_update', lambda c, p, n, *_: ret(zlib.crc32(bytes(u.mem_read(p, n)), c ^ 0xFFFFFFFF) ^ 0xFFFFFFFF))
stub('INS_Write', cut_write)
stub('INS_Erase', cut_erase)


def scene():
    blank(4)
    fill([1] * 32 + [4, 1])                                     # pages 128..131, 132: 3 in the bank
    return views()


before = scene()
start = bytes(flash)
assert install() == 'moved'
check(before, 4)
total = ops[0]
assert page_map(32) and total > 100
count = 0
for at in range(total):
    for part in (0, 1, 2, 3) if at % 17 == 0 or at % 17 > 14 else (rnd.randrange(4),):
        flash[:] = start
        cuts = 0
        cut.update(at=at, part=part)
        while True:
            reset()
            try:
                run()
                raise AssertionError('install went on')
            except PowerCut:
                cuts += 1
                # often cut again, early in the recovery
                cut.update(at=rnd.randrange(40) if cuts < 4 and rnd.random() < .5 else None, part=rnd.randrange(4))
            except Moved:
                break
        cut.update(at=None)
        check(before, 4)
        count += 1
print('PASS %d power cuts over the %d writes and erases of a move: every App identical' % (count, total), flush=True)

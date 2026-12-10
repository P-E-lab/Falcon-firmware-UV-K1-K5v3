"""Actual ARM: the Falcon messages (app/messages.c, 4.1.0). FMessage's
service writes its messages to the POCSAG journal at 0x182000 (records of
type 'M', payload: arrival number, sender, text; a session marker 's' before
the first message since power-on) without the sector cache; 0x012000 is
never touched. The MESSAGES page lists the 32 newest messages only (never a
POCSAG page), newest first, with a marker between two sessions; delete
clears one byte; CLEAR ALL deletes the messages and leaves the pages."""
from harness import *

BASE, SECTOR, SECTORS = 0x182000, 0x1000, 8
HDR, REC = 12, 8           # sector header, record header (payload at +8)
erases, programs = [], []


def program(a, p, n, *unused):
    assert BASE <= a and a + n <= BASE + SECTORS * SECTOR, hex(a)
    data = u.mem_read(p, n)
    for i in range(n):
        flash[a + i] &= data[i]  # NOR programming only clears bits
    programs.append((a, n))
    ret()


def erase(a, *unused):
    a -= a % SECTOR
    assert BASE <= a < BASE + SECTORS * SECTOR, hex(a)
    erases.append(a)
    flash[a:a + SECTOR] = b'\xff' * SECTOR
    ret()


stub('PY25Q16_ProgramRaw', program)
stub('PY25Q16_EraseRaw', erase)
stub('PY25Q16_WriteBuffer', lambda *a: (_ for _ in ()).throw(AssertionError('no cached write')))
OLD = bytes(flash[0x012000:0x014000])

MSG = 0x20003800      # what FMessage hands over: callsign, 2 bytes, text
ROWS = 0x20003900     # MSG_Row_t rows[7]
OUT = 0x20003A00      # ordinal, messages
ROW = 28              # sizeof(MSG_Row_t): id, marker, line[22]


def save(cs, text):
    u.mem_write(MSG, cs.encode() + b'\0\1' + text.encode())
    call('MSG_Save', MSG, len(text), count=20000000)


def call6(name, a0, a1, a2, a3, a4, a5):
    for reg, value in zip(regs, (a0, a1, a2, a3)):
        u.reg_write(reg, value)
    u.mem_write(0x20004000, struct.pack('<II', a4, a5))
    u.reg_write(UC_ARM_REG_SP, 0x20004000)
    u.reg_write(UC_ARM_REG_LR, STOP | 1)
    u.emu_start(addr(name) | 1, STOP, count=50000000)
    return u.reg_read(UC_ARM_REG_R0)


numbers = []


def fetch(first=0, count=7, selected=0xFFFF):
    u.mem_write(OUT, b'\0' * 4)
    assert call('APP_NativeBegin', 14)
    total = call6('MSG_Fetch', first, ROWS, count, selected, OUT, OUT + 2)
    call('APP_NativeEnd')
    rows = []
    for i in range(min(count, max(0, total - first))):
        slot, marker, line = struct.unpack_from('<IB22s', u.mem_read(ROWS + i * ROW, ROW))
        line = line.split(b'\0')[0].decode()          # "01-AB: " and 14 characters
        rows.append('----' if marker else line[3:5] + ':' + line[7:])
        if not marker:
            numbers.append(int(line[:2]) if line[:2].isdigit() else 0)   # the arrival number
    ordinal, messages = struct.unpack('<HH', u.mem_read(OUT, 4))
    return total, rows, ordinal, messages


def records():
    """The journal's records of sector 0, in order: (type, deleted, payload)."""
    out, off = [], HDR
    while True:
        t, d, n = flash[BASE + off], flash[BASE + off + 1], struct.unpack_from('<H', flash, BASE + off + 2)[0]
        if n == 0xFFFF:
            return out
        out.append((chr(t), d, bytes(flash[BASE + off + REC:BASE + off + REC + n])))
        off += REC + n + 2


def page(ric, text):  # a POCSAG page, as POCSAG Scan and the VFO write it
    p = struct.pack('<IIIhHBBH', ric, 0, 17351250, -89, 0xFFFF, 3, 0, len(text)) + text.encode()
    u.mem_write(0x20003C00, p)
    return call('PLOG_Append', 0x20003C00, len(p), count=20000000)


assert u.mem_read(addr('sessionPending'), 1)[0] == 1  # set from power-on: no app launch sets it
# A blank journal: the first session starts with its marker, then the messages.
put8(addr('sessionPending'), 1)  # as at power-on
save('AA', 'HELLO')
save('CD', 'RDV AU COL 14H ON SE RETROUVE AU PARKING DU HAUT, PRES DU REFUGE!')
rec = records()
assert [r[0] for r in rec] == ['s', 'M', 'M'], rec
assert rec[1][2] == b'\x01AAHELLO' and rec[2][2][:3] == b'\x02CD' and len(rec[2][2]) == 3 + 64, rec
assert not erases or erases == [BASE]  # the first sector started once
total, rows, ordinal, messages = fetch(selected=1)
assert rows == ['CD:RDV AU COL 14H', 'AA:HELLO'] and (total, ordinal, messages) == (2, 2, 2), rows
assert numbers[-2:] == [2, 1], numbers
print('PASS records in the POCSAG journal: marker, then messages, outside the sector cache', flush=True)

# POCSAG pages between them are never listed here, nor messages on the POCSAG page.
p1 = page(1234567, 'ALERTE')
total, rows, ordinal, messages = fetch()
assert rows == ['CD:RDV AU COL 14H', 'AA:HELLO'], rows
r = call('PLOG_Read', p1, 0x20003D00, 0)
mk = call('PLOG_Prev', p1, count=20000000)  # the first page since power-on: its marker first
assert call('PLOG_Read', mk, 0x20003D00, 0) == (1 << 32) - 1  # PLOG_SESSION
cd = call('PLOG_Prev', mk, count=20000000)  # the message before them
assert r == 20 + 6 and call('PLOG_Read', cd, 0x20003D00, 0) == (1 << 32) - 2  # PLOG_SKIP
print('PASS a POCSAG page in the journal: not on the MESSAGES page; a message is no POCSAG page; the first '
      'page since power-on preceded by its marker', flush=True)

# A second session: a marker between the two sessions, never above the newest.
put8(addr('sessionPending'), 1)  # as at power-on
save('EF', 'SECOND SESSION')
total, rows, ordinal, messages = fetch(selected=0)
assert rows == ['EF:SECOND SESSION', '----', 'CD:RDV AU COL 14H', 'AA:HELLO'], rows
assert (total, ordinal, messages) == (4, 1, 3)
total, rows, ordinal, messages = fetch(first=2, count=2, selected=3)
assert rows == ['CD:RDV AU COL 14H', 'AA:HELLO'] and ordinal == 3, rows
print('PASS a dotted marker between two sessions; counter counts messages only', flush=True)

# Delete: one byte cleared, no erase; a marker left alone is not shown.
ef = call('PLOG_Prev', 0, count=20000000)
erases.clear()
assert call('APP_NativeBegin', 14)
call('MSG_Delete', ef, count=20000000)
call('APP_NativeEnd')
assert flash[ef + 1] == 0 and not erases
total, rows, ordinal, messages = fetch()
assert rows == ['CD:RDV AU COL 14H', 'AA:HELLO'] and messages == 2, rows
save('XY', 'AFTER DELETE')  # the deleted EF keeps its number 3
numbers.clear()
assert fetch()[1][0] == 'XY:AFTER DELETE' and numbers[0] == 4, numbers
print('PASS delete clears one byte; an orphan marker is not listed', flush=True)

# Many messages, pages among them: the newest 32 messages are listed.
for i in range(120):
    if i % 10 == 0:
        put8(addr('sessionPending'), 1)  # as at power-on
        page(5000 + i, 'PAGE %03u' % i)
    save('%02u' % (i % 100), 'MESSAGE %03u' % i)
total, rows, ordinal, messages = fetch(count=7, selected=0)
assert messages == 32 and ordinal == 1, (messages, ordinal)
for first in range(7, total, 7):  # the rows buffer holds seven rows
    rows += fetch(first=first, count=7)[1]
listed = [r for r in rows if r != '----']
assert listed == ['%02u:MESSAGE %03u' % (i % 100, i) for i in range(119, 87, -1)], listed[:3]
numbers.clear()
for first in range(0, total, 7):
    fetch(first=first, count=7)
assert numbers == [(4 + i) % 32 + 1 for i in range(119, 87, -1)], numbers  # 01..32, then 01 again
assert rows.count('----') == 3 and rows[0] != '----' and rows[-1] != '----', rows
print('PASS the 32 newest messages, newest first, numbers 01..32 then 01 again, pages skipped', flush=True)

# CLEAR ALL deletes the messages only: the POCSAG pages stay.
assert call('APP_NativeBegin', 14)
call('MSG_Clear', count=20000000)
call('APP_NativeEnd')
assert fetch() == (0, [], 0, 0)
r = call('PLOG_Read', p1, 0x20003D00, 0)
assert r == 26, r
save('ZZ', 'FIRST AGAIN')
assert fetch()[1] == ['ZZ:FIRST AGAIN']
assert call('APP_NativeBegin', 14)
call('MSG_Clear', count=20000000)
call('APP_NativeEnd')
print('PASS CLEAR ALL deletes the messages, the POCSAG pages stay', flush=True)
assert bytes(flash[0x012000:0x014000]) == OLD
print('PASS 0x012000 never touched', flush=True)

# The MESSAGES page keys (HandleKeyMessages): M opens, 6 deletes and closes,
# EXIT closes; CLEAR ALL? clears on M, cancels on EXIT.
KEY_6, KEY_MENU, KEY_UP, KEY_DOWN, KEY_EXIT = 6, 10, 11, 12, 13
for f in ['ST7565_BlitStatusLine', 'ST7565_BlitFullScreen']:
    if f in sym or any(k.startswith(f + '.') for k in sym):
        stub(f, lambda *a: ret())
save('GH', 'AFTER')
save('IJ', 'ONE')
save('KL', 'TWO')
put8(addr('historyMessages'), 1)
put16(addr('msgIndex'), 0)
assert call('APP_NativeBegin', 14)
call('RenderJournalNative', count=50000000)
call('APP_NativeEnd')
assert u.mem_read(addr('msgCount'), 2) == b'\x03\x00'  # KL, IJ, GH (one session)
key = lambda k: call('HandleKeyMessages', k, count=50000000)
key(KEY_DOWN)
assert u.mem_read(addr('msgIndex'), 1)[0] == 1
key(KEY_MENU)
assert u.mem_read(addr('msgOpen'), 1)[0] == 1
key(KEY_DOWN)  # an open message ignores the arrows
assert u.mem_read(addr('msgIndex'), 1)[0] == 1
key(KEY_EXIT)
assert u.mem_read(addr('msgOpen'), 1)[0] == 0
ask = lambda: u.mem_read(addr('msgAsk'), 1)[0]
key(KEY_MENU)
key(KEY_6)  # DELETE? over the open message
assert ask() == 1 and u.mem_read(addr('msgOpen'), 1)[0] == 1
key(KEY_EXIT)  # cancelled: still open, nothing deleted
assert ask() == 0 and u.mem_read(addr('msgOpen'), 1)[0] == 1 and fetch()[3] == 3
key(KEY_6)
key(KEY_MENU)  # deleted (IJ), back to the list, Deleted bubble
assert ask() == 0 and u.mem_read(addr('msgOpen'), 1)[0] == 0
assert fetch()[1] == ['KL:TWO', 'GH:AFTER'], fetch()[1]
put8(addr('msgAsk'), 2)  # CLEAR ALL? (6 long)
key(KEY_EXIT)
assert ask() == 0 and fetch()[3] == 2
put8(addr('msgAsk'), 2)
key(KEY_MENU)
assert ask() == 0 and fetch()[3] == 0
print('PASS keys: arrows, M opens, EXIT returns; DELETE? and CLEAR ALL?: M confirms, EXIT cancels', flush=True)

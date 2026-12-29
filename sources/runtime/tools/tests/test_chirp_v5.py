"""CHIRP 5.0.0: VFODBM (0x00A15C bit 1), AprsRx / AprsAk (0x00A1CE) and MyCall (0x00A1D0) at the firmware's
addresses, read and written as it does; the upload writes them only when changed and keeps the radio's own
beacon bit (4K and 1K)."""
import ast, re, types
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
define = lambda name: int(re.search(r'#define %s\s+(0x[0-9A-Fa-f]+)u' % name, (ROOT / 'App/settings.h').read_text()).group(1), 16)
assert define('APRS_SETTING_ADDR') == 0xA1CE and define('SETTINGS_MY_CALL_ADDR') == 0xA1D0
assert define('APRS_BEACON_FREQ_ADDR') == 0xA1DA, 'first byte after the range the driver touches'
settings = (ROOT / 'App/settings.c').read_text()
assert 'gSetting_vfo_dbm = Data[4] != 0xFF && ((Data[4] >> 1) & 0x01)' in settings


class Setting:
    def __init__(self, name, value, changed=True):
        self.name, self.value, self._changed = name, value, changed

    def get_name(self):
        return self.name

    def changed(self):
        return self._changed


class Mem:
    """The driver's memory object, over real bytes for the fields tested."""
    FIELDS = {'set_tmr': (0xA15C, 0, 1), 'vfo_dbm': (0xA15C, 1, 1), 'button_invert': (0xA15C, 2, 1),
              'set_off_tmr': (0xA15C, 3, 5), 'aprs_options': (0xA1CE, 0, 8), 'aprs_marker': (0xA1CF, 0, 8)}

    def __init__(self, raw):
        object.__setattr__(self, 'raw', raw)

    def __getattr__(self, n):
        if n == 'my_call':
            return bytes(self.raw[0xA1D0:0xA1DA]).decode('latin-1')
        a, shift, bits = self.FIELDS[n]
        return self.raw[a] >> shift & (1 << bits) - 1

    def __setattr__(self, n, v):
        if n == 'my_call':
            assert len(v) == 10
            self.raw[0xA1D0:0xA1DA] = v.encode('latin-1')
            return
        a, shift, bits = self.FIELDS[n]
        assert 0 <= v < 1 << bits
        self.raw[a] = self.raw[a] & ~((1 << bits) - 1 << shift) | v << shift


def firmware_a15c(b):  # settings.c: SetTmr, VFODBM, BtnInv
    return bool(b & 1), b != 0xFF and bool(b & 2), b != 0xFF and bool(b & 4)


for edition in ('4k', '1k'):
    path = ROOT / f'chirp/falcon{edition}.chirp.v5.0.0.py'
    src = path.read_text()
    assert src == (ROOT.parents[1] / f'chirp/{path.name}').read_text(), 'both copies alike'
    fmt = src.split('MEM_FORMAT = """', 1)[1].split('"""', 1)[0]
    assert re.search(r'u8 set_off_tmr:5,\s*button_invert:1,\s*vfo_dbm:1,\s*set_tmr:1;', fmt)
    assert re.search(r'#seekto 0x00A1CE;\s*u8 aprs_options;[^\n]*\s*u8 aprs_marker;\s*char my_call\[10\];', fmt)
    tree = ast.parse(src)
    ns = {'re': re, 'RadioSetting': Setting, 'LOG': types.SimpleNamespace(debug=lambda *a: None),
          'errors': types.SimpleNamespace(RadioError=RuntimeError),
          'chirp_common': types.SimpleNamespace(Status=lambda: types.SimpleNamespace(cur=0, max=0, msg=''))}
    run = lambda n: exec(compile(ast.Module(body=[n], type_ignores=[]), str(path), 'exec'), ns)
    for n in tree.body:
        if isinstance(n, ast.Assign):
            try:
                run(n)
            except Exception:
                pass
        elif isinstance(n, ast.FunctionDef):
            run(n)
    cls = next(n for n in tree.body if isinstance(n, ast.ClassDef) and n.name == 'UVK5RadioEgzumer')
    run(next(n for n in cls.body if isinstance(n, ast.FunctionDef) and n.name == 'set_settings'))

    def radio(raw):
        r = types.SimpleNamespace(_memobj=Mem(raw), _supports_navigation=lambda: True, get_mmap=lambda: bytes(raw),
                                  status_fn=lambda s: None, upload_calibration=False, FIRMWARE_VERSION='')
        for n in ('volume', 'listenbw', 'sqlscn', 'sqlhys', 'scanmenu', 'keys', 'aprs', 'my_call'):
            setattr(r, 'upload_' + n, False)
        r.set_settings = types.MethodType(ns['set_settings'], r)
        return r

    blank = lambda: bytearray(b'\xff' * (int(re.search(r'\nMEM_SIZE =\s+(0x\w+)', src).group(1), 16) + 1))
    raw = blank()
    r = radio(raw)
    # 0xA15C never written: each option alone, the others as the firmware read them
    r.set_settings([Setting('vfo_dbm', 1)])
    assert firmware_a15c(raw[0xA15C]) == (True, True, False), hex(raw[0xA15C])
    r.set_settings([Setting('button_invert', 1), Setting('vfo_dbm', 0)])
    assert firmware_a15c(raw[0xA15C]) == (True, False, True), hex(raw[0xA15C])
    raw[0xA15C] = 0xFF
    r.set_settings([Setting('set_tmr', 1, False), Setting('vfo_dbm', 0, False)])
    assert firmware_a15c(raw[0xA15C]) == (True, False, False), hex(raw[0xA15C])
    assert not r.upload_aprs and not r.upload_my_call
    # APRS: without the marker all off, whatever the byte
    assert ns['aprs_options'](r._memobj) == 0 and ns['my_call_text'](r._memobj.my_call) == ''
    r.set_settings([Setting('aprs_ack', 1)])
    assert raw[0xA1CE:0xA1D0] == b'\x02\xa8' and r.upload_aprs and not r.upload_my_call
    r.set_settings([Setting('my_call', 'f4abc')])
    assert raw[0xA1D0:0xA1DA] == b'F4ABC' + bytes(5) and r.upload_my_call
    assert ns['my_call_text'](r._memobj.my_call) == 'F4ABC'

    def upload(r, live):
        """What the upload writes, the radio holding `live`."""
        out = bytearray(live)
        ns['_sayhello'] = lambda s: 'FALCON 5.0.0'
        ns['_readmem'] = lambda s, a, n: bytes(live[a:a + n])
        ns['_resetradio'] = lambda s: None
        touched = set()

        def write(s, dat, a):
            out[a:a + len(dat)] = dat
            touched.update(range(a, a + len(dat)))
        ns['_writemem'] = write
        r.pipe = types.SimpleNamespace(timeout=0)
        assert ns['do_upload'](r)
        return out, touched

    live = blank()
    live[0xA180:0xA1DE] = bytes(range(0x5E))
    live[0xA1CE:0xA1D0] = b'\x05\xa8'  # AprsRx and AprsBn on the radio
    r._memobj.aprs_options = 0x06      # an image of another radio: its beacon must not come over, nor be lost
    r.upload_my_call = True
    out, touched = upload(r, live)
    assert out[0xA1CE:0xA1D0] == b'\x06\xa8' and out[0xA1D0:0xA1DA] == b'F4ABC' + bytes(5), bytes(out[0xA1CE:0xA1DA])
    assert out[0xA180:0xA1CE] == live[0xA180:0xA1CE] and out[0xA1DA:0xA1DE] == live[0xA1DA:0xA1DE]
    assert not r.upload_aprs and not r.upload_my_call
    live[0xA1CE] = 0x00
    r.upload_aprs = True
    assert upload(r, live)[0][0xA1CE] == 0x02, 'beacon off on the radio: stays off'
    _, touched = upload(r, live)
    assert not touched & set(range(0xA174, 0xB000)), 'nothing there without a change'
    print(edition, 'ok')
print('PASS CHIRP 5.0.0: VFODBM, AprsRx, AprsAk, MyCall as the firmware reads them; beacon and lists memory of the radio kept')

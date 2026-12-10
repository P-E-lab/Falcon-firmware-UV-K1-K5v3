"""CHIRP 4.1.0: RxMode with SGL SCOPE, SSWBip, SSWRng (0x00A00A) and ChSort (0x00A005), read and written
as the firmware's settings.c does (4K and 1K)."""
import ast, re, types
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class Setting:
    def __init__(self, name, value, changed=True):
        self.name, self.value, self._changed = name, value, changed

    def get_name(self):
        return self.name

    def changed(self):
        return self._changed


def firmware_rx(b):  # settings.c: 0x00A00A
    mode = ('ML' if b & 8 else 'FULL') if b & 4 else 'DUAL' if b & 1 else 'SINGLE'
    valid = (b & 0xC0) == 0
    return (mode if valid else 'SINGLE', valid and (b & 0x0D) == 0x08, (b & 0xD0) == 0x10, (b & 0xE0) == 0x20,
            ((b >> 1) & 1) == 1 if valid else True)


def firmware_a005(b):  # settings.c: 0x00A005 (light RX, VOX, ChSort NUMBER)
    return bool(b & 2), b != 0xFF and bool(b & 1), b != 0xFF and bool(b & 4)


def a005(m):
    return m.unused_a005 << 3 | m.ch_sort << 2 | m.flashlight_rx << 1 | m.vox_switch


for edition in ('4k', '1k'):
    path = ROOT / f'chirp/falcon{edition}.chirp.v4.1.0.py'
    src = path.read_text()
    fmt = src.split('MEM_FORMAT = """', 1)[1].split('"""', 1)[0]
    assert re.search(r'u8 unused_a005:5,\s*ch_sort:1,\s*flashlight_rx:1,\s*vox_switch:1;', fmt)
    tree = ast.parse(src)
    ns = {}
    keep = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in ('a005_erased', 'a005_written',
                                                                                   'sonic_rx_config')]
    keep += [n for n in tree.body if isinstance(n, ast.Assign) and isinstance(n.targets[0], ast.Name) and
             n.targets[0].id in ('RX_MODE_LIST', 'RX_MODE_VALUES', 'TONE_1750_VALUES', 'CH_SORT_LIST')]
    exec(compile(ast.Module(body=keep, type_ignores=[]), str(path), 'exec'), ns)
    for n in tree.body:  # the driver's other module constants set_settings looks up
        if isinstance(n, ast.Assign) and isinstance(n.targets[0], ast.Name) and n.targets[0].id.isupper():
            try:
                exec(compile(ast.Module(body=[n], type_ignores=[]), str(path), 'exec'), ns)
            except Exception:
                pass
    cls = next(n for n in tree.body if isinstance(n, ast.ClassDef) and n.name == 'UVK5RadioEgzumer')
    node = next(n for n in cls.body if isinstance(n, ast.FunctionDef) and n.name == 'set_settings')
    ns['RadioSetting'] = Setting
    exec(compile(ast.Module(body=[node], type_ignores=[]), str(path), 'exec'), ns)
    m = types.SimpleNamespace(crossband=0xFF, unused_a005=0x1F, ch_sort=1, flashlight_rx=1, vox_switch=1,
                              vox_level=0xFF)
    radio = types.SimpleNamespace(_memobj=m)
    radio.set_settings = types.MethodType(ns['set_settings'], radio)
    # the RxMode index shown, as get_settings computes it
    expr = re.search(r'RadioSettingValueList\(RX_MODE_LIST, current_index=(.*?)\)\n', src, re.S).group(1)
    shown = lambda b: ns['RX_MODE_LIST'][eval('(' + expr + ')', {'rx_config': ns['sonic_rx_config'](b)})]
    names = {'SINGLE': 'SINGLE', 'SGL SCOPE': 'SINGLE', 'DUAL': 'DUAL', 'FULL (Triple / Quad watch)': 'FULL',
             'ML WATCH': 'ML'}
    for i, label in enumerate(ns['RX_MODE_LIST']):  # every RxMode, written then read back by both
        for extra in (0, 0x10, 0x20, 0x32):
            m.crossband = extra
            radio.set_settings([Setting('rx_mode', i)])
            fw = firmware_rx(m.crossband)
            assert shown(m.crossband) == label and fw[0] == names[label], (label, hex(m.crossband))
            assert fw[1] == (label == 'SGL SCOPE') and fw[2:] == (bool(extra & 0x10), bool(extra & 0x20),
                                                                 bool(extra & 2)), (label, extra, fw)
    m.crossband = 0x08 | 2  # SGL SCOPE, tone 1750: SSWBip and SSWRng set and cleared, the rest kept
    radio.set_settings([Setting('ssw_bip', 1), Setting('ssw_rng', 1)])
    assert firmware_rx(m.crossband) == ('SINGLE', True, True, True, True), hex(m.crossband)
    radio.set_settings([Setting('ssw_bip', 0), Setting('tone_1750', 1)])  # TONE_1750_LIST[1]: OFF
    assert firmware_rx(m.crossband) == ('SINGLE', True, False, True, False), hex(m.crossband)
    m.crossband = 0x08  # SGL SCOPE changed to ML WATCH: SSWRng kept
    radio.set_settings([Setting('ssw_rng', 1), Setting('rx_mode', 4)])
    assert firmware_rx(m.crossband) == ('ML', False, False, True, False), hex(m.crossband)
    # ChSort: 0x00A005 never written reads LIST, VOX off, light RX on; a VOX save leaves it so
    assert ns['a005_erased'](m) and firmware_a005(a005(m)) == (True, False, False)
    radio.set_settings([Setting('vox', 0, False)])
    assert a005(m) != 0xFF and firmware_a005(a005(m)) == (True, False, False), hex(a005(m))
    m.unused_a005, m.ch_sort, m.flashlight_rx, m.vox_switch = 0x1F, 1, 1, 1
    radio.set_settings([Setting('ch_sort', 1)])
    assert firmware_a005(a005(m)) == (True, False, True), hex(a005(m))
    radio.set_settings([Setting('ch_sort', 0)])
    assert firmware_a005(a005(m)) == (True, False, False), hex(a005(m))
    m.flashlight_rx, m.vox_switch = 0, 1  # written bytes keep their other fields
    radio.set_settings([Setting('ch_sort', 1)])
    assert firmware_a005(a005(m)) == (False, True, True), hex(a005(m))
print('PASS CHIRP 4.1.0: RxMode with SGL SCOPE, SSWBip, SSWRng and Tone in one byte, each kept when another '
      'changes; ChSort in 0x00A005 (never written: LIST), as the firmware reads them (4K and 1K)')

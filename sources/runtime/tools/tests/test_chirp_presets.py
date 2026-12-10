"""CHIRP 4.1.0 band presets: the four attribute bits, the display column and the settings groups."""
import ast, re, types
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class Attr:  # one band's attribute record: compander (2 bits), un1, un2
    def __init__(self):
        self.compander = self.un1 = self.un2 = 0


class Setting:
    def __init__(self, name, value, changed=True):
        self.name, self.value, self._changed = name, value, changed

    def get_name(self):
        return self.name

    def changed(self):
        return self._changed


for edition, first, last in (('4k', 4067, 4096), ('1k', 995, 1024)):
    path = ROOT / f'chirp/falcon{edition}.chirp.v4.1.0.py'
    src = path.read_text()
    fmt = src.split('MEM_FORMAT = """', 1)[1].split('"""', 1)[0]
    assert re.search(r'u8 exclude:1,\s*un2:1,\s*un1:1,\s*compander:2,\s*band:3;', fmt)
    assert f'BAND_FIRST = {first}' in src and f'MR_CHANNELS_MAX = {last - (4096 - 4096 if edition == "4k" else 0)}' in src
    tree = ast.parse(src)
    cls = next(n for n in tree.body if isinstance(n, ast.ClassDef) and n.name == 'UVK5RadioEgzumer')
    ns = {'BAND_FIRST': first, 'MR_CHANNELS_MAX': last, 'BAND_NAME_LEN': 8}
    for name in ('_band_preset_bits', '_set_band_preset_bits', '_band_preset_text'):
        node = next(n for n in cls.body if isinstance(n, ast.FunctionDef) and n.name == name)
        exec(compile(ast.Module(body=[node], type_ignores=[]), str(path), 'exec'), ns)
    radio = types.SimpleNamespace(_memobj=types.SimpleNamespace(ch_attr=[Attr() for _ in range(last)]))
    for name in ('_band_preset_bits', '_set_band_preset_bits', '_band_preset_text'):
        setattr(radio, name, types.MethodType(ns[name], radio))
    i = first - 1
    assert radio._band_preset_text(i) == '-'
    for bits in range(16):  # every combination round-trips through the three fields
        radio._set_band_preset_bits(i, bits)
        assert radio._band_preset_bits(i) == bits
        a = radio._memobj.ch_attr[i]
        assert (a.compander, a.un1, a.un2) == (bits & 3, bits >> 2 & 1, bits >> 3 & 1)
    radio._set_band_preset_bits(i, 0b0101)
    assert radio._band_preset_text(i) == 'P1 P3'
    radio._set_band_preset_bits(i, 0b1010)
    assert radio._band_preset_text(i) == 'P2 P4'
    # The settings: the unchanged ones leave the bits alone, a changed one sets or clears one bit.
    node = next(n for n in cls.body if isinstance(n, ast.FunctionDef) and n.name == 'set_settings')
    ns2 = dict(ns, RadioSetting=Setting)
    exec(compile(ast.Module(body=[node], type_ignores=[]), str(path), 'exec'), ns2)
    radio.set_settings = types.MethodType(ns2['set_settings'], radio)
    radio._memobj = radio._memobj
    radio._set_band_preset_bits(i, 0b1010)
    radio.set_settings([Setting('bp0_0', 1, False), Setting('bp0_0', 1, True), Setting('bp3_0', 0, True)])
    assert radio._band_preset_bits(i) == 0b0011, bin(radio._band_preset_bits(i))
    # 4.1.0 keeps a band's presets through set_memory, and a band's own compander is not editable.
    assert 'keep = self._band_preset_bits(number)' in src
    assert 'self._set_band_preset_bits(number, keep)' in src
    assert 'mem.extra["compander"].value.set_mutable(False)' in src
print('PASS CHIRP 4.1.0 band presets: 4 bits in compander/un1/un2 (4K and 1K), P1..P4 column text, settings set one bit each')

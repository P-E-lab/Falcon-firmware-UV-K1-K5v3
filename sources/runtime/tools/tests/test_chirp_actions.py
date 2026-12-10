"""CHIRP drivers (4K and 1K): the key actions (KEYACTIONS_LIST / KEYACTIONS_SUPPORTED) and the FKeys function
table match the firmware's ACTION_OPT_t (settings.h) and the FKeys app (fkeys_app.c): same ids, POCSAG = 32,
no BAND SCAN / SPECTRE VFO (30 and 31 removed)."""
import ast, re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT.parent
settings = (ROOT / 'App/settings.h').read_text()
body = settings.split('enum ACTION_OPT_t {', 1)[1].split('};', 1)[0]
body = re.sub(r'/\*.*?\*/|//[^\n]*', '', body, flags=re.S)
ids, n = {}, 0
for item in body.split(','):
    m = re.match(r'\s*(ACTION_OPT_\w+)\s*(?:=\s*(\d+))?\s*$', item)
    if not m:
        continue
    n = int(m.group(2)) if m.group(2) else n
    ids[m.group(1)] = n
    n += 1
assert ids['ACTION_OPT_POCSAG'] == 32 and ids['ACTION_OPT_FMESSAGE'] == 29, ids
removed = {30, 31}
live = {v for k, v in ids.items() if k != 'ACTION_OPT_LEN'}
assert not (removed & live), 'ids 30/31 must stay removed in the firmware'
names = {ids['ACTION_OPT_POCSAG']: 'POCSAG', ids['ACTION_OPT_FMESSAGE']: 'FMESSAGE', ids['ACTION_OPT_MESSAGES']: 'MESSAGES',
         ids['ACTION_OPT_REVERSE']: 'REVERSE FQ', ids['ACTION_OPT_VOX']: 'VOX', ids['ACTION_OPT_HISTORY']: 'HISTORY',
         ids['ACTION_OPT_VFO_AB']: 'VFO A/B', ids['ACTION_OPT_PTT2']: 'PTT 2'}

fkeys = (SRC / 'fkeys/keys/fkeys_app.c').read_text()
assert '{32, "POCSAG"}' in fkeys and 'BAND SCAN' not in fkeys and 'SPECTRE VFO' not in fkeys

for edition in ('4k', '1k'):
    src = (ROOT / f'chirp/falcon{edition}.chirp.v4.1.0.py').read_text()
    lst = ast.literal_eval(re.search(r'KEYACTIONS_LIST = (\[.*?\])', src, re.S).group(1))
    sup = ast.literal_eval(re.search(r'KEYACTIONS_SUPPORTED = (\[.*?\])', src).group(1))
    assert len(lst) == ids['ACTION_OPT_POCSAG'] + 1 == ids['ACTION_OPT_LEN'], (edition, len(lst))
    for i, name in names.items():
        assert lst[i] == name, (edition, i, lst[i], name)
    assert 32 in sup and not (removed & set(sup)), (edition, sup)
    assert 'BAND SCAN' not in src and 'SPECTRE VFO' not in src, edition
    funcs = ast.literal_eval(re.search(r'FKEYS_FUNCS = (\[.*?\])\n', src, re.S).group(1))
    assert (32, 'POCSAG') in funcs and not [c for c, _ in funcs if c in removed], (edition, funcs)
    print(edition, 'ok')
print('PASS')

"""Actual ARM: F4HWN v8's Spectrum app in Falcon 5.0, on radio_ctl (app_overlay.c).
A simulated BK4829 holds one carrier 200 kHz above the VFO: the app sweeps, stops
on it, opens the speaker, leaves with EXIT, its stack above the RAM an app may take."""
from harness import *

_pool = Path(__file__).with_name('test_app_pool_arm.py')
exec(compile(_pool.read_text().split('before = bytes(flash[')[0], str(_pool), 'exec'))

VFO, CARRIER = 14500000, 14520000
chip = {0x30: 0xBFF1, 0x37: 0x1D0F, 0x3D: 0x2AAB, 0x43: 0x4048, 0x47: 0x6042, 0x48: 0xB3A8, 0x7E: 0x302E}
swept, audio, frames, polls = set(), [], [], [0]


def read(r, *_):
    r &= 0xFF
    f = chip.get(0x38, 0) | chip.get(0x39, 0) << 16
    if r == 0x67:
        swept.add(f)
        return ret(300 if abs(f - CARRIER) < 1300 else 90)
    ret({0x63: 20, 0x65: 30}.get(r, chip.get(r, 0)))


for n in ['BACKLIGHT_TurnOn', 'BACKLIGHT_Update', 'BACKLIGHT_SetBrightness', 'ST7565_BlitStatusLine', 'ST7565_BlitLine',
          'RADIO_SetupRegisters', 'RADIO_SelectVfos', 'RADIO_ConfigureChannel', 'FUNCTION_Select',
          'BOARD_ADC_GetBatteryInfo', 'SPI_WriteByte', 'ST7565_FixInterfGlitch', 'SYSTICK_DelayUs']:
    if any(k == n or k.startswith(n + '.') for k in sym):
        stub(n, lambda *a: ret())
for n in sym:
    if n.startswith('BK1080_'):
        stub(n, lambda *a: ret())
stub('BK4819_ReadRegister', read)


stub('BK4819_WriteRegister', lambda r, v, *a: (chip.__setitem__(r & 0xFF, v & 0xFFFF), ret()))


def amplifier(uc, access, a, n, v, _):          # PA8, by GPIOA's BSRR and BRR
    bits = v & 0xFFFFFFFF
    on = a == 0x50000018 and bits >> 8 & 1
    if on or (a == 0x50000018 and bits >> 24 & 1) or (a == 0x50000028 and bits >> 8 & 1):
        audio.append((bool(on), chip.get(0x38, 0) | chip.get(0x39, 0) << 16))


u.hook_add(UC_HOOK_MEM_WRITE, amplifier, begin=0x50000018, end=0x5000002B)
tick = addr('gGlobalSysTickCounter')
stub('SYSTEM_DelayMs', lambda ms, *a: (put32(tick, get32(tick) + max(1, ms // 10)), ret()))
for n in ['gRxVfo', 'gTxVfo', 'gCurrentVfo']:
    put32(addr(n), eep + vfooff)
put32(eep + vfooff + prx, eep + vfooff)
put32(eep + vfooff + ptx, eep + vfooff)
put32(eep + vfooff, VFO)
put8(addr('gBatteryDisplayLevel'), 5)
LIMIT = 600


def key(*a):
    polls[0] += 1
    put32(tick, get32(tick) + 1)
    if polls[0] == LIMIT:
        frames.append(bytes(u.mem_read(addr('gFrameBuffer'), 896)))
    ret(13 if polls[0] > LIMIT and polls[0] // 8 % 2 else 19)


stub('KEYBOARD_GetKey', key)
stub('KEYBOARD_Poll', key)
assert host_install(V8 / 'Spectrum.app', 0) == 0
low = [0x20004000]
u.hook_add(UC_HOOK_CODE, lambda uc, *a: low.__setitem__(0, min(low[0], uc.reg_read(UC_ARM_REG_SP))))
before = {r: chip[r] for r in (0x30, 0x37, 0x3D, 0x43, 0x47, 0x48, 0x7E)}
assert call('app_launch', 0, count=300000000) == 0
if os.environ.get('SHOW'):
    for y in range(56):
        print(''.join('#' if frames[0][y // 8 * 128 + x] >> y % 8 & 1 else '.' for x in range(128)))
room = low[0] - addr('__app_stack_floor')
print('  %d frequencies swept, stack %d, %d B left' % (len(swept), 0x20004000 - low[0], room), audio[:6])
assert polls[0] >= LIMIT and len(swept) >= 60, (polls[0], len(swept))
assert min(swept) < VFO - 70000 and max(swept) > VFO + 70000
# the amplifier opens, then the receiver goes from the sweep's end to the peak, as in F4HWN (leaf6.c)
assert [on for on, _ in audio] == [False, True, False] and abs(audio[-1][1] - CARRIER) < 1300, audio
assert audio[-1][0] is False, 'the speaker left open'
assert {r: chip[r] for r in before} == before, 'the chip not given back'
assert room >= 128, room
print('PASS Spectrum app: sweep, stop on the carrier, EXIT')

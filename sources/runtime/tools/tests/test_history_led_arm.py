"""Actual ARM: the Spectre entry primes the audio path with an RX on/off but
lights no LED: opening the History from the VFO shows no green
flash."""
from harness import *

lit = []
for n in sym:
    if n.startswith(('BK4819_WriteRegister', 'BK4819_ReadRegister', 'SYSTEM_DelayMs', 'ST7565_', 'BK1080_', 'SYSTICK_')):
        stub(n, lambda *a: ret())
stub('BK4819_ToggleGpioOut', lambda pin, on, *a: ((lit.append(pin) if on else None), ret()))
for n in ['BK4819_RX_TurnOn', 'RADIO_SetupRegisters', 'SETTINGS_SaveVfoNow', 'SETTINGS_InitEEPROM', 'BK4819_Init',
          'APP_StartListening', 'BACKLIGHT_TurnOn', 'BACKLIGHT_Update']:
    if n in sym or any(k.startswith(n + '.') for k in sym):
        stub(n, lambda *a: ret())
stub('LoadActiveBands', lambda *a: (put8(addr('bandCount'), 2), ret()))
# The active VFO and no key held, as at run time.
probe = B / 'history_led_probe.c'
probe.write_text('#include <stddef.h>\n#include "' + str(ROOT / 'App/app/spectrum.c') +
                 '"\nconst unsigned history_led_layout[]={offsetof(EEPROM_Config_t,VfoInfo),offsetof(KeyboardState,prev),KEY_INVALID};')
cmd = out[:]; cmd[cmd.index('-c') + 1] = str(probe); cmd[cmd.index('-o') + 1] = str(B / 'history_led_probe.o')
subprocess.run(cmd, cwd=c['directory'], check=True)
with open(B / 'history_led_probe.o', 'rb') as f:
    vfo_info, kprev, kinvalid = struct.unpack('<3I', ELFFile(f).get_section_by_name('.rodata.history_led_layout').data()[:12])
for p in ('gTxVfo', 'gRxVfo', 'gCurrentVfo'):
    put32(addr(p), addr('gEeprom') + vfo_info)
put8(addr('kbd'), kinvalid); put8(addr('kbd') + kprev, kinvalid)  # no key held
for k in list(sym):  # no transmission: the emulator's GPIO reads the PTT down
    if k == 'SpectrumTransmit' or k.startswith('SpectrumTransmit.'):
        stub(k, lambda *a: ret())
ticks = [0]
def tick(*a):  # the real Tick runs after this: the 10 ms, display and LED slices are all due
    ticks[0] += 1
    for f in ['gNextTimeslice_10ms', 'gNextTimeslice_listening', 'gNextTimeslice_SCAN_LED',
              'gNextTimeslice_SCAN_LED_OFF', 'gNextTimeslice_display', 'gNextTimeslice_500ms']:
        if f in sym or any(k.startswith(f + '.') for k in sym):
            put8(addr(f), 1)
    if ticks[0] > 40:
        put8(addr('isInitialized'), 0)
stub('Tick', tick)
stub('KEYBOARD_Poll', lambda *a: ret(19))  # no key
for entry in ['APP_RunHistory']:
    ticks[0] = 0; lit.clear(); put8(addr('isInitialized'), 0)
    call(entry, count=200000000)
    assert ticks[0] > 40 and not lit, (entry, lit)
print('PASS History from the VFO opens without any LED')

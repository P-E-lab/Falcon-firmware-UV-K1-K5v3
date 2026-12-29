# Falcon v5.0.0

**English** | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md) | [Deutsch](README.de.md) | [Polski](README.pl.md) | [Italiano](README.it.md)

Firmware for UV-K1 / K5(v3), derived from [Sonic](https://github.com/Robby69400/Sonic) and compatible with [F4HWN](https://github.com/armel/uv-k1-k5v3-firmware-custom) v8.

> [!WARNING]
> Falcon 5.0 uses the app memory of F4HWN v8. Do not keep it on the same radio as F4HWN v7 or Falcon 4.x: they would erase each other's apps. After the install, reinstall all your apps with UV Studio.

- Falcon turns the UV-K1 / K5(v3) into a fast, full-featured scanner and receiver, with the tools to find, follow and decode what is on the air. Everything stays practical and readable.
- Channels, lists and bands can be created and edited directly from the keypad.
- A very fast scanner: Normal scan sweeps about 300 channels per second, and FastScan reaches about 500 channels per second, so a whole memory of hundreds of channels goes by in seconds.
- Five receive modes, cycled with RXMOD: Single VFO / Single Scope Watch (SGL SCOPE), a single VFO with a live scope of the channels around it, LED, backlight and optional beep on a signal next to yours / Dual VFO / Full Watch, both VFOs + up to four priority channels / Multilist Watch, both VFOs memory lists scanned in the background.
- Scan straight from the VFO: Long * scans the channel's list, F + * scans all channels in FastScan, with A and B in frequency mode Long * scans the range between them.
- Spectrum and Sentinel scan lists, bands or ranges, with a History of up to 200 detections and blacklists; Spectrum adds a waterfall (key 8) and a zoom around the last reception (key 4). Bands can be grouped in four presets, recalled with keys 1 and 3 and saved with key 7 (also set in CHIRP).
- SKIP MEM (key 7) hides the frequencies already in memory in Spectrum and Sentinel, to find new frequencies.
- Built-in POCSAG decoder, with automatic 512 / 1200 Bd detection: up to 25 pager frequencies in a memory list named POCSAG, then listen on one from the VFO or scan the list with Long *. Messages up to 230 characters, about 80 kept in the History (330 of 40 characters), after power-off too. LED, beep and envelope on reception, F1 / F2 / M Long shortcut to the POCSAG messages; works in Single, Dual and Full Watch.
- ChSort menu option: browse the VFO memories by list or by CHIRP number.
- APRS, in the F4HWN v8 APRS app and in the background on the VFO, all OFF by default. AprsRx menu: APRS reception in the background. AprsAk menu: automatic acknowledgement of the messages sent to your callsign (the radio transmits by itself). AprsBn menu: automatic beacon, only on the TX frequency where it was turned ON.
- VFODBM menu: in DUAL, the level of each VFO in dBm between the two VFOs.
- Clear screens, with a Keys Infos page on F (#) that lists what each key does on the current screen.
- Falcon apps (app API level 5, compatible with F4HWN v8):
  - **FKeys**: reassigns the long and F+ keys of the VFO screen. Pick a preset (FALCON, F4HWN or SONIC) or set each key yourself; the CHIRP 5.0.0 drivers can edit the same key table.
  - **FMessage**: 64-character FSK text messages between radios.
    - Messages are saved on the radio and can be opened from the VFO (MESSAGES shortcut) or from the app.
    - Calls with a melody that tells who is calling, and shows which radios have the app open (melody and callsign set in FMessageOption).
    - Each radio that acknowledged the last message is marked with a +.
  - **FCatch**: Close Call capture of VHF and UHF signals.
  - **FirstAid**, **FSurvival** and **FMorse**: for emergency situations.
  - **FGuide**: guide to the firmware's keys and shortcuts.
  - **FSystemInfo**: system information.
  - **FSnake**: open walls, keys 3/7 for both directions.
- One-file install, multiboot with Sonic and F4HWN v8 (apps supported), and two editions: Falcon 4K (4096 channels) and Falcon 1K (1024 channels with their own settings).
- Falcon firmware is coded using Claude Code.

**User guide (EN): [docs/Falcon_v5.0.0_User_Guide_EN.pdf](docs/Falcon_v5.0.0_User_Guide_EN.pdf)**. The guide of each version is also attached to the [Releases](../../releases).

**Compatibility (5.0.0):** Falcon 5.0 uses the app memory of F4HWN v8. All the apps must be reinstalled, and Falcon 5.0 no longer shares a radio with F4HWN v7 or Falcon 4.x: use F4HWN v8 as the main firmware. From 4.x, channels, settings and calibration are kept; the saved messages are lost. Use the CHIRP 5.0.0 drivers.

## Screenshots

Falcon screens, in order:

<table>
<tr><td align="center" width="33%"><img src="docs/screenshots/01-single-vfo-rx.png" alt="Single VFO, RX"><br>1. Single VFO, RX</td><td align="center" width="33%"><img src="docs/screenshots/02-single-scope-vfo-100.png" alt="Single Scope VFO"><br>2. Single Scope VFO</td><td align="center" width="33%"><img src="docs/screenshots/03-dual-vfo-rx.png" alt="Dual VFO, RX"><br>3. Dual VFO, RX</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/04-dual-vfo-full-watch.png" alt="Dual VFO, Full Watch"><br>4. Dual VFO, Full Watch</td><td align="center" width="33%"><img src="docs/screenshots/05-multilist-watch.png" alt="Multilist Watch"><br>5. Multilist Watch</td><td align="center" width="33%"><img src="docs/screenshots/06-menu-g.png" alt="Menu G"><br>6. Menu G</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/07-menu-all.png" alt="Menu All"><br>7. Menu All</td><td align="center" width="33%"><img src="docs/screenshots/08-spectre-list.png" alt="Spectrum, list"><br>8. Spectrum, list</td><td align="center" width="33%"><img src="docs/screenshots/09-sentinel-range.png" alt="Sentinel, range"><br>9. Sentinel, range</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/10-edit-channel-popup.png" alt="Edit channel, popup"><br>10. Edit channel, popup</td><td align="center" width="33%"><img src="docs/screenshots/11-edit-channel.png" alt="Edit channel"><br>11. Edit channel</td><td align="center" width="33%"><img src="docs/screenshots/12-scanlist.png" alt="Scan lists"><br>12. Scan lists</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/13-scanlist-edit.png" alt="Scan list, edit"><br>13. Scan list, edit</td><td align="center" width="33%"><img src="docs/screenshots/14-radio-fm.png" alt="FM radio"><br>14. FM radio</td><td align="center" width="33%"><img src="docs/screenshots/15-apps.png" alt="Apps"><br>15. Apps</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/16-fmessage.png" alt="FMessage"><br>16. FMessage</td><td align="center" width="33%"><img src="docs/screenshots/17-fmessage-inbox.png" alt="FMessage, inbox"><br>17. FMessage, inbox</td><td align="center" width="33%"><img src="docs/screenshots/18-vfo-keys.png" alt="FKeys, VFO keys"><br>18. FKeys, VFO keys</td></tr>
</table>

## Contents

- `firmware/f4hwn.falcon-4k.v5.0.0.bin`: firmware and all-in-one automatic installer (5.0.0: F4HWN v8 apps, APRS, VFODBM, API 5; full changelog on the first page of the user guide). The file name gives "Falcon 4k" in the UV Studio multiboot list.
- `firmware/f4hwn.falcon-1k.v5.0.0.bin`: Falcon 1K, the same version with 1024 channels kept in its own slot's settings (F4HWN layout). In multiboot with Sonic 4K, each one keeps its own settings and channels. Falcon 4K shares its 4096 channels with Sonic 4K.
- `Falcon apps/FGuide.app`: Falcon key reference on the radio (10 sections, in English), version 5.0.0 for Falcon 5.0.0.
- `Falcon apps/FSystemInfo.app`: Falcon system information (firmware, memory, stack, battery, identity).
- `Falcon apps/FCatch.app`: Close Call capture of nearby transmitters, with tone, memory channel name, VHF / UHF / VHF+UHF choice, frequency blocking (SK2) and a saved 17-entry history (Falcon 3.1.1 or later).
- `Falcon apps/FKeys.app`: FKeys 5.0.0, reassigns the long and F+ keys of the VFO screen (presets FALCON, F4HWN, SONIC or custom).
- `Falcon apps/FirstAid.app`: first aid steps (ERC 2025) and CPR metronome.
- `Falcon apps/FSurvival.app`: survival tips and SOS torch beacon.
- `Falcon apps/FMorse.app`: Morse messages by light or radio (formerly Morse).
- `Falcon apps/FSnake.app`: Snake game (formerly Snake F).
- `Falcon apps/Translations`: FirstAid and FSurvival in French (FR), Spanish (ES) and Polish (PL).
- `Falcon apps/FMessage.app` and `Falcon apps/FMessageOption.app`: messaging between radios (FMessage 5.0.0) and its settings ("FMessOption" in the apps list). Install both.
- `F4WHN apps`: the 49 official F4HWN apps available (version 8.0.0, without RFLog and AirCopy), optional.
- `chirp/falcon4k.chirp.v5.0.0.py`: Falcon 4K CHIRP driver, with the four priority channels, SetRxG and the REVERSE FQ, MESSAGES, FMESSAGE and POCSAG shortcuts, the band presets, 30 lists, the SCAN and DISPLAY menus and the FKeys key table.
- `chirp/falcon1k.chirp.v5.0.0.py`: Falcon 1K CHIRP driver (memories 995 to 1024: the bands). It accepts Falcon 1K 4.x / 5.0 only; each driver refuses the other edition.
- `sources/runtime`: complete firmware sources, drivers and embedded dependencies.
- `sources/installer`: sources of the temporary installer (it reuses the drivers of `sources/runtime`).
- `sources/fguide`, `sources/fsysteminfo`: sources of FGuide and FSystemInfo.
- `sources/fcatch`: sources of FCatch (capture and tones derived from FSearch / GOGUFW Search, Apache-2.0).
- `sources/firstaid`, `sources/fsurvival`, `sources/fmorse`, `sources/fsnake`: sources of FirstAid, FSurvival (with their translations), FMorse and FSnake.
- `sources/fmessage`: sources and tests of FMessage and FMessOption.
- `sources/fkeys`: sources of FKeys.
- `tools`, `validation/tests`, `Dockerfile`, `build-with-docker.sh`: build and tests.
- `LICENSE`, `NOTICE`: licenses and attributions. Third-party sources keep their notices.

## Installation

Use a UVStudio version that supports F4HWN v8.

Falcon 5.0 is installed from F4HWN v7 or v8 in the main slot. A radio with Falcon 4.x or 3.x alone cannot install it: put F4HWN v8 in the main slot first.

Boot on F4HWN, open Firmware Slots in UV Studio, delete the old Falcon slot if there is one, write f4hwn.falcon-4k.v5.0.0.bin (Falcon 1K: f4hwn.falcon-1k.v5.0.0.bin) to a free slot 1 to 4, turn off, boot on Falcon and wait for the automatic install to finish.

At first start, let the "FALCON v5.0.0" and "Powering Up" install screen finish its work until the automatic restart. Do not cut the power during the install; an interrupted install is resumed at the next start, in the same slot. If Falcon shows "LOADING MODULES / FROM UV STUDIO", leave UV Studio connected until the radio restarts.

If F4HWN v8 apps already occupy the Falcon area, the installer moves them to free pages: they keep their number, order and settings. If the app memory is too full for that, the screen shows `Apps full` / `Free N pages` and nothing is erased: press PTT to restore the main firmware, remove apps in UV Studio, then install again. (The first 5.0.0 file showed `S 04 E 10` instead: download it again.)

If Falcon shows "MODULES MISSING / REINSTALL FALCON", its modules in external memory were erased or replaced: write the same BIN again.

The apps (those of `Falcon apps` and `F4WHN apps`) are installed separately from the Apps tab of UVStudio, as you choose. They start from the apps menu (F+5) in Falcon.

## Memory layout

- Internal flash: the core of the firmware.
- External memory, per firmware slot: the code modules (loaded on demand into 4 KB of RAM, DMA read and checked by the hardware CRC; a module can write the flash or call another module, and it is reloaded before returning to it) and the resources (fonts, menu texts). They use the slot's asset zone (0x1CA000 + slot × 16 KB) and a 48 KB bank in the F4HWN v8 app pool (0x18C000 + slot × 48 KB), declared there as taken under the name "FALCON DATA". The POCSAG journal is at 0x182000 (24 KB). See `sources/runtime/App/store_layout.h`.
- The display only receives the changed lines, with a complete frame at least once per second.

## How this version works

Full Watch (RX Mode menu "FULL WATCH") watches both VFOs and up to four priority channels, with a 100 ms time slot per position. A position is left earlier (from 50 ms) when two successive measurements of the received level are clearly below the squelch opening threshold (6 dB margin); near or above the threshold, the full 100 ms are kept. Ordinary Dual keeps its 100 ms, with a constant separate from Full Watch's. F+1 to F+4 set or remove the matching priority. F+EXIT adds or removes the channel from the Monitor list outside an active entry. The center of the screen shows "<< F WATCH >>" ("<<F WATCH>>" when four 4-digit channels require it) and the top bar shows FW.

Multilist Watch keeps its previous behavior, with its two priorities (without channel number bubbles). All F+ shortcuts work there as in VFO (F+0, F+5, F+6 to F+9, F+SK1/SK2, F+EXIT…), and the watch resumes once the main screen is idle. The radio registers, the squelch thresholds and the scan engine are kept.

After directly entering a channel number without a list, the arrows browse the channels in numerical order from that position, skipping empty slots.

History: the "HISTORY" action (F1/F2 short or long, M long) opens the history from the VFO, without starting a scan; the title moves to the status bar and the list gains a line. In Spectrum, Sentinel and from the VFO, a listened entry (arrows) uses its own modulation and bandwidth; long press on 1: the entry's frequency goes to the main VFO (frequency mode) and the screen returns to the VFO.

Messages: `*` switches between the HISTORY page and the MESSAGES page (the scan and the reception are stopped on MESSAGES). Each message received by FMessage is saved there automatically (in the POCSAG journal, external memory 0x182000, kept after power-off); the 32 latest are listed as "01-AA: START", newest first, with an arrival number from 01 to 32 (it does not change after a deletion either) and a dotted line before the first message since power-on. `M` opens the message, `6` deletes it (DELETE?), long `6` clears everything (CLEAR ALL?). The "MESSAGES" action (F1/F2, M long) opens the history directly on this page. Screen, reading and deletion are in the external "messages" module. The RX/TX log no longer exists.

POCSAG: a second `*` opens the POCSAG page, which reads the journal written by the POCSAG decoder (external memory 0x182000, 6 sectors, up to 230 characters per page, kept after power-off); same keys as MESSAGES.

FMessage: the "FMESSAGE" action (F1/F2, M long) opens the FMessage app (app shortcut 15); double beep if it is not installed.

REVERSE: "REVERSE:" ON/OFF line in the channel editor, "REVERSE FQ" action, "R" indicator in place of +/-; as in F4HWN, the setting is saved and also works in frequency mode.

Received audio aligned on F4HWN: chip default values in FM, AM and USB, SetRxG menu (RX noise gate, ON by default, forced ON with the RX compander; byte 0x00A0C0 as in F4HWN), compander fixed for the BK4829. TX powers and 1750 Hz tone level as in F4HWN; the 1750 Hz tone is heard in the speaker.

VFO saving: the frequency and the channel number are saved 3 s after the last change (less memory wear), and immediately before a transmission, the menu, a scan or an app.

Shortcuts: a held key (F1, F2, M long) triggers nothing else after its action; the history, Spectrum, Sentinel, scans and FMessage opened by a shortcut ignore the key still pressed until it is released.

VOX: taken from F4HWN (VOX menu OFF/1 to 10, "VOX" action, icon in the status bar; same setting bytes and calibration thresholds as F4HWN).

Scanner: Spectrum, the VFO scans (F+*, long press on *, ML Watch) and the history opened from Spectrum or the VFO trigger on a fixed rise of 5 (2.5 dB); their sensitivity is set by the dBm squelch. Sentinel and its history keep their dynamic DS threshold (keys * and F).

The FSystemInfo app shows the minimum free stack measured since start-up.

F4HWN v8 app pool: 192 pages of 4 KB. DTMF and Live Viewer not enabled.

## Build

With Docker:

```sh
bash build-with-docker.sh
```

Locally: ARM GNU Toolchain 13.2.Rel1 (`arm-none-eabi-gcc` in PATH), CMake >= 3.22, Ninja and Python 3 with `zopfli==0.4.3`.

```sh
python3 -m pip install zopfli==0.4.3
bash tools/build-local.sh
```

The all-in-one BINs (Falcon 1K and Falcon 4K) are generated in `firmware/`. The version is read from `sources/runtime/CMakePresets.json` (`VERSION_STRING_2`). `sources/runtime/build/S4K/onefile-measurements.json` (and `build/S1K` for the 1K) gives the use of the internal flash and of the external memory.

The code style is described by `sources/.clang-format`.

To rebuild the Falcon apps:

```sh
bash sources/fguide/guide/build.sh
bash sources/fsysteminfo/sysinfo/build.sh
bash sources/fmessage/fmessage/build.sh
bash sources/fmessage/fmsgoption/build.sh
bash sources/fkeys/keys/build.sh
```

## Tests

After building, install the dependencies, then run:

```sh
python3 -m pip install -r tools/requirements-tests.txt
bash tools/test-local.sh
```

The ARM tests run the built firmware with simulated peripherals; they do not replace a test on the radio. The FMessage and FMessOption tests are described in `sources/fmessage/README.md`.

## Integrity

`SHA256SUMS` holds the fingerprints of the files of the archive, except this file itself.

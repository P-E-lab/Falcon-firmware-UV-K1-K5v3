# Falcon v5.0.0

[English](README.md) | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md) | **Deutsch** | [Polski](README.pl.md) | [Italiano](README.it.md)

Firmware für UV-K1 / K5(v3), abgeleitet von [Sonic](https://github.com/Robby69400/Sonic) und kompatibel mit [F4HWN](https://github.com/armel/uv-k1-k5v3-firmware-custom) v8.

> [!WARNING]
> Falcon 5.0 nutzt den App-Speicher von F4HWN v8. Nicht zusammen mit F4HWN v7 oder Falcon 4.x auf einem Funkgerät behalten: sie würden sich gegenseitig die Apps löschen. Nach der Installation alle Apps mit UV Studio neu installieren.

- Falcon macht das UV-K1 / K5(v3) zu einem schnellen, vollwertigen Scanner und Empfänger, mit den Werkzeugen, um zu finden, zu verfolgen und zu dekodieren, was auf Sendung ist. Alles bleibt praktisch und gut lesbar.
- Kanäle, Listen und Bänder lassen sich direkt über die Tastatur erstellen und bearbeiten.
- Ein sehr schneller Scanner: der normale Scan durchläuft etwa 300 Kanäle pro Sekunde, FastScan erreicht etwa 500 Kanäle pro Sekunde, sodass ein ganzer Speicher mit Hunderten von Kanälen in Sekunden durchlaufen ist.
- Fünf Empfangsmodi, umgeschaltet mit RXMOD: Single VFO / Single Scope Watch (SGL SCOPE), ein einzelner VFO mit einem Live-Scope der Kanäle um ihn herum, LED, Hintergrundbeleuchtung und optionaler Piepton bei einem Signal neben Ihrer Frequenz / Dual VFO / Full Watch, beide VFOs + bis zu vier Prioritätskanäle / Multilist Watch, die Speicherlisten beider VFOs werden im Hintergrund gescannt.
- Scan direkt aus dem VFO: Long * scannt die Liste des Kanals, F + * scannt alle Kanäle in FastScan, mit A und B im Frequenzmodus scannt Long * den Bereich zwischen ihnen.
- Spectrum und Sentinel scannen Listen, Bänder oder Bereiche, mit einem Verlauf von bis zu 200 Erkennungen und Blacklists; Spectrum bietet zusätzlich einen Wasserfall (Taste 8) und einen Zoom um den letzten Empfang (Taste 4). Bänder lassen sich in vier Presets gruppieren, mit den Tasten 1 und 3 aufrufen und mit Taste 7 speichern (auch in CHIRP einstellbar).
- SKIP MEM (Taste 7) blendet in Spectrum und Sentinel die bereits gespeicherten Frequenzen aus, um neue Frequenzen zu finden.
- Integrierter POCSAG-Decoder mit automatischer Erkennung 512 / 1200 Bd: bis zu 25 Pager-Frequenzen in einer Speicherliste namens POCSAG, dann eine davon im VFO abhören oder die Liste mit Long * scannen. Nachrichten bis 230 Zeichen, etwa 80 im Verlauf gespeichert (330 zu 40 Zeichen), auch nach dem Ausschalten. LED, Piepton und Umschlag beim Empfang, Kurzbefehl F1 / F2 / M Long zu den POCSAG-Nachrichten; funktioniert in Single, Dual und Full Watch.
- Menüoption ChSort: die VFO-Speicher nach Liste oder nach CHIRP-Nummer durchblättern.
- APRS, in der APRS-App von F4HWN v8 und im Hintergrund auf dem VFO, standardmäßig alles OFF. Menü AprsRx: APRS-Empfang im Hintergrund. Menü AprsAk: automatische Bestätigung der an Ihr Rufzeichen gesendeten Nachrichten (das Funkgerät sendet von selbst). Menü AprsBn: automatische Bake, nur auf der TX-Frequenz, auf der sie auf ON gestellt wurde.
- Menü VFODBM: in DUAL der Pegel jedes VFO in dBm zwischen den beiden VFOs.
- Übersichtliche Bildschirme, mit einer Seite Keys Infos auf F (#), die auflistet, was jede Taste auf dem aktuellen Bildschirm tut.
- Falcon-Apps (App-API-Level 5, kompatibel mit F4HWN v8):
  - **FKeys**: belegt die langen und F+-Tasten des VFO-Bildschirms neu. Ein Preset wählen (FALCON, F4HWN oder SONIC) oder jede Taste selbst festlegen; die CHIRP-Treiber 5.0.0 können dieselbe Tastentabelle bearbeiten.
  - **FMessage**: FSK-Textnachrichten mit 64 Zeichen zwischen Funkgeräten.
    - Die Nachrichten werden im Funkgerät gespeichert und lassen sich vom VFO (Kurzbefehl MESSAGES) oder aus der App öffnen.
    - Anrufe mit einer Melodie, die verrät, wer ruft, und Anzeige der Funkgeräte, auf denen die App geöffnet ist (Melodie und Rufzeichen in FMessageOption einstellbar).
    - Jedes Funkgerät, das die letzte Nachricht bestätigt hat, wird mit einem + markiert.
  - **FCatch**: Close-Call-Erfassung von VHF- und UHF-Signalen.
  - **FirstAid**, **FSurvival** und **FMorse**: für Notsituationen.
  - **FGuide**: Anleitung zu den Tasten und Kurzbefehlen der Firmware.
  - **FSystemInfo**: Systeminformationen.
  - **FSnake**: offene Wände, Tasten 3/7 für beide Richtungen.
- Installation aus einer einzigen Datei, Multiboot mit Sonic und F4HWN v8 (Apps unterstützt) und zwei Editionen: Falcon 4K (4096 Kanäle) und Falcon 1K (1024 Kanäle mit eigenen Einstellungen).
- Die Firmware Falcon wird mit Claude Code programmiert.

**Benutzerhandbuch (DE): [docs/Falcon_v5.0.0_User_Guide_DE.pdf](docs/Falcon_v5.0.0_User_Guide_DE.pdf)**. Das Handbuch jeder Version liegt auch den [Releases](../../releases) bei.

**Kompatibilität (5.0.0):** Falcon 5.0 nutzt den App-Speicher von F4HWN v8. Alle Apps müssen neu installiert werden, und Falcon 5.0 teilt sich ein Funkgerät nicht mehr mit F4HWN v7 oder Falcon 4.x: F4HWN v8 als Hauptfirmware verwenden. Ab 4.x bleiben Kanäle, Einstellungen und Kalibrierung erhalten; die gespeicherten Nachrichten gehen verloren. Die CHIRP-Treiber 5.0.0 verwenden.

## Bildschirmfotos

Falcon-Bildschirme, der Reihe nach:

<table>
<tr><td align="center" width="33%"><img src="docs/screenshots/01-single-vfo-rx.png" alt="Einzel-VFO, Empfang"><br>1. Einzel-VFO, Empfang</td><td align="center" width="33%"><img src="docs/screenshots/02-single-scope-vfo-100.png" alt="Single Scope VFO"><br>2. Single Scope VFO</td><td align="center" width="33%"><img src="docs/screenshots/03-dual-vfo-rx.png" alt="Doppel-VFO, Empfang"><br>3. Doppel-VFO, Empfang</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/04-dual-vfo-full-watch.png" alt="Doppel-VFO, Full Watch"><br>4. Doppel-VFO, Full Watch</td><td align="center" width="33%"><img src="docs/screenshots/05-multilist-watch.png" alt="Multilist Watch"><br>5. Multilist Watch</td><td align="center" width="33%"><img src="docs/screenshots/06-menu-g.png" alt="Menü G"><br>6. Menü G</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/07-menu-all.png" alt="Menü All"><br>7. Menü All</td><td align="center" width="33%"><img src="docs/screenshots/08-spectre-list.png" alt="Spectrum, Liste"><br>8. Spectrum, Liste</td><td align="center" width="33%"><img src="docs/screenshots/09-sentinel-range.png" alt="Sentinel, Bereich"><br>9. Sentinel, Bereich</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/10-edit-channel-popup.png" alt="Kanal bearbeiten, Fenster"><br>10. Kanal bearbeiten, Fenster</td><td align="center" width="33%"><img src="docs/screenshots/11-edit-channel.png" alt="Kanal bearbeiten"><br>11. Kanal bearbeiten</td><td align="center" width="33%"><img src="docs/screenshots/12-scanlist.png" alt="Scanlisten"><br>12. Scanlisten</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/13-scanlist-edit.png" alt="Scanliste, bearbeiten"><br>13. Scanliste, bearbeiten</td><td align="center" width="33%"><img src="docs/screenshots/14-radio-fm.png" alt="UKW-Radio"><br>14. UKW-Radio</td><td align="center" width="33%"><img src="docs/screenshots/15-apps.png" alt="Apps"><br>15. Apps</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/16-fmessage.png" alt="FMessage"><br>16. FMessage</td><td align="center" width="33%"><img src="docs/screenshots/17-fmessage-inbox.png" alt="FMessage, Posteingang"><br>17. FMessage, Posteingang</td><td align="center" width="33%"><img src="docs/screenshots/18-vfo-keys.png" alt="FKeys, VFO-Tasten"><br>18. FKeys, VFO-Tasten</td></tr>
</table>

## Inhalt

- `firmware/f4hwn.falcon-4k.v5.0.0.bin`: Firmware und automatischer All-in-one-Installer (5.0.0: F4HWN v8 apps, APRS, VFODBM, API 5; vollständiges Changelog auf der ersten Seite des Benutzerhandbuchs). Der Dateiname ergibt „Falcon 4k“ in der Multiboot-Liste von UV Studio.
- `firmware/f4hwn.falcon-1k.v5.0.0.bin`: Falcon 1K, dieselbe Version mit 1024 Kanälen in den Einstellungen des eigenen Slots (F4HWN-Aufteilung). Im Multiboot mit Sonic 4K behält jede ihre eigenen Einstellungen und Kanäle. Falcon 4K teilt seine 4096 Kanäle mit Sonic 4K.
- `Falcon apps/FGuide.app`: Falcon-Tastenreferenz im Funkgerät (10 Abschnitte, auf Englisch), Version 5.0.0 für Falcon 5.0.0.
- `Falcon apps/FSystemInfo.app`: Falcon-Systeminformationen (Firmware, Speicher, Stack, Akku, Identität).
- `Falcon apps/FCatch.app`: Close-Call-Erfassung naher Sender, mit Ton, Name des Speicherkanals, Wahl VHF / UHF / VHF+UHF, Frequenzsperre (SK2) und einem gespeicherten Verlauf mit 17 Einträgen (Falcon 3.1.1 oder neuer).
- `Falcon apps/FKeys.app`: FKeys 5.0.0, belegt die langen und F+-Tasten des VFO-Bildschirms neu (Presets FALCON, F4HWN, SONIC oder eigene).
- `Falcon apps/FirstAid.app`: Erste-Hilfe-Schritte (ERC 2025) und HLW-Metronom.
- `Falcon apps/FSurvival.app`: Überlebenstipps und SOS-Lampenbake.
- `Falcon apps/FMorse.app`: Morsenachrichten per Licht oder Funk (früher Morse).
- `Falcon apps/FSnake.app`: Snake-Spiel (früher Snake F).
- `Falcon apps/Translations`: FirstAid und FSurvival auf Französisch (FR), Spanisch (ES) und Polnisch (PL).
- `Falcon apps/FMessage.app` und `Falcon apps/FMessageOption.app`: Nachrichten zwischen Funkgeräten (FMessage 5.0.0) und ihre Einstellungen („FMessOption“ in der App-Liste). Beide installieren.
- `F4WHN apps`: die 49 verfügbaren offiziellen F4HWN-Apps (Version 8.0.0, ohne RFLog und AirCopy), optional.
- `chirp/falcon4k.chirp.v5.0.0.py`: CHIRP-Treiber für Falcon 4K, mit den vier Prioritätskanälen, SetRxG und den Kurzbefehlen REVERSE FQ, MESSAGES, FMESSAGE und POCSAG, den Band-Presets, 30 Listen, den Menüs SCAN und DISPLAY und der Tastentabelle von FKeys.
- `chirp/falcon1k.chirp.v5.0.0.py`: CHIRP-Treiber für Falcon 1K (Speicher 995 bis 1024: die Bänder). Er akzeptiert nur Falcon 1K 4.x / 5.0; jeder Treiber lehnt die andere Edition ab.
- `sources/runtime`: vollständige Quellen der Firmware, Treiber und eingebettete Abhängigkeiten.
- `sources/installer`: Quellen des temporären Installers (er nutzt die Treiber aus `sources/runtime`).
- `sources/fguide`, `sources/fsysteminfo`: Quellen von FGuide und FSystemInfo.
- `sources/fcatch`: Quellen von FCatch (Erfassung und Töne abgeleitet von FSearch / GOGUFW Search, Apache-2.0).
- `sources/firstaid`, `sources/fsurvival`, `sources/fmorse`, `sources/fsnake`: Quellen von FirstAid, FSurvival (mit ihren Übersetzungen), FMorse und FSnake.
- `sources/fmessage`: Quellen und Tests von FMessage und FMessOption.
- `sources/fkeys`: Quellen von FKeys.
- `tools`, `validation/tests`, `Dockerfile`, `build-with-docker.sh`: Build und Tests.
- `LICENSE`, `NOTICE`: Lizenzen und Danksagungen. Quellen Dritter behalten ihre Hinweise.

## Installation

Eine Version von UVStudio verwenden, die F4HWN v8 unterstützt.

Falcon 5.0 wird von F4HWN v7 oder v8 im Hauptslot aus installiert. Ein Funkgerät nur mit Falcon 4.x oder 3.x kann es nicht installieren: zuerst F4HWN v8 in den Hauptslot bringen.

F4HWN starten, in UV Studio Firmware Slots öffnen, den alten Falcon-Slot löschen, falls vorhanden, f4hwn.falcon-4k.v5.0.0.bin (Falcon 1K: f4hwn.falcon-1k.v5.0.0.bin) in einen freien Slot 1 bis 4 schreiben, ausschalten, Falcon starten und das Ende der automatischen Installation abwarten.

Beim ersten Start den Installationsbildschirm „FALCON v5.0.0“ und „Powering Up“ seine Arbeit bis zum automatischen Neustart beenden lassen. Während der Installation den Strom nicht unterbrechen; eine unterbrochene Installation wird beim nächsten Start im selben Slot fortgesetzt. Zeigt Falcon „LOADING MODULES / FROM UV STUDIO“, UV Studio verbunden lassen, bis das Funkgerät neu startet.

Belegen Apps von F4HWN v8 bereits den Falcon-Bereich, verschiebt der Installer sie auf freie Seiten: Nummer, Reihenfolge und Einstellungen bleiben erhalten. Ist der App-Speicher dafür zu voll, zeigt der Bildschirm `Apps full` / `Free N pages` (N Seiten freigeben), und nichts wird gelöscht: PTT drücken, um die Hauptfirmware wiederherzustellen, Apps in UV Studio entfernen und erneut installieren. (Die erste 5.0.0-Datei zeigte stattdessen `S 04 E 10`: bitte neu herunterladen.)

Zeigt Falcon „MODULES MISSING / REINSTALL FALCON“, wurden seine Module im externen Speicher gelöscht oder ersetzt: dieselbe BIN erneut schreiben.

Die Apps (die aus `Falcon apps` und `F4WHN apps`) werden getrennt über den Reiter Apps von UVStudio installiert, nach Wahl. Sie starten in Falcon aus dem Apps-Menü (F+5).

## Speicheraufteilung

- Interner Flash: der Kern der Firmware.
- Externer Speicher, pro Firmware-Slot: die Codemodule (bei Bedarf in 4 KB RAM geladen, per DMA gelesen und von der Hardware-CRC geprüft; ein Modul kann den Flash schreiben oder ein anderes Modul aufrufen und wird vor der Rückkehr neu geladen) und die Ressourcen (Schriften, Menütexte). Sie belegen die Asset-Zone des Slots (0x1CA000 + Slot × 16 KB) und eine 48-KB-Bank im App-Speicher von F4HWN v8 (0x18C000 + Slot × 48 KB), dort unter dem Namen „FALCON DATA“ als belegt eingetragen. Das POCSAG-Journal liegt bei 0x182000 (24 KB). Siehe `sources/runtime/App/store_layout.h`.
- Das Display erhält nur die geänderten Zeilen, mit mindestens einem vollständigen Bild pro Sekunde.

## Funktionsweise dieser Version

Full Watch (Menü RX Mode „FULL WATCH“) überwacht beide VFOs und bis zu vier Prioritätskanäle, mit einem Zeitfenster von 100 ms pro Position. Eine Position wird früher verlassen (ab 50 ms), wenn zwei aufeinanderfolgende Messungen des Empfangspegels deutlich unter der Öffnungsschwelle des Squelch liegen (6 dB Marge); nahe oder über der Schwelle werden die vollen 100 ms beibehalten. Das gewöhnliche Dual behält seine 100 ms, mit einer von Full Watch getrennten Konstante. F+1 bis F+4 setzen oder entfernen die entsprechende Priorität. F+EXIT fügt den Kanal außerhalb einer laufenden Eingabe der Monitor-Liste hinzu oder entfernt ihn. Die Bildschirmmitte zeigt „<< F WATCH >>“ („<<F WATCH>>“, wenn vier 4-stellige Kanäle es erfordern) und die obere Leiste zeigt FW.

Multilist Watch behält sein bisheriges Verhalten, mit seinen zwei Prioritäten (ohne Blasen mit Kanalnummern). Alle F+-Kurzbefehle funktionieren dort wie im VFO (F+0, F+5, F+6 bis F+9, F+SK1/SK2, F+EXIT…), und die Überwachung läuft weiter, sobald der Hauptbildschirm ruht. Die Funkregister, die Squelch-Schwellen und die Scan-Engine bleiben erhalten.

Nach der direkten Eingabe einer Kanalnummer ohne Liste blättern die Pfeile die Kanäle in numerischer Reihenfolge ab dieser Position durch und überspringen leere Plätze.

Verlauf: die Aktion „HISTORY“ (F1/F2 kurz oder lang, M lang) öffnet den Verlauf vom VFO aus, ohne einen Scan zu starten; der Titel wandert in die Statusleiste und die Liste gewinnt eine Zeile. In Spectrum, Sentinel und vom VFO aus nutzt ein abgehörter Eintrag (Pfeile) seine eigene Modulation und Bandbreite; langer Druck auf 1: die Frequenz des Eintrags geht an den Haupt-VFO (Frequenzmodus) und der Bildschirm kehrt zum VFO zurück.

Nachrichten: `*` wechselt zwischen der Seite HISTORY und der Seite MESSAGES (Scan und Empfang sind auf MESSAGES angehalten). Jede von FMessage empfangene Nachricht wird dort automatisch gespeichert (im POCSAG-Journal, externer Speicher 0x182000, auch nach dem Ausschalten erhalten); die 32 neuesten werden als „01-AA: START“ aufgelistet, die neueste zuerst, mit einer Eingangsnummer von 01 bis 32 (sie ändert sich auch nach einer Löschung nicht) und einer gestrichelten Linie vor der ersten Nachricht seit dem Einschalten. `M` öffnet die Nachricht, `6` löscht sie (DELETE?), langes `6` löscht alles (CLEAR ALL?). Die Aktion „MESSAGES“ (F1/F2, M lang) öffnet den Verlauf direkt auf dieser Seite. Bildschirm, Lesen und Löschen befinden sich im externen Modul „messages“. Das RX/TX-Protokoll existiert nicht mehr.

POCSAG: ein zweites `*` öffnet die Seite POCSAG, die das vom POCSAG-Decoder geschriebene Journal liest (externer Speicher 0x182000, 6 Sektoren, bis 230 Zeichen pro Page, auch nach dem Ausschalten erhalten); dieselben Tasten wie MESSAGES.

FMessage: die Aktion „FMESSAGE“ (F1/F2, M lang) öffnet die App FMessage (App-Kurzbefehl 15); Doppelpiepton, wenn sie nicht installiert ist.

REVERSE: Zeile „REVERSE:“ ON/OFF im Kanaleditor, Aktion „REVERSE FQ“, Anzeige „R“ anstelle von +/-; wie in F4HWN wird die Einstellung gespeichert und funktioniert auch im Frequenzmodus.

Empfangsaudio an F4HWN angeglichen: Standardwerte des Chips in FM, AM und USB, Menü SetRxG (RX-Rauschsperre, standardmäßig ON, mit dem RX-Kompander auf ON erzwungen; Byte 0x00A0C0 wie in F4HWN), Kompander für den BK4829 korrigiert. Sendeleistungen und Pegel des 1750-Hz-Tons wie in F4HWN; der 1750-Hz-Ton ist im Lautsprecher zu hören.

Speichern des VFO: Frequenz und Kanalnummer werden 3 s nach der letzten Änderung gespeichert (weniger Speicherverschleiß) und sofort vor einer Sendung, dem Menü, einem Scan oder einer App.

Kurzbefehle: eine gehaltene Taste (F1, F2, M lang) löst nach ihrer Aktion nichts anderes aus; der Verlauf, Spectrum, Sentinel, Scans und FMessage, die per Kurzbefehl geöffnet wurden, ignorieren die noch gedrückte Taste, bis sie losgelassen wird.

VOX: übernommen aus F4HWN (Menü VOX OFF/1 bis 10, Aktion „VOX“, Symbol in der Statusleiste; dieselben Einstellungsbytes und Kalibrierschwellen wie F4HWN).

Scanner: Spectrum, die VFO-Scans (F+*, langer Druck auf *, ML Watch) und der aus Spectrum oder dem VFO geöffnete Verlauf lösen bei einem festen Anstieg von 5 (2,5 dB) aus; ihre Empfindlichkeit wird vom dBm-Squelch bestimmt. Sentinel und sein Verlauf behalten ihre dynamische DS-Schwelle (Tasten * und F).

Die App FSystemInfo zeigt den seit dem Start gemessenen minimalen freien Stack.

App-Speicher von F4HWN v8: 192 Seiten zu 4 KB. DTMF und Live Viewer nicht aktiviert.

## Build

Mit Docker:

```sh
bash build-with-docker.sh
```

Lokal: ARM GNU Toolchain 13.2.Rel1 (`arm-none-eabi-gcc` im PATH), CMake >= 3.22, Ninja und Python 3 mit `zopfli==0.4.3`.

```sh
python3 -m pip install zopfli==0.4.3
bash tools/build-local.sh
```

Die All-in-one-BINs (Falcon 1K und Falcon 4K) werden in `firmware/` erzeugt. Die Version wird aus `sources/runtime/CMakePresets.json` gelesen (`VERSION_STRING_2`). `sources/runtime/build/S4K/onefile-measurements.json` (und `build/S1K` für die 1K) gibt die Belegung des internen Flash und des externen Speichers an.

Der Codestil ist in `sources/.clang-format` beschrieben.

Um die Falcon-Apps neu zu bauen:

```sh
bash sources/fguide/guide/build.sh
bash sources/fsysteminfo/sysinfo/build.sh
bash sources/fmessage/fmessage/build.sh
bash sources/fmessage/fmsgoption/build.sh
bash sources/fkeys/keys/build.sh
```

## Tests

Nach dem Build die Abhängigkeiten installieren und dann ausführen:

```sh
python3 -m pip install -r tools/requirements-tests.txt
bash tools/test-local.sh
```

Die ARM-Tests führen die gebaute Firmware mit simulierter Peripherie aus; sie ersetzen keinen Test am Funkgerät. Die Tests von FMessage und FMessOption sind in `sources/fmessage/README.md` beschrieben.

## Integrität

`SHA256SUMS` enthält die Prüfsummen der Dateien des Archivs, außer dieser Datei selbst.

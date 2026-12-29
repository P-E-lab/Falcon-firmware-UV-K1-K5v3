# Falcon v5.0.0

[English](README.md) | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md) | [Deutsch](README.de.md) | **Polski** | [Italiano](README.it.md)

Firmware dla UV-K1 / K5(v3), wywodzący się z [Sonic](https://github.com/Robby69400/Sonic) i zgodny z [F4HWN](https://github.com/armel/uv-k1-k5v3-firmware-custom) v8.

> [!WARNING]
> Falcon 5.0 używa pamięci aplikacji F4HWN v8. Nie trzymaj go na tym samym radiotelefonie co F4HWN v7 lub Falcon 4.x: usuwałyby sobie nawzajem aplikacje. Po instalacji zainstaluj ponownie wszystkie aplikacje przez UV Studio.

- Falcon zmienia UV-K1 / K5(v3) w szybki, w pełni funkcjonalny skaner i odbiornik, z narzędziami do znajdowania, śledzenia i dekodowania tego, co jest w eterze. Wszystko pozostaje praktyczne i czytelne.
- Kanały, listy i pasma można tworzyć i edytować bezpośrednio z klawiatury.
- Bardzo szybki skaner: normalne skanowanie przechodzi około 300 kanałów na sekundę, a FastScan osiąga około 500 kanałów na sekundę, więc cała pamięć z setkami kanałów mija w kilka sekund.
- Pięć trybów odbioru, przełączanych przez RXMOD: Single VFO / Single Scope Watch (SGL SCOPE), pojedynczy VFO z wykresem na żywo kanałów wokół niego, dioda LED, podświetlenie i opcjonalny sygnał dźwiękowy przy sygnale obok Twojej częstotliwości / Dual VFO / Full Watch, oba VFO + do czterech kanałów priorytetowych / Multilist Watch, listy pamięci obu VFO skanowane w tle.
- Skanowanie prosto z VFO: Long * skanuje listę kanału, F + * skanuje wszystkie kanały w FastScan, z A i B w trybie częstotliwości Long * skanuje zakres między nimi.
- Spectrum i Sentinel skanują listy, pasma lub zakresy, z historią do 200 wykryć i czarnymi listami; Spectrum dodaje wodospad (klawisz 8) i powiększenie wokół ostatniego odbioru (klawisz 4). Pasma można grupować w czterech presetach, przywoływanych klawiszami 1 i 3 i zapisywanych klawiszem 7 (ustawiane także w CHIRP).
- SKIP MEM (klawisz 7) ukrywa w Spectrum i Sentinel częstotliwości zapisane już w pamięci, aby znaleźć nowe częstotliwości.
- Wbudowany dekoder POCSAG z automatycznym wykrywaniem 512 / 1200 Bd: do 25 częstotliwości pagerów na liście pamięci o nazwie POCSAG, potem słuchanie jednej z nich na VFO lub skanowanie listy przez Long *. Wiadomości do 230 znaków, około 80 zachowanych w historii (330 po 40 znaków), także po wyłączeniu. Dioda LED, sygnał dźwiękowy i koperta przy odbiorze, skrót F1 / F2 / M Long do wiadomości POCSAG; działa w Single, Dual i Full Watch.
- Opcja menu ChSort: przeglądanie pamięci VFO według listy lub według numeru CHIRP.
- APRS, w aplikacji APRS z F4HWN v8 i w tle na VFO, domyślnie wszystko OFF. Menu AprsRx: odbiór APRS w tle. Menu AprsAk: automatyczne potwierdzanie wiadomości wysłanych na Twój znak (radiotelefon nadaje sam). Menu AprsBn: automatyczny beacon, tylko na częstotliwości TX, na której go włączono (ON).
- Menu VFODBM: w DUAL poziom każdego VFO w dBm między oboma VFO.
- Czytelne ekrany, ze stroną Keys Infos pod F (#), która pokazuje, co robi każdy klawisz na bieżącym ekranie.
- Aplikacje Falcon (poziom API aplikacji 5, zgodne z F4HWN v8):
  - **FKeys**: zmienia przypisanie długich klawiszy i klawiszy F+ ekranu VFO. Wybierz preset (FALCON, F4HWN lub SONIC) albo ustaw każdy klawisz sam; sterowniki CHIRP 5.0.0 mogą edytować tę samą tabelę klawiszy.
  - **FMessage**: 64-znakowe wiadomości tekstowe FSK między radiotelefonami.
    - Wiadomości są zapisywane w radiotelefonie i można je otworzyć z VFO (skrót MESSAGES) lub z aplikacji.
    - Wywołania z melodią, która mówi, kto wywołuje, oraz informacja, które radiotelefony mają otwartą aplikację (melodia i znak wywoławczy ustawiane w FMessageOption).
    - Każdy radiotelefon, który potwierdził ostatnią wiadomość, jest oznaczony znakiem +.
  - **FCatch**: przechwytywanie Close Call sygnałów VHF i UHF.
  - **FirstAid**, **FSurvival** i **FMorse**: na sytuacje awaryjne.
  - **FGuide**: przewodnik po klawiszach i skrótach firmware.
  - **FSystemInfo**: informacje systemowe.
  - **FSnake**: otwarte ściany, klawisze 3/7 w obu kierunkach.
- Instalacja z jednego pliku, multiboot z Sonic i F4HWN v8 (z obsługą aplikacji) oraz dwie edycje: Falcon 4K (4096 kanałów) i Falcon 1K (1024 kanały z własnymi ustawieniami).
- Firmware Falcon jest pisany z użyciem Claude Code.

**Instrukcja obsługi (PL): [docs/Falcon_v5.0.0_User_Guide_PL.pdf](docs/Falcon_v5.0.0_User_Guide_PL.pdf)**. Instrukcja każdej wersji jest też dołączona do [Releases](../../releases).

**Zgodność (5.0.0):** Falcon 5.0 używa pamięci aplikacji F4HWN v8. Wszystkie aplikacje trzeba zainstalować ponownie, a Falcon 5.0 nie działa już na jednym radiotelefonie z F4HWN v7 ani Falcon 4.x: użyj F4HWN v8 jako głównego firmware. Od 4.x kanały, ustawienia i kalibracja są zachowywane; zapisane wiadomości przepadają. Użyj sterowników CHIRP 5.0.0.

## Zrzuty ekranu

Ekrany Falcon, po kolei:

<table>
<tr><td align="center" width="33%"><img src="docs/screenshots/01-single-vfo-rx.png" alt="Pojedynczy VFO, odbiór"><br>1. Pojedynczy VFO, odbiór</td><td align="center" width="33%"><img src="docs/screenshots/02-single-scope-vfo-100.png" alt="Single Scope VFO"><br>2. Single Scope VFO</td><td align="center" width="33%"><img src="docs/screenshots/03-dual-vfo-rx.png" alt="Podwójny VFO, odbiór"><br>3. Podwójny VFO, odbiór</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/04-dual-vfo-full-watch.png" alt="Podwójny VFO, Full Watch"><br>4. Podwójny VFO, Full Watch</td><td align="center" width="33%"><img src="docs/screenshots/05-multilist-watch.png" alt="Multilist Watch"><br>5. Multilist Watch</td><td align="center" width="33%"><img src="docs/screenshots/06-menu-g.png" alt="Menu G"><br>6. Menu G</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/07-menu-all.png" alt="Menu All"><br>7. Menu All</td><td align="center" width="33%"><img src="docs/screenshots/08-spectre-list.png" alt="Spectrum, lista"><br>8. Spectrum, lista</td><td align="center" width="33%"><img src="docs/screenshots/09-sentinel-range.png" alt="Sentinel, zakres"><br>9. Sentinel, zakres</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/10-edit-channel-popup.png" alt="Edycja kanału, okno"><br>10. Edycja kanału, okno</td><td align="center" width="33%"><img src="docs/screenshots/11-edit-channel.png" alt="Edycja kanału"><br>11. Edycja kanału</td><td align="center" width="33%"><img src="docs/screenshots/12-scanlist.png" alt="Listy skanowania"><br>12. Listy skanowania</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/13-scanlist-edit.png" alt="Lista skanowania, edycja"><br>13. Lista skanowania, edycja</td><td align="center" width="33%"><img src="docs/screenshots/14-radio-fm.png" alt="Radio FM"><br>14. Radio FM</td><td align="center" width="33%"><img src="docs/screenshots/15-apps.png" alt="Aplikacje"><br>15. Aplikacje</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/16-fmessage.png" alt="FMessage"><br>16. FMessage</td><td align="center" width="33%"><img src="docs/screenshots/17-fmessage-inbox.png" alt="FMessage, skrzynka odbiorcza"><br>17. FMessage, skrzynka odbiorcza</td><td align="center" width="33%"><img src="docs/screenshots/18-vfo-keys.png" alt="FKeys, klawisze VFO"><br>18. FKeys, klawisze VFO</td></tr>
</table>

## Zawartość

- `firmware/f4hwn.falcon-4k.v5.0.0.bin`: firmware i automatyczny instalator w jednym (5.0.0: F4HWN v8 apps, APRS, VFODBM, API 5; pełna lista zmian na pierwszej stronie instrukcji obsługi). Nazwa pliku daje „Falcon 4k” na liście multiboot UV Studio.
- `firmware/f4hwn.falcon-1k.v5.0.0.bin`: Falcon 1K, ta sama wersja z 1024 kanałami przechowywanymi w ustawieniach własnego slotu (układ F4HWN). W multiboot z Sonic 4K każda zachowuje własne ustawienia i kanały. Falcon 4K dzieli swoje 4096 kanałów z Sonic 4K.
- `Falcon apps/FGuide.app`: opis klawiszy Falcon w radiotelefonie (10 rozdziałów, po angielsku), wersja 5.0.0 dla Falcon 5.0.0.
- `Falcon apps/FSystemInfo.app`: informacje systemowe Falcon (firmware, pamięć, stos, bateria, identyfikacja).
- `Falcon apps/FCatch.app`: przechwytywanie Close Call pobliskich nadajników, z tonem, nazwą kanału pamięci, wyborem VHF / UHF / VHF+UHF, blokowaniem częstotliwości (SK2) i zapisaną historią 17 pozycji (Falcon 3.1.1 lub nowszy).
- `Falcon apps/FKeys.app`: FKeys 5.0.0, zmienia przypisanie długich klawiszy i klawiszy F+ ekranu VFO (presety FALCON, F4HWN, SONIC lub własne).
- `Falcon apps/FirstAid.app`: kroki pierwszej pomocy (ERC 2025) i metronom RKO.
- `Falcon apps/FSurvival.app`: porady przetrwania i latarka SOS.
- `Falcon apps/FMorse.app`: wiadomości Morse’a światłem lub przez radio (dawniej Morse).
- `Falcon apps/FSnake.app`: gra Snake (dawniej Snake F).
- `Falcon apps/Translations`: FirstAid i FSurvival po francusku (FR), hiszpańsku (ES) i polsku (PL).
- `Falcon apps/FMessage.app` i `Falcon apps/FMessageOption.app`: wiadomości między radiotelefonami (FMessage 5.0.0) i ich ustawienia („FMessOption” na liście aplikacji). Zainstaluj obie.
- `F4WHN apps`: 49 dostępnych oficjalnych aplikacji F4HWN (wersja 8.0.0, bez RFLog i AirCopy), opcjonalnie.
- `chirp/falcon4k.chirp.v5.0.0.py`: sterownik CHIRP dla Falcon 4K, z czterema kanałami priorytetowymi, SetRxG i skrótami REVERSE FQ, MESSAGES, FMESSAGE i POCSAG, presetami pasm, 30 listami, menu SCAN i DISPLAY oraz tabelą klawiszy FKeys.
- `chirp/falcon1k.chirp.v5.0.0.py`: sterownik CHIRP dla Falcon 1K (pamięci 995 do 1024: pasma). Akceptuje tylko Falcon 1K 4.x / 5.0; każdy sterownik odrzuca drugą edycję.
- `sources/runtime`: pełne źródła firmware, sterowniki i wbudowane zależności.
- `sources/installer`: źródła tymczasowego instalatora (używa sterowników z `sources/runtime`).
- `sources/fguide`, `sources/fsysteminfo`: źródła FGuide i FSystemInfo.
- `sources/fcatch`: źródła FCatch (przechwytywanie i tony wywodzące się z FSearch / GOGUFW Search, Apache-2.0).
- `sources/firstaid`, `sources/fsurvival`, `sources/fmorse`, `sources/fsnake`: źródła FirstAid, FSurvival (z tłumaczeniami), FMorse i FSnake.
- `sources/fmessage`: źródła i testy FMessage i FMessOption.
- `sources/fkeys`: źródła FKeys.
- `tools`, `validation/tests`, `Dockerfile`, `build-with-docker.sh`: kompilacja i testy.
- `LICENSE`, `NOTICE`: licencje i atrybucje. Źródła stron trzecich zachowują swoje informacje.

## Instalacja

Użyj wersji UVStudio obsługującej F4HWN v8.

Falcon 5.0 instaluje się z F4HWN v7 lub v8 w głównym slocie. Radiotelefon z samym Falcon 4.x lub 3.x nie może go zainstalować: najpierw umieść F4HWN v8 w głównym slocie.

Uruchom F4HWN, otwórz Firmware Slots w UV Studio, usuń stary slot Falcon, jeśli istnieje, zapisz f4hwn.falcon-4k.v5.0.0.bin (Falcon 1K: f4hwn.falcon-1k.v5.0.0.bin) w wolnym slocie 1 do 4, wyłącz, uruchom Falcon i poczekaj na koniec automatycznej instalacji.

Przy pierwszym uruchomieniu pozwól ekranowi instalacji „FALCON v5.0.0” i „Powering Up” dokończyć pracę aż do automatycznego restartu. Nie odcinaj zasilania podczas instalacji; przerwana instalacja jest wznawiana przy następnym uruchomieniu, w tym samym slocie. Jeśli Falcon pokazuje „LOADING MODULES / FROM UV STUDIO”, pozostaw UV Studio podłączone, aż radiotelefon uruchomi się ponownie.

Jeśli aplikacje F4HWN v8 zajmują już obszar Falcon, instalator przenosi je na wolne strony: zachowują numer, kolejność i ustawienia. Jeśli pamięć aplikacji jest na to zbyt pełna, ekran pokazuje `Apps full` / `Free N pages` (N stron do zwolnienia) i nic nie jest usuwane: naciśnij PTT, aby przywrócić główny firmware, usuń aplikacje w UV Studio i zainstaluj ponownie. (Pierwszy plik 5.0.0 pokazywał zamiast tego `S 04 E 10`: pobierz go ponownie.)

Jeśli Falcon pokazuje „MODULES MISSING / REINSTALL FALCON”, jego moduły w pamięci zewnętrznej zostały usunięte lub zastąpione: zapisz ten sam BIN ponownie.

Aplikacje (z `Falcon apps` i `F4WHN apps`) instaluje się osobno z karty Apps w UVStudio, według wyboru. Uruchamia się je z menu aplikacji (F+5) w Falcon.

## Układ pamięci

- Wewnętrzna pamięć flash: rdzeń firmware.
- Pamięć zewnętrzna, na slot firmware: moduły kodu (ładowane na żądanie do 4 KB RAM, odczytywane przez DMA i sprawdzane sprzętowym CRC; moduł może zapisywać flash lub wywołać inny moduł i jest ponownie ładowany przed powrotem do niego) oraz zasoby (czcionki, teksty menu). Zajmują strefę zasobów slotu (0x1CA000 + slot × 16 KB) i bank 48 KB w pamięci aplikacji F4HWN v8 (0x18C000 + slot × 48 KB), oznaczony tam jako zajęty pod nazwą „FALCON DATA”. Dziennik POCSAG znajduje się pod 0x182000 (24 KB). Zobacz `sources/runtime/App/store_layout.h`.
- Wyświetlacz otrzymuje tylko zmienione linie, z pełną klatką co najmniej raz na sekundę.

## Jak działa ta wersja

Full Watch (menu RX Mode „FULL WATCH”) monitoruje oba VFO i do czterech kanałów priorytetowych, z oknem czasowym 100 ms na pozycję. Pozycja jest opuszczana wcześniej (od 50 ms), gdy dwa kolejne pomiary poziomu odbioru są wyraźnie poniżej progu otwarcia blokady szumów (margines 6 dB); w pobliżu progu lub powyżej zachowywane jest pełne 100 ms. Zwykły Dual zachowuje swoje 100 ms, ze stałą oddzielną od Full Watch. F+1 do F+4 ustawiają lub usuwają odpowiedni priorytet. F+EXIT dodaje lub usuwa kanał z listy Monitor poza trwającym wprowadzaniem. Środek ekranu pokazuje „<< F WATCH >>” („<<F WATCH>>”, gdy wymagają tego cztery kanały 4-cyfrowe), a górny pasek pokazuje FW.

Multilist Watch zachowuje dotychczasowe działanie, z dwoma priorytetami (bez dymków z numerami kanałów). Wszystkie skróty F+ działają tam jak w VFO (F+0, F+5, F+6 do F+9, F+SK1/SK2, F+EXIT…), a monitorowanie wznawia się, gdy ekran główny jest bezczynny. Rejestry radiowe, progi blokady szumów i silnik skanowania są zachowane.

Po bezpośrednim wprowadzeniu numeru kanału bez listy strzałki przeglądają kanały w kolejności numerycznej od tej pozycji, pomijając puste miejsca.

Historia: akcja „HISTORY” (F1/F2 krótko lub długo, M długo) otwiera historię z VFO, bez uruchamiania skanowania; tytuł przenosi się na pasek stanu, a lista zyskuje jedną linię. W Spectrum, Sentinel i z VFO słuchana pozycja (strzałki) używa własnej modulacji i szerokości pasma; długie naciśnięcie 1: częstotliwość pozycji trafia do głównego VFO (tryb częstotliwości), a ekran wraca do VFO.

Wiadomości: `*` przełącza między stroną HISTORY a stroną MESSAGES (skanowanie i odbiór są zatrzymane na MESSAGES). Każda wiadomość odebrana przez FMessage jest tam zapisywana automatycznie (w dzienniku POCSAG, pamięć zewnętrzna 0x182000, zachowana po wyłączeniu); 32 najnowsze są wyświetlane jako „01-AA: START”, od najnowszej, z numerem przybycia od 01 do 32 (nie zmienia się także po usunięciu) i linią przerywaną przed pierwszą wiadomością od włączenia zasilania. `M` otwiera wiadomość, `6` ją usuwa (DELETE?), długie `6` usuwa wszystko (CLEAR ALL?). Akcja „MESSAGES” (F1/F2, M długo) otwiera historię bezpośrednio na tej stronie. Ekran, odczyt i usuwanie znajdują się w zewnętrznym module „messages”. Dziennik RX/TX już nie istnieje.

POCSAG: drugie `*` otwiera stronę POCSAG, która odczytuje dziennik zapisany przez dekoder POCSAG (pamięć zewnętrzna 0x182000, 6 sektorów, do 230 znaków na wiadomość, zachowany po wyłączeniu); te same klawisze co w MESSAGES.

FMessage: akcja „FMESSAGE” (F1/F2, M długo) otwiera aplikację FMessage (skrót aplikacji 15); podwójny sygnał, jeśli nie jest zainstalowana.

REVERSE: linia „REVERSE:” ON/OFF w edytorze kanału, akcja „REVERSE FQ”, wskaźnik „R” zamiast +/-; jak w F4HWN ustawienie jest zapisywane i działa także w trybie częstotliwości.

Dźwięk odbioru dopasowany do F4HWN: domyślne wartości układu w FM, AM i USB, menu SetRxG (bramka szumów RX, domyślnie ON, wymuszona na ON z kompanderem RX; bajt 0x00A0C0 jak w F4HWN), kompander poprawiony dla BK4829. Moce nadawania i poziom tonu 1750 Hz jak w F4HWN; ton 1750 Hz słychać w głośniku.

Zapis VFO: częstotliwość i numer kanału są zapisywane 3 s po ostatniej zmianie (mniejsze zużycie pamięci) oraz natychmiast przed nadawaniem, menu, skanowaniem lub aplikacją.

Skróty: przytrzymany klawisz (F1, F2, M długo) nie wywołuje niczego innego po swojej akcji; historia, Spectrum, Sentinel, skanowania i FMessage otwarte skrótem ignorują wciąż wciśnięty klawisz do jego zwolnienia.

VOX: przejęty z F4HWN (menu VOX OFF/1 do 10, akcja „VOX”, ikona na pasku stanu; te same bajty ustawień i progi kalibracji co F4HWN).

Skaner: Spectrum, skanowania VFO (F+*, długie naciśnięcie *, ML Watch) i historia otwarta ze Spectrum lub z VFO reagują na stały wzrost o 5 (2,5 dB); ich czułość ustawia blokada szumów w dBm. Sentinel i jego historia zachowują dynamiczny próg DS (klawisze * i F).

Aplikacja FSystemInfo pokazuje minimalny wolny stos zmierzony od uruchomienia.

Pamięć aplikacji F4HWN v8: 192 strony po 4 KB. DTMF i Live Viewer nie są włączone.

## Kompilacja

Z Dockerem:

```sh
bash build-with-docker.sh
```

Lokalnie: ARM GNU Toolchain 13.2.Rel1 (`arm-none-eabi-gcc` w PATH), CMake >= 3.22, Ninja i Python 3 z `zopfli==0.4.3`.

```sh
python3 -m pip install zopfli==0.4.3
bash tools/build-local.sh
```

Pliki BIN „wszystko w jednym” (Falcon 1K i Falcon 4K) są generowane w `firmware/`. Wersja jest odczytywana z `sources/runtime/CMakePresets.json` (`VERSION_STRING_2`). `sources/runtime/build/S4K/onefile-measurements.json` (i `build/S1K` dla 1K) podaje wykorzystanie wewnętrznej pamięci flash i pamięci zewnętrznej.

Styl kodu opisuje `sources/.clang-format`.

Aby ponownie skompilować aplikacje Falcon:

```sh
bash sources/fguide/guide/build.sh
bash sources/fsysteminfo/sysinfo/build.sh
bash sources/fmessage/fmessage/build.sh
bash sources/fmessage/fmsgoption/build.sh
bash sources/fkeys/keys/build.sh
```

## Testy

Po kompilacji zainstaluj zależności, a potem uruchom:

```sh
python3 -m pip install -r tools/requirements-tests.txt
bash tools/test-local.sh
```

Testy ARM uruchamiają skompilowany firmware z symulowanymi peryferiami; nie zastępują testu na radiotelefonie. Testy FMessage i FMessOption są opisane w `sources/fmessage/README.md`.

## Integralność

`SHA256SUMS` zawiera sumy kontrolne plików archiwum, z wyjątkiem samego tego pliku.

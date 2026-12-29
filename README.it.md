# Falcon v5.0.0

[English](README.md) | [Français](README.fr.md) | [Español](README.es.md) | [Русский](README.ru.md) | [Deutsch](README.de.md) | [Polski](README.pl.md) | **Italiano**

Firmware per UV-K1 / K5(v3), derivato da [Sonic](https://github.com/Robby69400/Sonic) e compatibile con [F4HWN](https://github.com/armel/uv-k1-k5v3-firmware-custom) v8.

> [!WARNING]
> Falcon 5.0 usa la memoria app di F4HWN v8. Non tenerlo sulla stessa radio di F4HWN v7 o Falcon 4.x: ognuno cancellerebbe le app dell’altro. Dopo l’installazione, reinstallare tutte le app con UV Studio.

- Falcon trasforma l’UV-K1 / K5(v3) in uno scanner e ricevitore veloce e completo, con gli strumenti per trovare, seguire e decodificare ciò che è in onda. Tutto resta pratico e leggibile.
- Canali, liste e bande si possono creare e modificare direttamente dalla tastiera.
- Uno scanner molto veloce: la scansione normale percorre circa 300 canali al secondo, e FastScan raggiunge circa 500 canali al secondo, così un’intera memoria di centinaia di canali scorre in pochi secondi.
- Cinque modalità di ricezione, ciclate con RXMOD: Single VFO / Single Scope Watch (SGL SCOPE), un VFO singolo con uno scope in tempo reale dei canali attorno, LED, retroilluminazione e bip opzionale per un segnale vicino al tuo / Dual VFO / Full Watch, entrambi i VFO + fino a quattro canali prioritari / Multilist Watch, le liste di memorie di entrambi i VFO scansionate in sottofondo.
- Scansione direttamente dal VFO: Long * scansiona la lista del canale, F + * scansiona tutti i canali in FastScan, con A e B in modalità frequenza Long * scansiona l’intervallo tra di loro.
- Spectrum e Sentinel scansionano liste, bande o intervalli, con una cronologia fino a 200 rilevamenti e blacklist; Spectrum aggiunge un waterfall (tasto 8) e uno zoom attorno all’ultima ricezione (tasto 4). Le bande si possono raggruppare in quattro preset, richiamati con i tasti 1 e 3 e salvati con il tasto 7 (impostabili anche in CHIRP).
- SKIP MEM (tasto 7) nasconde in Spectrum e Sentinel le frequenze già in memoria, per trovare nuove frequenze.
- Decoder POCSAG integrato, con rilevamento automatico 512 / 1200 Bd: fino a 25 frequenze di cercapersone in una lista di memorie chiamata POCSAG, poi ascoltarne una dal VFO o scansionare la lista con Long *. Messaggi fino a 230 caratteri, circa 80 conservati nella cronologia (330 da 40 caratteri), anche dopo lo spegnimento. LED, bip e busta alla ricezione, scorciatoia F1 / F2 / M Long verso i messaggi POCSAG; funziona in Single, Dual e Full Watch.
- Opzione di menu ChSort: scorrere le memorie del VFO per lista o per numero CHIRP.
- APRS, nell’app APRS di F4HWN v8 e in background sul VFO, tutto su OFF per impostazione predefinita. Menu AprsRx: ricezione APRS in background. Menu AprsAk: conferma automatica dei messaggi inviati al proprio nominativo (la radio trasmette da sola). Menu AprsBn: beacon automatico, solo sulla frequenza TX dove è stato messo su ON.
- Menu VFODBM: in DUAL, il livello di ogni VFO in dBm tra i due VFO.
- Schermate chiare, con una pagina Keys Infos su F (#) che elenca cosa fa ogni tasto nella schermata corrente.
- App Falcon (livello API delle app 5, compatibili con F4HWN v8):
  - **FKeys**: riassegna i tasti lunghi e F+ della schermata VFO. Scegli un preset (FALCON, F4HWN o SONIC) o imposta ogni tasto da te; i driver CHIRP 5.0.0 possono modificare la stessa tabella dei tasti.
  - **FMessage**: messaggi di testo FSK da 64 caratteri tra radio.
    - I messaggi sono salvati nella radio e si possono aprire dal VFO (scorciatoia MESSAGES) o dall’app.
    - Chiamate con una melodia che indica chi chiama, e indicazione delle radio che hanno l’app aperta (melodia e nominativo impostati in FMessageOption).
    - Ogni radio che ha confermato l’ultimo messaggio è contrassegnata con un +.
  - **FCatch**: cattura Close Call dei segnali VHF e UHF.
  - **FirstAid**, **FSurvival** e **FMorse**: per le situazioni di emergenza.
  - **FGuide**: guida ai tasti e alle scorciatoie del firmware.
  - **FSystemInfo**: informazioni di sistema.
  - **FSnake**: pareti aperte, tasti 3/7 per entrambe le direzioni.
- Installazione da un solo file, multiboot con Sonic e F4HWN v8 (app supportate), e due edizioni: Falcon 4K (4096 canali) e Falcon 1K (1024 canali con impostazioni proprie).
- Il firmware Falcon è sviluppato con Claude Code.

**Guida utente (IT): [docs/Falcon_v5.0.0_User_Guide_IT.pdf](docs/Falcon_v5.0.0_User_Guide_IT.pdf)**. La guida di ogni versione è allegata anche alle [Releases](../../releases).

**Compatibilità (5.0.0):** Falcon 5.0 usa la memoria app di F4HWN v8. Tutte le app vanno reinstallate, e Falcon 5.0 non convive più su una radio con F4HWN v7 né con Falcon 4.x: usare F4HWN v8 come firmware principale. Dalla 4.x, canali, impostazioni e calibrazione sono conservati; i messaggi salvati vanno persi. Usare i driver CHIRP 5.0.0.

## Schermate

Schermate di Falcon, in ordine:

<table>
<tr><td align="center" width="33%"><img src="docs/screenshots/01-single-vfo-rx.png" alt="VFO singolo, ricezione"><br>1. VFO singolo, ricezione</td><td align="center" width="33%"><img src="docs/screenshots/02-single-scope-vfo-100.png" alt="Single Scope VFO"><br>2. Single Scope VFO</td><td align="center" width="33%"><img src="docs/screenshots/03-dual-vfo-rx.png" alt="VFO doppio, ricezione"><br>3. VFO doppio, ricezione</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/04-dual-vfo-full-watch.png" alt="VFO doppio, Full Watch"><br>4. VFO doppio, Full Watch</td><td align="center" width="33%"><img src="docs/screenshots/05-multilist-watch.png" alt="Multilist Watch"><br>5. Multilist Watch</td><td align="center" width="33%"><img src="docs/screenshots/06-menu-g.png" alt="Menu G"><br>6. Menu G</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/07-menu-all.png" alt="Menu All"><br>7. Menu All</td><td align="center" width="33%"><img src="docs/screenshots/08-spectre-list.png" alt="Spectrum, lista"><br>8. Spectrum, lista</td><td align="center" width="33%"><img src="docs/screenshots/09-sentinel-range.png" alt="Sentinel, intervallo"><br>9. Sentinel, intervallo</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/10-edit-channel-popup.png" alt="Modifica canale, finestra"><br>10. Modifica canale, finestra</td><td align="center" width="33%"><img src="docs/screenshots/11-edit-channel.png" alt="Modifica canale"><br>11. Modifica canale</td><td align="center" width="33%"><img src="docs/screenshots/12-scanlist.png" alt="Liste di scansione"><br>12. Liste di scansione</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/13-scanlist-edit.png" alt="Lista di scansione, modifica"><br>13. Lista di scansione, modifica</td><td align="center" width="33%"><img src="docs/screenshots/14-radio-fm.png" alt="Radio FM"><br>14. Radio FM</td><td align="center" width="33%"><img src="docs/screenshots/15-apps.png" alt="App"><br>15. App</td></tr>
<tr><td align="center" width="33%"><img src="docs/screenshots/16-fmessage.png" alt="FMessage"><br>16. FMessage</td><td align="center" width="33%"><img src="docs/screenshots/17-fmessage-inbox.png" alt="FMessage, posta in arrivo"><br>17. FMessage, posta in arrivo</td><td align="center" width="33%"><img src="docs/screenshots/18-vfo-keys.png" alt="FKeys, tasti VFO"><br>18. FKeys, tasti VFO</td></tr>
</table>

## Contenuto

- `firmware/f4hwn.falcon-4k.v5.0.0.bin`: firmware e installatore automatico tutto in uno (5.0.0: F4HWN v8 apps, APRS, VFODBM, API 5; changelog completo alla prima pagina della guida utente). Il nome del file dà “Falcon 4k” nella lista multiboot di UV Studio.
- `firmware/f4hwn.falcon-1k.v5.0.0.bin`: Falcon 1K, la stessa versione con 1024 canali conservati nelle impostazioni del proprio slot (organizzazione F4HWN). In multiboot con Sonic 4K, ciascuno conserva impostazioni e canali propri. Falcon 4K condivide i suoi 4096 canali con Sonic 4K.
- `Falcon apps/FGuide.app`: riferimento dei tasti Falcon nella radio (10 sezioni, in inglese), versione 5.0.0 per Falcon 5.0.0.
- `Falcon apps/FSystemInfo.app`: informazioni di sistema Falcon (firmware, memoria, stack, batteria, identità).
- `Falcon apps/FCatch.app`: cattura Close Call dei trasmettitori vicini, con tono, nome del canale di memoria, scelta VHF / UHF / VHF+UHF, blocco delle frequenze (SK2) e una cronologia salvata di 17 voci (Falcon 3.1.1 o successivo).
- `Falcon apps/FKeys.app`: FKeys 5.0.0, riassegna i tasti lunghi e F+ della schermata VFO (preset FALCON, F4HWN, SONIC o personalizzato).
- `Falcon apps/FirstAid.app`: passi di primo soccorso (ERC 2025) e metronomo RCP.
- `Falcon apps/FSurvival.app`: consigli di sopravvivenza e torcia SOS.
- `Falcon apps/FMorse.app`: messaggi Morse con la luce o via radio (ex Morse).
- `Falcon apps/FSnake.app`: gioco Snake (ex Snake F).
- `Falcon apps/Translations`: FirstAid e FSurvival in francese (FR), spagnolo (ES) e polacco (PL).
- `Falcon apps/FMessage.app` e `Falcon apps/FMessageOption.app`: messaggi tra radio (FMessage 5.0.0) e relative impostazioni (“FMessOption” nella lista delle app). Installarle entrambe.
- `F4WHN apps`: le 49 app ufficiali F4HWN disponibili (versione 8.0.0, senza RFLog e AirCopy), facoltative.
- `chirp/falcon4k.chirp.v5.0.0.py`: driver CHIRP per Falcon 4K, con i quattro canali prioritari, SetRxG e le scorciatoie REVERSE FQ, MESSAGES, FMESSAGE e POCSAG, i preset di bande, 30 liste, i menu SCAN e DISPLAY e la tabella dei tasti di FKeys.
- `chirp/falcon1k.chirp.v5.0.0.py`: driver CHIRP per Falcon 1K (memorie da 995 a 1024: le bande). Accetta solo Falcon 1K 4.x / 5.0; ogni driver rifiuta l’altra edizione.
- `sources/runtime`: sorgenti completi del firmware, driver e dipendenze incorporate.
- `sources/installer`: sorgenti dell’installatore temporaneo (riusa i driver di `sources/runtime`).
- `sources/fguide`, `sources/fsysteminfo`: sorgenti di FGuide e FSystemInfo.
- `sources/fcatch`: sorgenti di FCatch (cattura e toni derivati da FSearch / GOGUFW Search, Apache-2.0).
- `sources/firstaid`, `sources/fsurvival`, `sources/fmorse`, `sources/fsnake`: sorgenti di FirstAid, FSurvival (con le loro traduzioni), FMorse e FSnake.
- `sources/fmessage`: sorgenti e test di FMessage e FMessOption.
- `sources/fkeys`: sorgenti di FKeys.
- `tools`, `validation/tests`, `Dockerfile`, `build-with-docker.sh`: compilazione e test.
- `LICENSE`, `NOTICE`: licenze e attribuzioni. I sorgenti di terzi conservano le loro note.

## Installazione

Usare una versione di UVStudio che supporti F4HWN v8.

Falcon 5.0 si installa da F4HWN v7 o v8 nello slot principale. Una radio con solo Falcon 4.x o 3.x non può installarlo: mettere prima F4HWN v8 nello slot principale.

Avviare F4HWN, aprire Firmware Slots in UV Studio, eliminare il vecchio slot Falcon se presente, scrivere f4hwn.falcon-4k.v5.0.0.bin (Falcon 1K: f4hwn.falcon-1k.v5.0.0.bin) in uno slot libero da 1 a 4, spegnere, avviare Falcon e attendere la fine dell’installazione automatica.

Al primo avvio, lasciare che la schermata di installazione “FALCON v5.0.0” e “Powering Up” finisca il suo lavoro fino al riavvio automatico. Non togliere l’alimentazione durante l’installazione; un’installazione interrotta riprende all’avvio successivo, nello stesso slot. Se Falcon mostra “LOADING MODULES / FROM UV STUDIO”, lasciare UV Studio collegato fino al riavvio della radio.

Se delle app F4HWN v8 occupano già l’area Falcon, l’installatore le sposta in pagine libere: mantengono numero, ordine e impostazioni. Se la memoria delle app è troppo piena, lo schermo mostra `Apps full` / `Free N pages` (N pagine da liberare) e non viene cancellato nulla: premere PTT per ripristinare il firmware principale, rimuovere delle app in UV Studio e ripetere l’installazione. (Il primo file 5.0.0 mostrava invece `S 04 E 10`: scaricarlo di nuovo.)

Se Falcon mostra “MODULES MISSING / REINSTALL FALCON”, i suoi moduli nella memoria esterna sono stati cancellati o sostituiti: scrivere di nuovo lo stesso BIN.

Le app (quelle di `Falcon apps` e `F4WHN apps`) si installano separatamente dalla scheda Apps di UVStudio, a scelta. Si avviano dal menu delle app (F+5) in Falcon.

## Organizzazione della memoria

- Flash interna: il nucleo del firmware.
- Memoria esterna, per slot di firmware: i moduli di codice (caricati su richiesta in 4 KB di RAM, letti via DMA e verificati dal CRC hardware; un modulo può scrivere la flash o chiamare un altro modulo, e viene ricaricato prima di tornarvi) e le risorse (font, testi dei menu). Usano la zona asset dello slot (0x1CA000 + slot × 16 KB) e un banco da 48 KB nella memoria app di F4HWN v8 (0x18C000 + slot × 48 KB), dichiarato occupato con il nome “FALCON DATA”. Il giornale POCSAG è a 0x182000 (24 KB). Vedi `sources/runtime/App/store_layout.h`.
- Il display riceve solo le righe modificate, con un fotogramma completo almeno una volta al secondo.

## Come funziona questa versione

Full Watch (menu RX Mode “FULL WATCH”) sorveglia entrambi i VFO e fino a quattro canali prioritari, con una finestra di 100 ms per posizione. Una posizione viene lasciata prima (da 50 ms) quando due misure successive del livello ricevuto sono chiaramente sotto la soglia di apertura dello squelch (margine di 6 dB); vicino o sopra la soglia, si mantengono i 100 ms interi. Il Dual ordinario mantiene i suoi 100 ms, con una costante separata da quella di Full Watch. F+1 a F+4 impostano o rimuovono la priorità corrispondente. F+EXIT aggiunge o rimuove il canale dalla lista Monitor fuori da un inserimento in corso. Il centro dello schermo mostra “<< F WATCH >>” (“<<F WATCH>>” quando quattro canali a 4 cifre lo richiedono) e la barra superiore mostra FW.

Multilist Watch mantiene il comportamento precedente, con le sue due priorità (senza bolle con i numeri dei canali). Tutte le scorciatoie F+ vi funzionano come nel VFO (F+0, F+5, F+6 a F+9, F+SK1/SK2, F+EXIT…), e la sorveglianza riprende appena la schermata principale è inattiva. I registri radio, le soglie di squelch e il motore di scansione sono mantenuti.

Dopo l’inserimento diretto di un numero di canale senza lista, le frecce scorrono i canali in ordine numerico da quella posizione, saltando gli spazi vuoti.

Cronologia: l’azione “HISTORY” (F1/F2 breve o lunga, M lunga) apre la cronologia dal VFO, senza avviare una scansione; il titolo passa nella barra di stato e la lista guadagna una riga. In Spectrum, Sentinel e dal VFO, una voce ascoltata (frecce) usa la propria modulazione e larghezza di banda; pressione lunga su 1: la frequenza della voce va al VFO principale (modalità frequenza) e lo schermo torna al VFO.

Messaggi: `*` passa dalla pagina HISTORY alla pagina MESSAGES (scansione e ricezione sono ferme su MESSAGES). Ogni messaggio ricevuto da FMessage vi viene salvato automaticamente (nel giornale POCSAG, memoria esterna 0x182000, conservato dopo lo spegnimento); i 32 più recenti sono elencati come “01-AA: START”, dal più recente, con un numero d’arrivo da 01 a 32 (non cambia nemmeno dopo una cancellazione) e una linea tratteggiata prima del primo messaggio dall’accensione. `M` apre il messaggio, `6` lo cancella (DELETE?), `6` lungo cancella tutto (CLEAR ALL?). L’azione “MESSAGES” (F1/F2, M lunga) apre la cronologia direttamente su questa pagina. Schermata, lettura e cancellazione sono nel modulo esterno “messages”. Il registro RX/TX non esiste più.

POCSAG: un secondo `*` apre la pagina POCSAG, che legge il giornale scritto dal decoder POCSAG (memoria esterna 0x182000, 6 settori, fino a 230 caratteri per messaggio, conservato dopo lo spegnimento); stessi tasti di MESSAGES.

FMessage: l’azione “FMESSAGE” (F1/F2, M lunga) apre l’app FMessage (scorciatoia app 15); doppio bip se non è installata.

REVERSE: riga “REVERSE:” ON/OFF nell’editor del canale, azione “REVERSE FQ”, indicatore “R” al posto di +/-; come in F4HWN, l’impostazione è salvata e funziona anche in modalità frequenza.

Audio ricevuto allineato a F4HWN: valori predefiniti del chip in FM, AM e USB, menu SetRxG (noise gate RX, ON per impostazione predefinita, forzato su ON con il compander RX; byte 0x00A0C0 come in F4HWN), compander corretto per il BK4829. Potenze TX e livello del tono a 1750 Hz come in F4HWN; il tono a 1750 Hz si sente nell’altoparlante.

Salvataggio del VFO: la frequenza e il numero di canale sono salvati 3 s dopo l’ultima modifica (minore usura della memoria), e subito prima di una trasmissione, del menu, di una scansione o di un’app.

Scorciatoie: un tasto tenuto premuto (F1, F2, M lunga) non attiva nient’altro dopo la sua azione; la cronologia, Spectrum, Sentinel, le scansioni e FMessage aperti da una scorciatoia ignorano il tasto ancora premuto finché non viene rilasciato.

VOX: ripreso da F4HWN (menu VOX OFF/1 a 10, azione “VOX”, icona nella barra di stato; stessi byte di impostazione e soglie di calibrazione di F4HWN).

Scanner: Spectrum, le scansioni VFO (F+*, pressione lunga su *, ML Watch) e la cronologia aperta da Spectrum o dal VFO scattano su un aumento fisso di 5 (2,5 dB); la loro sensibilità è regolata dallo squelch in dBm. Sentinel e la sua cronologia mantengono la soglia dinamica DS (tasti * e F).

L’app FSystemInfo mostra lo stack libero minimo misurato dall’avvio.

Memoria app di F4HWN v8: 192 pagine da 4 KB. DTMF e Live Viewer non attivati.

## Compilazione

Con Docker:

```sh
bash build-with-docker.sh
```

In locale: ARM GNU Toolchain 13.2.Rel1 (`arm-none-eabi-gcc` nel PATH), CMake >= 3.22, Ninja e Python 3 con `zopfli==0.4.3`.

```sh
python3 -m pip install zopfli==0.4.3
bash tools/build-local.sh
```

I BIN tutto in uno (Falcon 1K e Falcon 4K) sono generati in `firmware/`. La versione è letta da `sources/runtime/CMakePresets.json` (`VERSION_STRING_2`). `sources/runtime/build/S4K/onefile-measurements.json` (e `build/S1K` per la 1K) indica l’uso della flash interna e della memoria esterna.

Lo stile del codice è descritto da `sources/.clang-format`.

Per ricompilare le app Falcon:

```sh
bash sources/fguide/guide/build.sh
bash sources/fsysteminfo/sysinfo/build.sh
bash sources/fmessage/fmessage/build.sh
bash sources/fmessage/fmsgoption/build.sh
bash sources/fkeys/keys/build.sh
```

## Test

Dopo la compilazione, installare le dipendenze, poi eseguire:

```sh
python3 -m pip install -r tools/requirements-tests.txt
bash tools/test-local.sh
```

I test ARM eseguono il firmware compilato con periferiche simulate; non sostituiscono un test sulla radio. I test di FMessage e FMessOption sono descritti in `sources/fmessage/README.md`.

## Integrità

`SHA256SUMS` contiene le impronte dei file dell’archivio, tranne questo file stesso.

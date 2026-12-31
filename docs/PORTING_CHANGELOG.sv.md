# Ändringslogg för portningen: loss från Arduino-ramverket

[English](PORTING_CHANGELOG.md)

DALHAL flyttas bort från det hårda beroendet av Arduino-ramverket och av PlatformIO-forkar (pioarduino).
Målet är att DALHAL kör på ett tunt Arduino-liknande portlager, på samma sätt som PC-simuleringen redan gör,
ovanpå tillverkarnas SDK:er (ESP-IDF, senare Teensy 4.x, RP2040/RP2350, STM32).
Arduino-byggena (ESP32, ESP8266) fortsätter att fungera hela tiden.

**Läget:** pågående arbete. Alla riktiga enhetsbyggen i `platformio.ini` använder fortfarande `framework = arduino`.
Det enda bygget utan Arduino-ramverket är `targets/esp-idf`. Det har WiFi, webbgränssnittet, OTA, failsafe och HomeAssistant,
men ännu inga externa drivrutiner, ThingSpeak/REST, mDNS eller fillistning, och på hårdvara är hittills uppstart, WiFi, LittleFS, NTP, WebSocket-API, OTA och failsafe verifierade (se dess [README](../targets/esp-idf/README.md)). DALHAL-kärnan använder fortfarande Arduinos
*API* (`millis`, `digitalWrite`, `Serial`, `F()` …) med avsikt: på backends utan Arduino kommer det från de tunna portarna i `ports/`.
ESP8266 blir troligen kvar på Arduino-kärnan, backend-modellen klarar båda.

Lagren och reglerna beskrivs i [PLATFORM_CONTRACT.md](PLATFORM_CONTRACT.md) (på engelska).
Den här filen listar vad som gjorts, ett kapitel per dag, senaste först.

## Plan

| Steg | Vad | Status |
|---|---|---|
| 1 | PC-simuleringen bygger igen | klart |
| 2 | Portar i `ports/common` + `ports/pc` | klart |
| 3 | ESP-IDF-target utan Arduino (`targets/esp-idf`) | körs på esp32dev |
| 4 | Nätverk, webbserver/WebSocket, OTA, failsafe, HomeAssistant på ESP-IDF | WiFi, WebSocket, OTA, failsafe verifierade på esp32dev, HomeAssistant inte än; mDNS, SD-kort, W5500, HTTP-klient kvar |
| 5 | Drivrutiner en i taget (I2C, OneWire, DHT, WS2812, REGO600 …) | I2C, UART, 1-Wire, DHT, WS2812, SSD1306 klara, hela användarens cfg körs på ESP-IDF |

## Byggen

| Bygge | Kommando |
|---|---|
| ESP32 (Arduino) | `pio run -e esp32dev` |
| ESP8266 (Arduino) | `pio run -e esp12e` |
| PC-simulering | `pio run -e pc_sim`, för gdb `pio run -e pc_sim_debug`, eller CMake i `pc_simulation/` |
| ESP32 på ren ESP-IDF | `pio run -d targets/esp-idf` |
| ESP32-C6 på ren ESP-IDF | `pio run -d targets/esp-idf -e waveshare_esp32c6_zero_4mb` (eller `_8mb`) |
| ESP32-C3 på ren ESP-IDF | `pio run -d targets/esp-idf -e seeed_xiao_esp32c3` / `-e waveshare_esp32c3_zero` |
| Raspberry Pi Pico (RP2040) på ren pico-sdk | CMake + Ninja i `targets/pico`, se `targets/pico/README.md` |

---

## 2026-12-31

### Tillagt

- Nytt kort: modulen ESP32-C3-WROOM-02U (4 MB flash, U.FL-antenn; WROOM-02 med kretskortsantenn är likadan) på
  ett eget kort, kortdefine `esp32c3_wroom_02u`.
  - Env:erna `esp32c3_wroom_02u` i `targets/esp-idf` och `targets/recovery`, och `idf_` / `recovery_` / `full_` i
    roten.
  - GPIO-lista med alla modulens pads: GPIO 0-10, UART0-pinnarna 20/21, och USB 18/19 reserverade för USB
    Serial/JTAG.
  - Modulen har ingen LED, så heartbeat är av tills `Heartbeat`-posten i `/sys/cfg.json` sätter en pin.
  - Pinout i GUI:t med modulens pad-ordning och strapping-pinnarna noterade.
  - Inte byggt än.
- FX-exemplet `fireworks` (`APIFrontendFiles/ext/fx/examples/fireworks.fxs`, i `APIextensions/fx.zip`). En raket
  går upp längs en slumpad sträng från marken och smäller nära stångtoppen. Gnistorna regnar sedan ned över alla
  strängar, varje sträng med sin egen nyans av smällens färg, och glittrar när de faller.
  - Raketspåret har en egen snabb uttoning (`trail`), skild från regnets (`fade`). Huvudet visas alltid med full
    styrka.
  - Smällhöjden är en parameter: `height` i % av strängen från marken (standard 95), och `spread` för hur mycket
    lägre en raket får smälla på måfå (standard 15).
  - Parametrarna styr pausen mellan raketerna, stigningen, gnisttätheten, smällens längd, fallhastigheten,
    uttoningen, spårets uttoning och färgspridningen.
  - 30 steg per LED, ungefär 17 ms på 1600 LED:ar, så filen sätter `fps 25`.
  - fxtest: JS-VM:en och C-VM:en är bitidentiska över 400 frames. Inte kört i granen än.
- PlatformIO-miljön `pico` i root-`platformio.ini`, en proxy för CMake-targetet `targets/pico`
  (`tools/pio_cmake_pico.py`).
  - Build kör CMake-configure och sedan ninja. Upload kör `picotool load -f -x` över USB och behöver ingen port.
    Size, Clean och Full Clean fungerar också.
  - IntelliSense: PlatformIOs `idedata` görs från `build/compile_commands.json`, så Pico-koden är levande när
    miljön `pico` är vald.
  - Verktygen kommer från Raspberry Pi Pico-extensionen för VS Code (`~/.pico-sdk`). Andra versioner kan sättas med
    `custom_pico_cmake`, `custom_pico_ninja` och `custom_pico_picotool`.

### Ändrat

- Picos flash-layout: LittleFS är nu 256 KB i stället för 768 KB, på offset 0x1C0000 överst av 2 MB. Appen får
  1,5 MB när recovery-updatern (256 KB) ligger före den, och 1,75 MB tills dess. Konfigurationsfiler och skript är
  små, så utrymmet går till appen i stället (core1-tasks senare). Ingen Pico hade flashats än, så inget filsystem
  flyttades.

---

## 2026-12-30

### Tillagt

- Nytt target: Raspberry Pi Pico 1 (RP2040) på ren pico-sdk 2.2.0 med CMake, i `targets/pico` (`README.md`
  där). Steg 1 och 2 av Pico-porten är klara. Allt bygger och länkar utan varningar (appen ~770 KB av 1 MB,
  statiskt RAM ~70 KB av 264 KB). Inget är testat på hårdvara än.
  - Ny backend `DALHAL_BACKEND_PICOSDK` (`DALHAL_PICO_SDK=1`, plattform `DALHAL_PLATFORM_RP2040`). Nya
    förmågor i `Platform.h`: `DALHAL_HAS_ASYNC_WEBSERVER` (Arduino eller pico-sdk), `DALHAL_HAS_WS2812FX` och
    `DALHAL_HAS_ADAFRUIT_SSD1306` (inte pico-sdk). Webbservern, `FS_Http`, `App_Arduino.cpp` och WebSocket-API:t
    använder nu `DALHAL_HAS_ASYNC_WEBSERVER` i stället för `DALHAL_BACKEND_ARDUINO`.
  - `ports/pico-sdk/Arduino`: tid, GPIO, ADC (26-29), `random`, och `Serial` på rå USB-stdio (inga
    CRLF-ändringar, så det inramade serie-API:t / Web Serial fungerar). `delay()`/`yield()` pollar nätverket och
    matar watchdogen.
  - `ports/pico-sdk/LittleFS`: littlefs v2.11 (kopierat till `ports/pico-sdk/littlefs`, samma version och
    diskformat som ESP-IDF), direkt på flashen. 768 KB överst av 2 MB, så en firmwareuppdatering behåller filerna.
    `fs/format` och rå image-backup fungerar (`PicoFS::RawSize/RawRead`, XIP).
  - `ports/pico-sdk/PicoNet`: W5500 i MACRAW-läge (socket 0, alla 32 KB buffert) under lwIP 2.2.1 (NO_SYS,
    raw API, pollat). Det ger DHCP med statisk reserv, DNS, mDNS, SNTP samt `PicoTcpClient`/`PicoTcpServer`
    (= `TcpClient`, som används av MQTT, HTTP-klienten och webbservern).
  - `ports/teensy/ESPAsyncWebServer` beror inte längre på QNEthernet: nätverkstyperna är `WebNetClient`/
    `WebNetServer`/`WebNetFS` per plattform, så Teensy och Pico delar den.
  - Drivrutiner i `src/DALHAL/Drivers/*/..._PicoSDK.cpp`: UART (uart0/1, RX-ringbuffert från avbrottet, RX
    invert), I2C (i2c0/1, `Wire()` är nullptr), 1-Wire och DHT (ESP-IDF-timingen), SPI-buss (spi0/1),
    W5500-länk. PWM i `Platform/Pwm.cpp`. Pinnarna kontrolleras mot RP2040:s fasta pinfunktioner.
  - GPIO-managern har RP2040:s pintabell: 0-22 och 26-28 I/O, 24 VBUS sense, 25 LED, 29 VSYS/3 ADC.
  - `system/info` på Pico: `mac` (gjord av flashens unika id, används för att bekräfta format), app-området,
    `cpu_mhz`, `littlefs`. Heartbeat-LED:n sitter på GPIO 25.
  - Watchdog: hårdvarans max (~8,3 s). En HardFault eller abort märks i watchdog scratch 0, så
    återstartsorsaken visar den som en krasch.
- `String` (`ports/common/WString`): `startsWith`, `endsWith`, `charAt`.

### Inte än på Pico

- OTA och recovery-updatern (`POST /update` svarar 501), core1-task-API:t med FX-motorn, WS2812, SSD1306,
  REST-klientenheterna, och enheterna som bara finns på ESP-IDF (UART-brygga, REGO600-panel, SPI-master,
  FX_RP2040).

---

## 2026-12-29

### Tillagt

- Teensy 4.1 med en `W5500`-post: kabeln avgör vid boot (`ports/teensy/QNEthernetDriver/DalhalQnDriver.cpp`).
  När båda kretsarna svarar läses båda PHY:arna var 50:e ms (W5500 PHYCFGR, inbyggda BMSR via MDIO), den första med
  länk vinner, W5500 när båda eller ingen har länk inom 4 s (`DALHAL_QN_LINK_WAIT_MS`). Den inbyggda PHY:n stängs av
  igen när W5500 väljs. Samma i DALHAL, failsafe-läget och recovery-updatern (1.3); loggen säger varför
  (`Ethernet: started (built-in: the W5500 has no link, the built-in has)`). Förut användes inbyggt Ethernet bara
  när W5500 inte svarade alls.
  - Testat på HW: kabel i W5500 -> W5500; kabel i inbyggt -> inbyggt i DALHAL och updatern (uppdatering över
    inbyggt Ethernet: 1,6 s, inga tappade segment). Ingen kabel alls: inte testat.
  - Bara vid boot, med flit: kabeln ut/in i samma uttag fungerar när som helst (tillbaka på 3-5 s: autonegotiation,
    DHCP igen), en kabel som flyttas till det andra uttaget används från nästa omstart. Ingen automatisk omstart
    (DALHAL styr saker) och inget byte medan den kör (QNEthernet är inte byggt för det); kanske med den egna
    W5500-drivern.
  - Utdragen SCK (användarens test): nätet går ner, firmwaren fortsätter köra (de begränsade väntorna).
- Filoperationer över WebSocket: `fs/mounts|list|get|put|delete|mkdir|rename` (`src/DALHAL/API/DALHAL_FsCommands.cpp`,
  [API.md](API.md#fs-files)), samma parametrar, texter och statuskoder som HTTP `/fs`. `get` svarar med ett binärt
  block (ny `dataType` `binary`) på högst 8192 byte; `put` tar binära klientmeddelanden `[1][data]`, vart och ett
  kvitteras, skrivs via `.tmp`. Binära meddelanden från klienten går genom kommandokön (`PendingRequest.binary`) i
  alla tre WebSocket-backends (Arduino, ESP-IDF, PC). Första steget mot serielänken: GUI:t och tilläggen behöver då
  bara den enda kommandokanalen.
  - GUI:t använder det för alla filer (`devFetch` i `main.js`: Files, Config, Scripts, Extensions, Transfer,
    tilläggsladdaren); `?fshttp` i URL:en gör att det använder HTTP igen. Rå flashläsning och format är kvar på HTTP
    (ESP-IDF).
  - Tillägg: `ctx.fs` (API 3: read, readBytes, write, list, mkdir, remove, rename); `fx` och `script` använder det.
  - HTTP `/fs` finns kvar för verktyg (`tools/dalhal_flash.py`) och kan stängas av: byggflaggan `DALHAL_FS_HTTP=0`,
    eller `"fs_http": false` i `Network`-posten i `/sys/cfg.json` (403). Inte i failsafe-läget, som inte läser
    `/sys/cfg.json`.
  - Testat: pc_sim (16 kommandokontroller, 14 GUI-kontroller i headless Chrome, alla flikar, 0 HTTP `/fs`-anrop) och
    Teensy 4.1 (300 KB: put 3,0 s, get 1,85 s; samma GUI-kontroller). Inte testat: ESP32/ESP-IDF-byggena,
    `"fs_http": false`, `DALHAL_FS_HTTP=0`.
- GUI-filerna flyttade från `src/DALHAL/API/WebSocket/FrontendFiles/www/` till `APIFrontendFiles/` i repo-roten
  (lätta att hitta), tilläggens källor från `extensions/<namn>/` till `APIFrontendFiles/ext/<namn>/`. Zip-filerna
  att installera ligger i `APIextensions/<namn>.zip` (var `extensions/`; `tools/pack_fs_zips.py`, som också tar bort
  en zip vars källmapp är borta, och `APIextensions/README.md` säger var källorna ligger). Den
  genererade `DALHAL_FrontendFiles.h` ligger kvar i `src/` (den är C++-källkod). `tools/gen_frontend.py` hoppar över
  `ext/`, så tilläggen byggs aldrig in (failsafe-sidan förblir ren), och ESP-IDF:s cmake-glob struntar också i den.
  pc_sim (live) serverar hela mappen, även `/ext/<namn>/...` direkt från disk; serielänkens brygga kan göra samma.
  Kontrollerat: den genererade headern har samma innehåll som förut, pc_sim serverar `/`, `/main.js`,
  `/ext/fx/main.js`; `fx.zip` och `script.zip` packade om (de hade fortfarande API 2-koden).
- PC-målet flyttade från `pc_simulation/` till `targets/pc/` (bredvid de andra målen): `CMakeLists.txt`,
  `main_pc.cpp`, `commandLoop.*`; dess LittleFS är `targets/pc/fs/` (`hal/`, `scripts/`, `tests/` = indatafilerna till
  testkommandona `expr`/`act`). Exe-filen byggs till `targets/pc/build/` och går själv till FS:et (nytt
  startargument `--fs=<dir>`, standard `targets/pc/fs` via `DALHAL_PC_FS_DIR` från CMake och `tools/pio_native.py`),
  så den startar varifrån som helst och simulatorns Files-flik visar inte längre bygget, exe-filen och gamla filer.
  Gamla filer (makefile, `test_mqtt.*.old`, kopior av cfg.json, en gammal `src/`-kopia, en `.o`, den incheckade
  `CMakeFiles/`) är ute ur repot, likaså `html/` och `attic/` (sparade utanför repot i `dalhalla-iot-attic/`).
  Kontrollerat: CMake-bygget, start från repo-roten, fs-testet över WebSocket (0 fel). `pio run -e pc_sim` inte byggt.
- Inramat serieläge (`src/DALHAL/API/DALHAL_SerialFramed.cpp`, [API.md](API.md#framed-serial-mode)), steg 2 av
  serielänken: efter textraden `system/serial/framed` bär serieporten WebSocket-protokollet, en SLIP-ram per
  meddelande (`T` text, `B` binärt, `P` ping, `X` avsluta; CRC-16/CCITT; en `END` före varje ram, så utskriven
  debugtext mellan ramarna förstör inget). Meddelandena går genom samma kommandokö som WebSocket-meddelandena
  (request-id:n, asynkrona svar, `fs/...` med uppladdning), de pushade meddelandena (`WebSocketAPI::Broadcast`) går
  också till serieklienten. Tillbaka till textrader med `X` eller efter 60 s utan ram. Även i failsafe-loopen (som
  inte hade några seriekommandon alls förut). `fs/put` tar `&chunk=M` (mindre delar för en länk med liten buffert).
  Teensy 4.x och de andra Arduino-kärnmålen utom ESP8266; ESP-IDF behöver en binär väg först (dess konsol byter
  radslut, utan UART-drivrutinen finns bara en FIFO på 128 byte).
  - Testat på Teensy 4.1 över USB: start, ping, `system/info` (med id:n), `fs/put` + `fs/get` + `fs/delete` (20 KB
    med 2 KB-delar; 300 KB med 4 KB-delar: put 52 KB/s, get 115 KB/s, lika), avsluta, textrader igen,
    tidsgränsen på 60 s. Inte testat: failsafe-läget. 4 KB mottagningsbuffert (RAM1, 176 KB kvar).
  - `DALHAL_SerialAPI.h` saknade `#pragma once` (inkluderas två gånger för första gången nu).
- Det inramade serieläget på ESP-IDF: `ConsoleSerial` (`ports/esp-idf/Arduino`) fick en binär väg på porten kommandot
  kom in på (UART-konsolen, eller USB-Serial/JTAG på C3/C6): dess drivrutin med 8 KB-buffertar medan läget är på
  (`uart_vfs_dev_use_driver` / `usb_serial_jtag_vfs_use_driver`, så printf och `ESP_LOG` från alla tasks går genom
  den med hela skrivningar), inga radslutsbyten; varje ram skrivs på en gång. Förut bytte ESP-IDF:s konsol `\n` mot
  `\r\n` på utgående och CR mot LF på inkommande, och utan drivrutinen tog UART:en bara emot i sin FIFO på 128 byte.
  `system/serial/framed/<baud>` byter en UART till den hastigheten medan läget är på (921600: cirka 90 KB/s i stället
  för 11). ESP-IDF:s failsafe-loop läser också serieporten nu. Testat på Teensyn igen (även med baud: besvarat,
  ignorerat av USB). ESP-IDF inte byggt (användaren bygger det).
- Seriebryggan `tools/dalhal_serial_bridge.py` ([API.md](API.md#the-serial-bridge-toolsdalhal_serial_bridgepy)),
  steg 3 av serielänken: webb-GUI:t på `http://127.0.0.1:8080/` med en enhet på en serieport, bara Python + pyserial
  (PlatformIO:s Python). HTTP för GUI-filerna (direkt från `APIFrontendFiles/`), en WebSocket `/ws` vars meddelanden
  går 1:1 i ramar, svaren routas till fliken som frågade (flera flikar). Startar det inramade läget själv, pingar,
  ansluter igen efter en omstart eller urkoppling, lägger till `chunk=4096` på `fs/put`, visar firmwarens
  debugtext. Tillägg: de lokala källorna i `APIFrontendFiles/ext/` (listade i `/ext/index.json`, som `ext-loader.js`
  nu lägger till enhetens mappar; en enhet svarar 404), annars enhetens filer.
  - Testat på Teensy 4.1 (COM21): kommandon från två WebSocket-klienter samtidigt (2 x 20, inget svar hos fel
    klient), 100 KB put 49 KB/s / get 105 KB/s, GUI:t i headless Edge (filkontrollerna, alla tilläggsflikar laddade
    från repot), `system/reset` (bryggan och sidan anslöt igen av sig själva), `X` vid avslut (textrader igen).
    Inte testat: en ESP32-UART med `--baud`.
  - `--device-ext`: bara tilläggen som är installerade på enheten. Fliken Extensions visar för varje tillägg var det
    hittades (`repo`, `device`, `device (off)`) och vilken kopia som används (`DalhalExt.sources()` i
    `ext-loader.js`), även de som bara finns i repot (utan enhetsknappar). Testat på Teensyn med tre testmappar
    (på båda, avstängd på enheten, bara på enheten) i båda lägena; borttagna efteråt.
  - En andra brygga på samma HTTP-port: Python sätter SO_REUSEADDR, vilket på Windows lät den lyssna bredvid den
    första utan fel. Avstängt; bryggan avslutar innan den öppnar serieporten.
  - Bryggan och `tools/serial_framed_test.py` öppnar porten med DTR och RTS av: pyserial slår på dem, och på
    ESP32/ESP8266-kort med USB-UART-krets styr de EN/IO0, så varje öppning (även återanslutningen) startade om
    kortet. Själva framed-läget startar aldrig om något (att lämna det slår bara av en flagga och lämnar på ESP-IDF
    tillbaka UART-drivrutinen). Teensy kontrollerad igen; esp32dev (användaren): startar inte längre om när
    bryggan kopplas ifrån.
- Formatering och rå säkerhetskopia av LittleFS som kommandon: `fs/format/confirm=<mac-suffix>`, `fs/rawinfo`,
  `fs/raw/offset=&len=` (`DALHAL_FsCommands.cpp`, [API.md](API.md#fs-files)). Förut bara HTTP `/fs?op=format|raw`
  på ESP-IDF, alltså inte via seriebryggan, och Arduino-ESP32 och Teensy hade ingetdera. Formatering: ESP32 (båda
  backends), Teensy 4, ESP8266, monteras igen efteråt, även när filsystemet inte gick att montera; inte i pc_sim.
  Rå: ESP32 (`esp_partition_read`) och Teensy 4 (den minnesmappade toppen av programflashen, som
  `LittleFS_Program`). System Info använder kommandona (knapparna på alla plattformar nu, kopian först som förut).
  Teensy: `LittleFS.format()` fungerar även när monteringen misslyckats. Bryggan väntar 30 s utan ram (förut 15)
  innan den räknar enheten som borta: en formatering kan blockera loopen i flera sekunder.
  - Testat på Teensy 4.1 via bryggan: `fs/rawinfo`, hela 2 MB-avbildningen med `fs/raw` (16 s, 128 KB/s, LittleFS-
    superblocket finns i den), efter slutet, `fs/format` med fel bekräftelse (403) och `fs=sd` (400). Själva
    formateringen: inte testad än (den raderar enhetens filer). Inte byggt: ESP32, ESP8266.
- GUI:ts långa jobb går att avbryta: `busyDialog` (flyttad från `files.js` till `modal.js`, gemensam) fick en
  valfri avbryt-knapp; jobbet kontrollerar den mellan sina steg. Rå kopia: avbryt (inget sparas). Formatering:
  kopian startar fortfarande först, knappen heter "skip the backup, format now" (MAC-siffrorna är beslutet), själva
  formateringen går inte att stoppa. Zip-nedladdning (Files, Extensions): avbryts direkt. Uppackning (Files),
  tilläggsinstallation och uppladdning av flera filer: avbryt frågar först, filen som skrivs blir klar, resten
  hoppas över, resultatet säger vad som blev ofullständigt.
  - Testat i pc_sim (headless Edge): avbryt-knappen med och utan fråga, `buildZip` som stannar efter aktuell fil,
    utan avbrott som förut. Inte testat: dialogerna för rå kopia / formatering / uppackning / installation på en
    enhet (Teensyn användes).
- Varje mål är nu ett eget PlatformIO-projekt i `targets/`, även de som förut byggdes från roten: `targets/pc`
  (pc_sim, pc_sim_debug), `targets/teensy` (teensy41), `targets/esp8266` (esp01_1m, esp01_1m_minimal, esp07,
  esp12e), bredvid esp-idf, recovery och teensy-recovery (`src_dir = ../../src`, `lib_dir = ../../lib`). Rotens
  `platformio.ini` har bara proxy-envar (`tools/pio_subproject.py`, som nu också skickar vidare `buildfs` /
  `uploadfs`), så alla envar finns fortfarande i en lista i IDE:n och varje måls binärer ligger i
  `targets/<projekt>/.pio/build/<env>/`. `pio debug` kan inte gå via en proxy-env: pc_sim debuggas med VS Code-
  konfigurationen `pc_sim: gdb` (gdb från MSYS2, bygger pc_sim_debug först). CMake-bygget av pc_sim tar ArduinoJson
  från `targets/pc/.pio/libdeps/pc_sim` (förut: en gammal env i rotprojektet). Kontrollerat: pc_sim, pc_sim_debug,
  CMake, teensy41 (samma storlekar som förut, QNEthernet-patcharna i den nya bibliotekskopian), en uppladdning till
  Teensyn över nätet via rot-env:en. ESP8266 inte byggt.
- FX_RP2040: färgernas byte-ordning per sträng (LED-typen), cfg `"colorOrder"`: ett namn för alla strängar
  (`"RGB"`) eller en lista från sträng 0 (`"GRB,RBG,RBG"`), GRB RGB RBG GBR BRG BGR. Två PT9823 visade fire-effekten
  i blått: de tar inte GRB. Ordningen hör till kopplingen, inte till effekten, så RP2040 lägger den där bitplanen
  byggs (`fx_bitplanes16`, ett tabellindex per sträng, inget extra pass) och alla effekter stannar i r, g, b.
  `SETTINGS` tar ordningarna efter `skip` (6 + k byte, k ≤ 16, svaret ekar dem); DALHAL skickar dem bara när någon
  inte är GRB, så äldre RP2040-firmware fungerar som förut. Statusen har `colorOrder` (begärd) och
  `applied.colorOrder`. `hal/write/string/<uid>#order/<colorOrder>` sätter den direkt (tills cfg laddas om).
  FX-fliken har "LED order" under enheten: en väljare för alla strängar och en per sträng, skickas direkt, "keep in
  cfg" sparar den som `colorOrder`; den varnar när RP2040 bekräftar en annan ordning (firmware utan ordningar). Nya
  exempel: colortest (vitt → rött → grönt → blått → vitt …, så en fel ordning syns direkt) och rgbtest (r, g, b som
  params). Testat: RP2040-hosttestet (blandade ordningar mot en referens, ren röd RBG/GRB), RP2040-bygget, pc_sim
  (lista, ett namn, ogiltigt namn, 17 namn; statusen och ekot från den simulerade RP2040), FX-fliken i headless Edge
  (en sträng, alla strängar, keep in cfg), båda exemplen i JS-VM:en, teensy41 byggt. Inte testat på LED:arna än.
- FX_RP2040: bit-timingen, cfg `"timing": "ws2812" | "apa106"`. Med rätt ordning (RGB) visade PT9823 fortfarande
  fire och spiral fel och flimrande: RP2040-VM:en ger samma bitar som previewn (`tools/fxtest`, alla 7 exempel
  bitexakta), men APA106 / PT9823 vill ha en 1-bit hög i 1,36 µs och fick WS2812:s 0,75 µs. RP2040 har nu två
  PIO-program (`ws28xx_16ch`, `ws28xx_16ch_apa106` på 10 MHz: 0,4 / 1,4 µs), båda laddade vid start, och byter vid
  latchen när utgången står still; en timing för alla 16 strängar (en state machine). `SETTINGS` flags bit 2 (äldre
  RP2040-firmware svarar 0, statusen varnar då). `#timing/<namn>` sätter den direkt; FX-fliken har den bredvid
  LED-ordningen ("LED type"), "keep in cfg" sparar båda. Fliken läser statusen 0,4 s efter en ändring, så ingen
  varning syns innan RP2040 svarat. Testat: RP2040 byggd (28 av 32 PIO-instruktioner), pc_sim (cfg apa106 med
  versaler, ekot, ogiltigt namn fälls av cfg-kontrollen), FX-fliken i headless Edge, teensy41 byggt. Inte testat på
  LED:arna än.
- FX_RP2040: RP2040:s utgång kan kontrolleras för glitchar från firmwaren. Rainbow med rotate 37 / speed 59
  glitchar ibland på de riktiga slingorna: PIO:n som får slut på data mitt i en frame (LED:arna latchar där) eller
  hårdvaran (överhörning / ground bounce i 74AHCT245, 16 flanker samtidigt). RP2040 räknar frames där
  state machinen stannade innan DMA:n var klar (`FDEBUG.TXSTALL`, nollställd när DMA:n fyllt FIFO:n) och skickar
  `pioStalls` / `framesOut` sist i `STATUS` (äldre DALHAL ignorerar dem, DALHAL läser dem när de finns); statusen
  och FX-fliken visar dem, `#statsreset` nollställer. Mer marginal också: TX-FIFO:n ihopslagen till 8 ord (~22 µs)
  och DMA:n först på bussen. Testat: RP2040 byggd, pc_sim (den simulerade RP2040 skickar dem), teensy41 byggt. Inte
  testat på RP2040 än.
- Web Serial: hela API:t över en serieport direkt från webbläsaren, ingen brygga (steg 4 i serieplanen). Öppna
  `APIFrontendFiles/index.html` från disk i Chrome/Edge (eller `?serial` på localhost, t.ex. pc_sim). Ny
  `serial-link.js`: handskakning till framed mode (`X`, `system/serial/framed[/baud]`, ping), SLIP + CRC-16 som
  firmwaren, en `SerialSocket` med WebSocketens gränssnitt (så main.js och alla flikar är oförändrade: T-ram =
  textmeddelande, B = binärt), ping 3 s / borta efter 30 s / återanslutning varannan sekund, `&chunk=4096` för
  `fs/put`, DTR/RTS av (RTS först, ESP-kort startar inte om). Statusraden: `🔌 serial port…` (frågas en gång, sedan
  samma port via USB-id:n), framed-hastigheten (230400 … 921600 för en UART) och `⏏ disconnect` (`X`, porten blir
  fri). Firmwaretext mellan ramar hamnar i loggen. Tillägg: bara enhetens, lästa via `fs/get` som `blob:`-URL:er (en
  sida från disk kan inte fetcha); ny `ctx.fetch(file)` för ett tilläggs filer (FX-flikens exempel använder den).
  Testat: JS-ramarna mot bryggans Python (300 slumpade ramar inkl. C0/DB-byte, bitexakt åt båda hållen), GUI:t från
  `file://` i headless Edge med en mock av `navigator.serial` vars "enhet" talar framed-protokollet mot pc_sim:
  anslutning, enhetslista, en fil på 10000 byte put/get bitexakt, de tre tilläggen laddade från enheten, FX-fliken
  (CSS/skript som blob, ett exempel via `ctx.fetch`), Extensions-fliken, firmwaretext i loggen, 921600, disconnect
  (`X`) och välj igen, 0 trasiga ramar; teensy41 byggt (36 inbäddade filer). Inte testat mot en riktig port än.
- WiFi-knappen (uppe till höger) är gråad med en förklaring på enheter utan WiFi (Teensy, eller en build
  utan `DALHAL_HAS_WIFI`): GUI:t letar efter kommandogruppen `wifi` i hjälpträdet det får vid anslutning, ett
  klick visar förklaringen i stället för WiFi-dialogen. Testat: pc_sim (utan WiFi) i headless Edge.

### Rättat

- Uppladdningsvakten (`tools/dalhal_target_check.py`, före en OTA-uppladdning) förstod inte WebSocketens request-id:n:
  id-byten i de binära ramarna togs som data, så svaret gick aldrig att tolka och varje kontroll slutade med "did not
  answer system/info (timed out)", bara en varning, så en uppladdning till fel enhet stoppades inte. Id-byten tas
  nu bort (0,1 s, en fel env vägras igen).
- Teensy `system/info` har `mac` (Ethernet-MAC:en från säkringarna): den rekursiva raderingen i Files-fliken och
  bekräftelsen för SD-format behöver dess sista 6 siffror och kunde inte fungera på Teensy förut.
- Teensy-porten av webbservern (`ports/teensy/ESPAsyncWebServer`): en WebSocket stängdes efter en stund under en lång
  överföring ("ingen data på 90 s" fast data kom). `poll()` läste tiden innan `readWs()` satte `lastRx`, så
  `now - lastRx` slog runt till ett jättetal. Tiden läses nu efteråt.

## 2026-12-28

### Tillagt

- W5500 på Teensy 4.x: QNEthernets W5500-drivrutin patchas (`tools/pio_teensy.py`, som patchen för TCP-flödeskontroll):
  - INT som i ESP-IDF-drivrutinen: pinnen sätts när programmet kör (`irq` i posten, annars pollad),
    avbrottsrutinen gör ingen SPI och säger bara "mottaget"; chipet läses bara då, medan ramar ligger i bufferten,
    eller var 100:e ms. Som levererad gjorde avbrottsrutinen SPI (så alla pinnavbrott maskerades under varje
    SPI-transaktion), en sändning väntade på avbrottet inne i en transaktion (tätt efterföljande ramar kunde låsa
    sig), SIMR sattes aldrig och flaggan "mottaget" lästes aldrig: INT gav ingen vinst, bara risken.
  - Varje väntan på chipet (sändning klar, TX-utrymme, socketkommando) är begränsad till 20 ms: ett chip som slutar
    svara kastar ramen och loggar `W5500: ERROR: no answer` en gång, i stället för att låsa firmware.
  - Testat på HW (användarens W5500 på 4.1), pollad och med INT på pinne 14: DHCP, ping (även 1400 byte), HTTP
    (50 förfrågningar i rad, 6 samtidigt), WebSocket. Med INT ligger pingtiden på 0-3 ms, så chipet läses på
    avbrottet och inte på reservläsningen var 100:e ms.
- Teensy-recovery-updatern (1.1) kör också över en W5500 (`targets/teensy-recovery/README.md`):
  - Den har båda DALHAL:s Ethernet-drivrutiner och W5500-patcharna (nu i `tools/qn_patches.py`, delad av båda
    byggena; updatern tar inte patchen för TCP-flödeskontroll).
  - Den läser inte `/sys/cfg.json`: DALHAL kopierar Ethernet-hårdvaran (W5500 `cs`, `rst`, SPI-pinnar) vid varje
    uppstart till EEPROM-emuleringen (`shared/tb_netcfg.h`, sista 16 byten, skrivs bara när den ändrats), som
    NVS-kopian för ESP32-updatern. Ingen post: automatiskt.
  - LED 13 är släckt när den är SCK för W5500. `/info` visar `eth` (`built-in` eller `W5500`).
  - Svaret på en uppladdning visar också TCP/IP-checksummefel och länkfel.
  - Updatern pollar W5500 även när DALHAL använder INT: med INT tappade den första TCP-fönstret i en uppladdning
    (sändaren gav upp efter 7 KB). Undersökt på HW (lwIP-tillstånd, segmentlogg, SPI på 12 MHz): våra ACK nådde
    inte sändaren och ett köat segment skrevs över; orsaken är inte hittad. DALHAL:s egen mottagning med INT
    fungerar (uppladdningen av updatern på 180 KB, HTTP).
  - Testat på HW (användarens W5500 på 4.1, kabeln i W5500): uppdatering över nätet via updatern, 2,4-3,2 s, 2-10
    av ~1590 segment omsända; den nya DALHAL bekräftar sig.
- Hårdvaruwatchdog på Teensy 4.x (WDOG1, `targets/teensy-recovery/shared/tb_wdog.h`): `Platform::WatchdogStart`/
  `WatchdogFeed` (gör inget på ESP32/ESP8266/PC). DALHAL startar den först i `setup()` med 16 s (`DALHAL_WATCHDOG_S`,
  0 = av) och matar den varje loop, i väntan på nätverksstarten, när SD-kortet formateras (varje progress-utskrift)
  och i flash-raderingen i image-skrivaren. När den väl är startad kan den inte stoppas förrän nästa reset.
  Ett häng resetar kretsen; DALHAL startar då i failsafe-läge (en watchdog-reset räknas som krasch, som på ESP32).
  Recovery-updatern (1.2) startar samma watchdog och matar den i sin loop och i HTTP-läsloopen.
  - Testat på HW: normal drift (inga falska resets), uppdatering över nätet via updater 1.2, och ett tillfälligt
    häng i `loop()` (borttaget): reset efter timeouten, sedan failsafe-läge.
  - Failsafe-läget matar watchdogen i sin egen loop (första testet gav en reset var 16:e s där).
- Failsafe-läget på Teensy använder W5500: det läser inte `/sys/cfg.json`, så det tar Ethernet-hårdvaran från kopian
  DALHAL sparar åt recovery-updatern (`shared/tb_netcfg.h`), W5500 pollad. Förut startade det bara inbyggt Ethernet
  och en enhet med kabeln i en W5500 gick inte att nå. Testat på HW: häng -> watchdog-reset -> failsafe med
  `Ethernet: started (W5500, polled)`, HTTP + ping, uppdatering via failsafe -> updater.
- WebSocket-kommandot `system/EnterRecoveryMode` ("absolut failsafe"-kommandot, hanteras i mottagnings-callbacken
  före kommandokön) fungerar på Teensy: det låg inom `#if defined(DALHAL_SYSTEM_H_)` och System.h inkluderades bara
  för ESP, så på Teensy gick kommandot till kön (`UnsupportedCommand`). Nu anropas `Platform::Abort` direkt, som i
  ESP-IDF-backenden. pc_sim bygger inte den filen (egen WebSocket-server).
- Teensy: `/reset` ur failsafe-läget startade failsafe igen. CrashReport (RAM) och `SRC_GPR5` överlever en mjuk
  omstart, så varje omstart såg ut som en ny krasch. `Platform` avgör nu en krasch-reset en gång och konsumerar
  CrashReport (skrivs ut på Serial, vilket nollställer den). Testat på HW: kommando -> failsafe (W5500) ->
  `/reset` -> normalläge.

## 2026-12-27

### Tillagt

- mDNS-tjänster (DNS-SD): `_dalhal._tcp` port 80 med TXT `id` (enhetens UID), `mcu`, `ver`, `env`, `ws`
  (WebSocket-sökväg), för en server eller HA-extension som söker DALHAL-enheter, och `_http._tcp` nu med TXT `path=/`.
  Nytt fält `services` (standard true) i `/sys/cfg.json`-posten Network: false = bara `<hostname>.local`. ESP-IDF
  (mdns-komponenten), Arduino ESP32 (ESPmDNS), Teensy (QNEthernet, 2 av dess 3 tjänsteplatser). Testat på Teensy
  4.1: båda tjänsterna svarar med sina TXT, med `"services": false` svarar bara namnet.
- Teensy 4.1-recovery (`targets/teensy-recovery`, se dess README), som ESP32:s recovery-updater:
  - En permanent boot-väljare på 0x60000000 startar antingen updatern (0x60010000) eller DALHAL (nu länkad på
    0x60090000).
  - En nätverksuppdatering går app → updater: DALHAL:s `POST /update` svarar 503 och startar om i updatern,
    updatern skriver den nya firmwaren, och kortet startar om som ett försök.
  - Den nya firmwaren bekräftar sig när nätverket är uppe. Efter 3 starter utan bekräftelse tar updatern över.
  - DALHAL kan uppdatera updatern med `POST /update?target=recovery`.
  - Boot-tillståndet ligger i ett block i OCRAM: SNVS LPGPR-registren behåller inte sina skrivningar på 4.1.
  - `teensy41`-env skriver nu `firmware_full.hex` (boot-väljare + updater + app) för USB-uppladdning.
  - `tools/teensy_http_upload.py` gör hela nätverksuppdateringen.
  - Detta ersätter den FlasherX-liknande OTA:n (RAM-kopiering över den körande firmwaren, ingen väg tillbaka).
  - Uppladdningshastighet: 760 KB HEX på ca 1,3 s, med image-området raderat i förväg och ett TCP-fönster på
    4 segment. QNEthernets mottagningsring har 5 ramar; ett större fönster tappade ramar under flashskrivning,
    vilket tog 8-24 s.
  - Testat på HW:
    - USB-installation
    - app → updater → app med bekräftelse
    - rollback (TRIAL över gränsen → FAILED → updater)
    - `/boot`
    - updatern skriven av DALHAL
  - Ett kort med den gamla layouten behöver en USB-uppladdning en gång.
- System Info-fliken och `system/info`:
  - Teensy visar nu sitt app-område, layouten och recovery-updatern (version + byggdatum, läst ur updaterns
    flashområde), och får knappen "start the updater".
  - En ny panel "System time" visar lokal tid, starttid och epoch, eller "not set" före NTP.
  - Nytt kommando `system/runtime` returnerar bara uptime, heap och tid. Auto refresh läser bara det, är avstängd
    som standard, och läser allt igen när enheten har startat om. ↻ refresh läser fortfarande allt.
  - Updatern fick en versionstext (`TB_UPDATER_DESC`). En äldre updater visas som "installed".
  - Testat på Teensy 4.1 (båda kommandona via WebSocket). Själva fliken är inte testad i en webbläsare.
- SD-kort på Teensy 4:
  - Det inbyggda facket på 4.1 (SDIO 4-bit) hittas vid uppstart som ESP32:s SDMMC-fack. Ett kort på SPI kan anges
    med `/sys/cfg.json`-posterna `SPI` (SPI/SPI1/SPI2, pinnarna kontrolleras mot bussen) och `SD_SPI`.
  - Det monteras som `/sd`: Files-fliken, `/fs?fs=sd`, och `StartTimes.log` när nätverket kommer upp.
  - LittleFS-shimmen (`ports/teensy/LittleFS`) är nu en generell `DalhalFS` över vilken Teensyduino-FS som helst,
    så kortet använder samma API.
  - Ny `Drivers::SPI_Bus` för Teensy.
  - SD/SdFat-biblioteken länkas till flash, inte RAM1.
  - Testat på 4.1 utan kort: "no card in the built-in slot", oförändrad uppstartstid. Användaren testade med kort
    (128 MB, monterat som "sdio 4-bit").
- SD-kort under drift (ESP32 ESP-IDF, Teensy 4; Arduino ESP32 bara mount/unmount):
  - Nya kommandon `system/sd/info`, `system/sd/mount`, `system/sd/unmount` och `system/sd/format/<id>`.
  - Id:t är tillverkare och serienummer ur kortets CID. Webbgränssnittet hämtar det först, visar det i
    bekräftelsen och skickar med det vid formatering, så att bara det kort som visades formateras.
  - Teensy formaterar även ett kort som svarar men saknar filsystem. ESP-IDF formaterar bara ett monterat kort
    (`esp_vfs_fat_sdcard_format`).
  - System Info-fliken: en ny panel "SD card" med status och knapparna mount/unmount/format; `system/info` har ett
    `sd`-objekt.
  - Posterna `SD_SDMMC` / `SD_SPI` visar aktuell status.
  - Ett no-name-kort kan ha tom CID (testkortet på 128 MB: tillverkare 0, serienummer 0, id `00-00000000`).
    Bekräftelsen fungerar ändå, men kan inte skilja två sådana kort åt.
  - På HW: info, unmount och format fungerar (kortet på 128 MB formaterades, ett nytt filsystem monterades vid
    nästa uppstart).
  - Fel som hittades på HW:
    - Efter `SdFs::end()` räknades kortet fortfarande som närvarande: ett avmonterat kort har nu inget id och kan
      inte formateras (som dokumenterat).
    - Mount direkt efter formateringen gjorde en andra kortinit, som det här gamla kortet (SD v1, 2006, no-name)
      inte klarade; kortet svarade sedan inte förrän efter en omstart. `SD.format` startar redan om volymen, så den
      används nu som den är. Teensys SdFat-källkod nämner samma sorts problem med v1-kort på 4.1.
    - Ett misslyckat mount loggar SdFats felkod (vilket kommando som misslyckades).
    - Svaret på mount/format skickas alltid: ett felresultat slängde texten och lämnade bara "ExecutionFailed".
  - Testat av användaren efter rättningarna: format och mount efteråt fungerar från System Info-fliken.
- W5500-Ethernet på Teensy 4.x (för en Teensy 4.0, eller en 4.1 utan PHY-kretsen):
  - Båda QNEthernet-drivrutinerna finns i firmware och en väljs när den körs (`ports/teensy/QNEthernetDriver`, en
    extern drivrutin för QNEthernet: bibliotekets drivrutiner kompileras under egna namespaces och
    `DalhalQnDriver.cpp` skickar drivrutinsanropen vidare till den valda).
  - Val: med en `W5500`-post i `/sys/cfg.json` W5500 (`cs`, `rst`, bara SPI-buss 0, eftersom QNEthernet-drivrutinen
    använder `SPI`); utan den (även failsafe) den inbyggda Ethernet när dess PHY svarar, annars en W5500 på CS 10.
  - Uppstartsloggen säger vilken som startade (`Ethernet: started (built-in), DHCP`) eller att ingen svarar.
  - En konfigurerad W5500 som inte svarar på en 4.1 med PHY: den inbyggda Ethernet startar i stället (loggas), så
    en felaktig W5500-post tar inte kortet från nätet.
  - lwIP-checksummor per netif (`LWIP_CHECKSUM_CTRL_PER_NETIF`): den inbyggda MAC:en lägger in och kontrollerar
    dem i hårdvara (dess TX-descriptorer ber alltid om det), W5500 behöver dem från lwIP.
  - Hittat på HW: när lwIP gjorde checksummorna skickade den inbyggda MAC:en felaktiga ramar och fick ingen
    DHCP-adress. Och QNEthernet-objekten byggdes inte om när den externa drivrutinsheadern ändrades
    (include-katalogen låg i CCFLAGS, som SCons inte söker igenom); den ligger nu i CPPPATH.
  - Testat på 4.1 (inbyggd PHY): DHCP, HTTP, WebSocket, nätverksuppdatering (1,7 s, inga tapp). Testat av användaren
    med en W5500-modul på 4.1 (SPI-buss 0, CS 10, pollad, modulen matad från VIN via sin egen 1117): fungerar. Recovery-updatern har fortfarande bara den inbyggda Ethernet.

## 2026-12-26

### Tillagt

- Webbgränssnittet, Pinout-fönstret: ritade kort för Teensy 4.1 och Teensy 4.0 (PJRC:s pinkort: USB upptill, båda
  stiftlisterna, padsen på undersidan: 24-39 på 4.0, PSRAM/flash-padsen 48-54 på 4.1), väljs efter bygg-env
  (`teensy41` / `teensy40`). Ett kort kan namnge sina pinnar (`pinPrefix`, "pin 13" i stället för "GPIO13") och
  använda en annan funktionstabell än chipnamnet (`funcs`).
- `pinfuncs.js`: tabellerna för "all functions" `teensy40` / `teensy41` (nyckel = hal/meta/gpio `variant`): i.MX-paden,
  A0-A17 med ADC-kanal, Serial1-8, SPI/SPI1/SPI2, Wire/Wire1/Wire2, CAN1-3, I2S1/I2S2, S/PDIF, MQS (med de
  alternativa pinnarna) och FlexPWM/QuadTimer-enheten för varje pinne. Genereras av nya `tools/gen_pinfuncs_teensy.py`
  från Teensyduino-källorna (core_pins.h, pwm.c, analog.c, HardwareSerial, SPI, Wire, FlexCAN_T4, Audio);
  `tools/gen_pinfuncs.py` tar med den, så en ny körning behåller Teensy-tabellerna (kontrollerat: utdata identisk).
  Nya funktionsfärger: I2C, CAN, ljud, PWM/timer, i.MX-pad, PSRAM/flash-pads.

## 2026-12-25

### Tillagt

- Teensy 4.1-port, första stegen (`env:teensy41`: Teensyduino-kärnan, `DALHAL_PLATFORM_TEENSY4`): GPIO-listan för
  4.1 (ingen GPIO-matris: I2C/UART/SPI bara på sina pinnar, PWM, A0-A17), fallbacks i `#if`-kedjorna som bara kände
  till ESP32/ESP8266/PC (loggerbuffert, GPIO-managerns meddelanden, CommandExecutors kölås), UART-port 1-8
  (Serial1-8, port 0 = USB-konsolen), I2C Wire/Wire1/Wire2, WiFiConnectionManager bara där det finns WiFi, och den
  inbyggda Ethernet som `System/Network/Links/EthNativeLink` med QNEthernet (lwIP, ingen socketgräns;
  `Network::TcpClient` = dess EthernetClient, DHCP). Nytt `ports/teensy` (läggs till av `tools/pio_teensy.py`):
  LittleFS så som DALHAL använder det (ett globalt `LittleFS` med `open(path, "r"/"w"/"a")` på `LittleFS_Program`,
  2 MB), en Ticker som pollas från huvudloopen (inget RTOS, inga interrupt), HTTPClient på QNEthernet (som
  `ports/esp-idf/HTTPClient`). HA-entiteterna inkluderar `Network.h` i stället för `WiFiClient.h`. Allt kompilerar
  utom det som medvetet väntar: webbservern och WebSocket (ESPAsyncWebServer) och App-ingången (ArduinoOTA).
  Obs: en trasig plattform i `~/.platformio/platforms` (här `raspberrypi` utan `platform.py`) får PlatformIO att
  stoppa med UnknownPlatform när biblioteksberoenden löses upp (WS2812FX, Adafruit GFX) och i boardlistan; att ta
  bort den löste det. pc_sim bygger; inte på HW.
- Teensy 4.1 webbserver och OTA, firmwaren bygger och länkar nu: `ports/teensy/ESPAsyncWebServer` är den del av
  ESPAsyncWebServer som DALHAL använder, på QNEthernet, pollad från huvudloopen (inte async; HTTP/1.1 en request per
  anslutning, query-parametrar, body till body-handlern i delar, WebSocket med fragment, ping/pong/close, en ping var
  30:e s och en död klient släpps efter 90 s), så HttpServer, FS_Http (Files-fliken), System (failsafe, /reset) och
  WebSocket-API:t kompilerar oförändrade. `ports/teensy/ArduinoOTA`: OTA över HTTP, `curl --data-binary
  @.pio/build/teensy41/firmware.hex http://<ip>/update`; HEX-filen tolkas medan den kommer och skrivs till ledig
  flash ovanför den körande firmwaren, kontrolleras (checksummor, slutpost, FCFB + IVT för en Teensy 4-image, id:t
  `DALHAL-OTA-T4`), kopieras sedan över den gamla imagen från RAM med interrupt avstängda och startar om (som
  FlasherX; strömavbrott under de få sekunderna kopiering kräver programknappen + USB). `ArduinoOTA.handle()` pollar
  även webbservern och Ticker. Dessutom: `Platform` för Teensy (omstart, CrashReport/resetorsak, heap,
  flashstorlek), FS_Json/mimetable/System för Teensy, `src/App/Main_Teensy.cpp` (setup/loop),
  `MEMP_NUM_TCP_PCB=16`, och ett länkskript som `tools/pio_teensy.py` gör som kör src/-kod och konstanter från flash
  (Teensyduino lägger all kod i ITCM: mer än RAM1); RAM1 har nu 218 KB ledigt för stacken. pc_sim bygger; inte på HW.
- Teensy NTP (`Support/NTP.cpp`): en liten SNTP-klient på QNEthernet UDP ställer i.MX RT:ns RTC (`time()` läser
  den, med knappcell på VBAT går den även när kortet är avstängt). Pollas en gång per sekund av en Ticker, blockerar
  aldrig; de två servrarna och `refreshtimesec` från NTP-posten i `/sys/cfg.json` som på ESP. Bygger; inte på HW.
- Teensy: `PLATFORM_ISR_ATTR` (IRAM_ATTR på ESP) är `FASTRUN` (ITCM), eftersom src/-kod körs från flash; bygget
  skriver `.pio/build/teensy41/firmware.map` (vad som ligger i ITCM / flash).
- Teensy `Platform::FastGpio` (var en no-op): flankavbrott via Teensyduinos `attachInterrupt` med en
  ITCM-trampolin per pinne (kärnan skickar inget argument), `IsrWrite` som en enda DR_SET/DR_CLEAR-skrivning,
  `IsrDisable`/`IsrEnable` på GPIO IMR (väntande flank rensas först). Ändlägena i Actuator och LatchingRelay fungerar
  nu på Teensy (hela ISR-vägen i ITCM). Bygger; inte på HW.
- Teensy-uppladdning över nätverket: `pio run -e teensy41 -t upload --upload-port <ip>` (eller `upload_port` i
  platformio.ini) POSTar firmware.hex till `/update` med nya `tools/teensy_http_upload.py` (standardbiblioteket,
  förlopp, enhetens svar, väntar tills den svarar igen); utan IP/värdnamn den vanliga USB-uppladdningen.
  Testat mot en lokal testserver; inte på HW.
- Teensy-rättningar efter första körningen på HW: LittleFS skapar saknade föräldramappar när en fil öppnas för
  skrivning, som på ESP (en första cfg på ett tomt filsystem misslyckades: ingen `/hal`); webbservern läser en body
  så länge data finns (upp till ~20 ms per loopvarv, var 1 KB per varv: uppladdning över nätverket var mycket
  långsam); OTA-bufferten raderas i 64 KB-block där det går. Bygger; snabbheten är inte mätt på HW än.
- Teensy-uppladdning över nätverket tog fortfarande ~2 min på HW: lwIP:s mottagningsfönster är bara ~4 segment och
  läsloopen slutade när bufferten var tom för ett ögonblick, så ett fönster per huvudloopvarv kom igenom. Body-loopen
  väntar nu kort på nästa segment (~30 ms per varv), och `/update` läser hela firmwaren i ett svep
  (`AsyncWebServer::setExclusiveBody`, bara Teensy). OTA-svaret och `tools/teensy_http_upload.py` visar mottagnings-,
  flash- och omstartstider. Bygger; inte mätt på HW än.
- Nästa mätning på HW (72 s mottagning, 0,9 s flash) pekade på TCP: QNEthernet kör lwIP:s timers bara var 125:e ms
  och timern för fördröjd ACK var 250 ms, så en avsändare med Nagle (Python på Windows) väntade på en timer för
  varje kvarhållet halvt segment. Nu: `TCP_TMR_INTERVAL=50`, `sys_check_timeouts()` varje webbservervarv och i
  body-loopen, och uppladdningsskriptet använder TCP_NODELAY med 64 KB-skrivningar. Bygger; inte mätt på HW än.
- Sedan 45 s. Nästa orsak hittad i QNEthernet: dess klientbuffert är exakt ett TCP-fönster och fönstret öppnas igen
  när data kopieras in (inte när den läses), så en full buffert nekar ett segment och lwIP kastar de följande tills
  dess (avsändaren sänder om). Nu `TCP_WND=(8*TCP_MSS)` och body-loopen flyttar paket ur mottagningsringen (5 platser)
  efter varje läsning; `LWIP_STATS=1` och OTA-svaret visar TCP-segment in / kastade / ut och länkförluster under
  uppladdningen. Bygger; inte mätt på HW än.
- Sedan 19,6 s med 354 av 1839 segment kastade: bekräftat. `tools/pio_teensy.py` lappar nu QNEthernet (märkt
  "DALHAL patch", idempotent, även vid färsk installation via en build middleware, en varning om biblioteket ändrats):
  `altcp_recved` flyttas från recv-callbacken till `EthernetClient::read()`, så TCP-fönstret är det som verkligen är
  ledigt och avsändaren saktar in i stället för att segment kastas. Bygger; inte mätt på HW än.
  Mätt på HW: HEX-filen på 2 MB tas emot på 1,3 s (varav 1,0 s flash), 0 kastade segment (var 2 min från början).

- Teensy 4.1, enheter: `ADC` (12 bitar, 0..4095 som på ESP32), `PWM_SERVO` (Teensy-backend för `Platform::Pwm`:
  `analogWriteFrequency` per pinne, upplösningen sparas per pinne och sätts före varje skrivning), `FX_RP2040` och
  `SWD_BRIDGE` (Teensy-backend för SWD-drivern: snabba GPIO set/clear/input-register, SWDIO-riktning via GDIR,
  väntan på DWT-cykelräknaren). `UART_Port` på Teensy ger portarna mer buffert när en enhet ber om det
  (`addMemoryForRead/Write`, kärnan har 64 byte rx), behövs för FX-länken på 2 Mbaud.
  Testat på HW (inga kringkretsar anslutna): alla skapas, ADC läser, servo skriv/läs och gränskontroll, SWD-probe
  svarar "no answer" utan att hänga, FX_RP2040 öppnar UART1 och räknar timeouts; WS2812, DHT, 1-Wire-buss, I2C med
  en PCF8574x, BUTTON och DPOUT skapas och svarar som väntat utan hårdvara (DataNotReady / ExecutionFailed).
  Inte på Teensy än: `UART_BRIDGE` (esp_http_server), `REGO600_PANEL` (I2C-slav), `SPI`.
- Teensy 4.1: DHCP-värdnamn `dalhal-xxxxxx` (sista 3 MAC-byten), enhets-UID från MAC-adressen (var FFFFFFFFFFFF).
- Värdnamn och mDNS på alla targets (`Network::Hostname`, `src/System/Network/Hostname.cpp`, `Mdns.cpp`): länkarna
  skickar `dalhal-<sista 6 hex-siffrorna i MAC>` via DHCP (ESP: WiFi och W5500, båda backends; hittills hade
  ESP-korten standardnamnet, "espressif" på ESP-IDF), mDNS svarar på `<värdnamn>.local` och annonserar webbservern
  (`_http._tcp`, port 80). ESP-IDF: komponenten `espressif/mdns` (nytt beroende i
  `targets/esp-idf/components/dalhal/idf_component.yml`, laddas ner vid första bygget). Systemposten `Network`
  (`System/Sys_Network`) sätter `hostname` och `mdns` (på som standard); alla nätverksinställningar hamnar där.
  Testat på Teensy: `dalhal-1cae0c.local` (ping + webbsida), `"hostname": "Teensytest"` -> `teensytest.local`,
  ett felaktigt namn loggas och standardnamnet används, `"mdns": false`. ESP-byggena inte testade på HW än.
- Systemposten `Heartbeat` (`System/Sys_Heartbeat`): varje kort behåller sin heartbeat-pinne, posten byter pinne,
  nivå och tider (pinnen låses då som systempinne) eller stänger av (`"enabled": false`, pinnen är fri). Utan
  posten ger kortets pinne vika för en enhet i `/hal/cfg.json` som använder den (förut styrdes den ändå).
  Systemkonfigen (`/sys/cfg.json`, `system/syscfg`, `hal/meta/reg/syscfgschema`) finns nu även på Teensy, med
  `Heartbeat` som enda post där. Testat på Teensy: ingen post (cfg med DOUT på pinne 13, standardpinnen, laddas),
  post på pinne 2 (blinkar, låst, en DOUT på 2 i cfg nekas med Heartbeat som ägare), `"enabled": false` (av).

### Ändrat

- Config- och Scripts-fliken: det som finns i editorerna gäller först. Config-fliken kontrollerar de aktiva
  skripten med den osparade texten i skriptet som är öppet i Scripts-fliken, och spara/apply sparar då det skriptet
  också (frågar först); Scripts-fliken tar sina enheter från konfigen i Config-fliken (osparade ändringar
  inräknade) och sparar ett aktivt skript som använder en enhet som bara finns där (t.ex. omdöpt) efter den lokala
  kontrollen, enheten kontrollerar det när konfigen appliceras. En enhet kan nu döpas om i båda editorerna utan att
  skriptet först måste kommenteras bort. Testat i pc_sim (båda ordningarna: konfig först, skript först).
- Posterna i /sys/cfg.json är uppdelade som enheterna i /hal/cfg.json: en mapp per post (`Sys_SPI`, `Sys_I2C`,
  `Sys_NTP`, `Sys_SD` med sin bas och de två SD-typerna, `Sys_W5500`, `Sys_BootDisplay` med boot display-API:t)
  med `.h`, `.cpp` och `_JSON_Schema.h/.cpp`, registret i `System/_Registry/`; den sammanslagna
  `DALHAL_SystemDevices.h` är borta. Extraktorerna läser bara konfigen, posterna öppnar själva sin buss/sitt
  kort/sin länk. Samma beteende; bygger i pc_sim, ESP32-byggena inte än.

### Rättat

- `mime::getContentType` returnerade texten `"kDefault"` i stället för `application/octet-stream` när inget
  matchade (i praktiken matchar den tomma sista tabellraden först, så det syntes aldrig).

- Teensy: heartbeat-LED:n låg på pinne 2 (standard för okända kort), nu kortets LED på pinne 13.
- Teensy: loggposter skickades till varje WebSocket-klient en och en (PC-grenen) och inte till serieporten; nu som
  på ESP32. Konfigens JSON-buffert 2x filstorleken som på ESP32 (var 1,5x), svarsströmmens buffert 1024 byte
  (var 256), `hal/config/reload/<fil>` använder `/hal/...` med inledande snedstreck.
- `BUTTON` utan `on_press` loggade "new UIDPath - input uidStr invalid" (ett saknat valfritt strängfält ger en
  tom sträng, inte nullptr). Alla plattformar.
- `PWM_SERVO`: kvoten begränsades bara på ESP8266/ESP32 (`constrain`), nu på alla plattformar.

---

## 2026-12-23

### Tillagt

- FX_RP2040-inställningarna för kopplingen `skip` och `reverse` (cfg): de första LED:erna på varje slinga hålls
  släckta (t.ex. den del som ligger på marken från en kontroller vid stångens fot) och slingor matade från marken;
  effektens i = 0 är fortfarande toppen, så effekterna behöver inte ändras. RP2040 gör omräkningen i bitrotationen
  (`fx_bitplanes16`, effekten renderar n = LED per slinga − skip); `SETTINGS` får en valfri `skip u16` och flags
  bit 1, formen med 4 byte används när de inte behövs (äldre RP2040-firmware). Status: `skip`, `reverse`, `leds`,
  tillämpade värden; FX-fliken förhandsvisar med `leds`. Host-test (pico-repot) och pc_sim testat (även efter
  omstart av RP2040); inte på HW än.

---

## 2026-12-22

### Tillagt

- `tools/dalhal_flash.py`: flasha en målkrets via en SWD_BRIDGE från en PC med ett kommando (laddar upp över HTTP,
  flashar via WebSocket-API:t, väntar på resultatet, visar enhetens logg). Inställningar i `dalhal.json` i
  firmwareprojektet (`host`, `swd`; `swd` hittas av sig själv när enheten bara har en). Bara standardbiblioteket.
  RP2040 FX-firmwaren har en kopia och VS Code-uppgifterna *Flash via DALHAL* och *Probe via DALHAL*. Fungerar på hårdvara (.29).
- SWD_BRIDGE: ett `timing`-objekt i flashresultatet (broadcast och status) med ms per fas (rescue, connect, prepare,
  erase, program, finish, verify, restart), tiden för filläsning, tiden och den verkliga klockan (kHz) för
  datablocken över SWD, alla SWD-cykler och WAIT-svaren. Det visar vart de 3 s för en flashning på hårdvara går.
- FX VM (FX_VM_SPEC.md version 1): `src/DALHAL/FX/fxvm.c` (+ `fxvm.h`, `fxvm_tables.h`), ren C, samma filer som i
  RP2040-firmwaren (v0.2): push-laddare med alla kontroller i avsnitt 6, en allokering, 62 op (core, led math,
  färg, slump, arrayer; exakta definitioner i avsnitt 7.1), runtime med föregående frame och en körvakt.
  FXB-regnbågen ger samma bitar som den inbyggda. pc_sim kompilerar nu `src/*.c` (C påslaget i dess CMake).
  IDF-komponenten bygger nu hela `src/` (`*.cpp` och `*.c`, en kort lista med undantag), som Arduino-bygget gjorde.
- FX_RP2040: effekter. cfg `fx` (en `.fxb` i LittleFS), `#fx/<sökväg>`, `#fxdefault`; filen skickas med
  `FX_BEGIN`/`FX_DATA`/`FX_END` när länken kommer upp och RP2040 inte redan kör den (`effectCrc`), efter varje
  omstart av RP2040 (params som skrivits här behålls), och vid `#fx`. Statusen har ett `fx`-objekt (path, state,
  name, error) och `opCount`. En avvisad FXB behåller den gamla effekten och skickas inte igen förrän nästa `#fx`.
  pc_sim-modellen av RP2040 kör den riktiga VM:en (`OPS_GET`, `FX_*`, renderar i fps). Testat i pc_sim: laddning
  från cfg, byte, params per namn, omsändning efter omstart, en avvisad FXB (kontroll 8), en fil som saknas,
  `#fxdefault`.
  På hårdvara (.29, RP2040 v0.2, 16 x 100 lysdioder i 50 fps): rainbow.fxb 6,0 ms per bildruta (inbyggda 4,5 ms),
  sparkle.fxb 10,2 ms (VM:en ungefär 7 ms av det, under vaktens gräns), param per namn, bad.fxb avvisad med den
  gamla effekten kvar, `#fxdefault`: allt OK.
- Extensions-fliken (`www/extensions.js`, `css/extensions.css`): installerade tillägg i `/api/ext` med antal filer,
  storlek och laddningsstatus, stäng av/slå på (byter namn till/från `_<namn>`), ladda ner som `<namn>.zip`, ta bort.
  Installera tar en zip i valfri layout: mappen (`<namn>/main.js ...`), filerna överst (namnet tas från zip-namnet)
  eller full sökväg (`api/ext/<namn>/...`); andra filer hoppas över, ett installerat tillägg (även ett avstängt)
  ersätts. pc_sim `/fs` fick `op=rename` (firmware hade det redan). Testat i pc_sim: alla tre layouterna, av/på,
  nedladdning, ersätta när avstängt, ta bort.
- `tools/pack_fs_zips.py`: reproducerbara zip-filer (sorterade, fast tidsstämpel). `extensions/<namn>.zip` behåller
  repots layout `<namn>/...` (installeras med Extensions-fliken), nya `fxExamples/fx-examples.zip` har full sökväg
  (`fx/rainbow.fxb`, `fx/sparkle.fxb`, `fx/bad.fxb`) och packas upp i roten på LittleFS med Files-fliken.
  EXTENSIONS.md och FX_RP2040.md beskriver installationen.
- FX-fliken (`extensions/fx`, FX_EFFECTS.md): skriv LED-effekter som text (`.fxs`) och kör dem på en FX_RP2040.
  `fxc.js` kompilerar språket till FXB (params, consts, state-arrayer med `leds`-längder, `order reverse`,
  C-operatorer, varje op som funktion, flera resultat `r, g, b = hsv(...)`); konstanta uttryck räknas ut och
  pixel-uttryck som är lika för alla LEDs flyttas till slutet av `frame`. `fxvm.js` är VM:en i JavaScript
  (laddarens kontroller, allokeringsstorlek, alla ops) för förhandsvisningen (trädet uppifrån eller strängarna bredvid
  varandra), bitexakt mot `fxvm.c`. Fliken visar steg per LED och uppskattad tid per frame på RP2040 (ca 0,35 µs per
  steg och LED, uppmätt), param-reglage (live till enheten), skicka till enheten, inbyggd, behåll i cfg. Exempel:
  rainbow och sparkle (ger exakt de gamla handgjorda `.fxb`), fire, spiral, twinkle. Testat i pc_sim med en headless
  webbläsare.
- `tools/fxtest`: `fxtest.js` kompilerar `.fxs`-filer och jämför JS-VM:en med `fxvm.c` (`fxrun.c`) frame för frame
  via CRC. Alla exempel och `fxExamples/*.fxb` är bitexakta (16 x 100 LEDs, 60 frames); `bad.fxb` avvisas av båda
  med kontroll 8.
- FX_RP2040: `opHash` i statusen (op-tabellens fingeravtryck), FX-fliken varnar när den skiljer sig.
- WebSocket-API: request-id (API.md). Varje köat kommando får ett id 1..255 (runt-gående, en tabell på 256 byte):
  först `{"type":"cmd","id":n}`, sedan dess textframes med `"id":n` och binära frames med prefixbyten n, sist
  `{"type":"done","id":n}`. Svar kan nu komma senare utan att blandas med andra kommandon:
  `CommandExecutor::Detach`/`Release` (`AsyncReply`) för asynkrona svar. Prefixet kostar ingen kopiering (en
  reservbyte före StringBuilderStreamer-bufferten). Alla kommandoloopar (DALHAL, pc_sim, failsafe) använder
  `CommandExecutor::ProcessPending()`. Webbgränssnittet (`main.js`) har en databuffert per id och matchar svar på id;
  ett kommando som tar slut utan det väntade svaret avvisas direkt (`done`) i stället för efter timeout.
  `dalhal_flash.py` (båda kopiorna) förstår id. Loggblocken i PC-bygget har id 0.
- FX_RP2040 `#ops`: RP2040:ns op-tabell, läst med `OPS_GET` sida för sida och strömmad till klienten som blocket
  `fx/ops` (asynkront, inget sparas på ESP32). FX-fliken läser den när `opHash` skiljer sig och visar vilka ops som
  skiljer. Testat i pc_sim: kommandon skickade i följd (varje svar under sitt eget id, `#ops` kommer efter de andra
  under sitt första id), tabellen lika med `fxvm.js` (62 op), `#ops` två gånger (busy), webbgränssnittet med fyra
  parallella förfrågningar.
- FX-fliken: en 3D-vy av flaggstångsgranen (standardvyn): en kon av slingor från stångens topp till marken,
  dra för att vrida, scrollhjul för zoom, dubbelklick för startvyn; inställningarna bredd och topp (% av höjden),
  LED-avstånd (cm, med stånghöjden i m; 0 = utspridd över hela slingan) och rotation (av som standard), sparas i webbläsaren. Canvas 2D, inget bibliotek. Testat i pc_sim.
- FX-effekter med egen fps: `fps 30` i `.fxs` (FXB-headerns byte 32, var reserverad; laddare ignorerar den,
  RP2040-firmwaren behöver ingen ändring). FX_RP2040 begär den fps:en när en ny effekt väljs och körs (cfg `fx` vid
  start, `#fx`), cfg-värdet `fps` för effekter utan egen och för `#fxdefault`; `#fps` (HASS) gäller tills nästa
  effekt, även över en omstart av RP2040. Status: `cfgFps`, `fx.fps`. `StateChange` skickas också när RP2040 har
  tagit inställningarna, så HASS visar den fps som körs. FX-fliken förhandsvisar och uppskattar med effektens fps;
  fire.fxs har `fps 30`. Testat i pc_sim: cfg-start med fire (30), `#fx` fire (30), `#fps 40`, omstart av RP2040
  (förblir 40), `#fx` rainbow (50 från cfg), `#fxdefault` (50). HASS inte testat.

### Ändrat

- Bygget: VS Code/PlatformIO "Clean" körde ett bygge i stället för att städa i alla root-miljöer (`idf_*`,
  `recovery_*`, `full_*`, pc_sim). PlatformIO kör SCons med `--clean` och skickar aldrig `clean` som mål, så
  skripten såg ingen clean. `pio_subproject.py`, `pio_full_image.py`, `pio_native.py` och `pio_target_check.py`
  frågar nu `env.GetOption("clean")` (Full Clean skickas vidare som `fullclean`). Bekräftat i VS Code.
- Bygget: `tools/idf_srcwatch.py` tar också med innehållet i `targets/esp-idf/components/*/CMakeLists.txt`, så en
  ändrad källregel konfigureras om (PlatformIO bevakar inte de filerna; `fxvm.c` länkades inte).
- SWD-flashning av RP2040: kontrollen körs på RP2040. En Thumb-rutin på 28 byte i RP2040:s RAM jämför flashen med
  RAM-bufferten den skrevs från; bara resultatet går över SWD. Tidigare lästes varje ord tillbaka via XIP över SWD,
  med cirka 17 000 WAIT-svar (flashen är i långsamt seriellt läge efter boot-ROM:en). Bilder större än 64 KB skrivs
  och kontrolleras per buffert. På hårdvara (18 KB): verify 1702 → 358 ms, SWD-cykler 1,03 M → 0,42 M, WAIT
  17 650 → 860, hela flashningen 2,9 s → 1,5 s. Modellen i pc_sim kör också rutinen.
- `StringUID_Path` (referenser till andra enheter): `refType` (ett typnamn) ersätts av `refTypes`, en
  nullptr-avslutad lista med de registerdefinitioner sökvägen får peka på (nullptr = vilken enhet som helst; en tom
  lista är ett schemafel, så fältet och listan ligger under samma `#if` som måltypen). Exporteras som
  `"refTypes":[namn]`; Config-fliken erbjuder och kontrollerar bara de typerna. Nya
  `DeviceManager::FindRef(path, field, who)` slår upp en sökväg och kontrollerar typen, med en loggrad när enheten
  saknas eller är av fel typ. Används av FX_RP2040 `swd` (bara SWD_BRIDGE), I2C_Master/BootDisplay `sys` (I2C),
  SPI_Master `sys`, SD_SPI `spi` och W5500 `bus` (SPI). Läget `sys` i I2C_Master/SPI_Master finns nu bara i byggen
  som har systemkonfigurationen.

### Rättat

- Extensions-fliken: tillståndet för varje tillägg var alltid "not loaded (reload the page)". Den letade efter
  `window.DalhalExt`, men en `const` på toppnivå är ingen egenskap på `window`; nu `typeof DalhalExt`. Testat i pc_sim.

## 2026-12-21

### Ändrat

- SWD är nu en egen enhet, `SWD_BRIDGE`: en ren SWD-port från ESP32, så att även andra projekt med en mikrokontroller
  kan använda den ([SWD_BRIDGE.md](SWD_BRIDGE.md)).
  - cfg: `swclk`, `swdio`, valfria `runpin` och `target` (`rp2040`).
  - funktioner: `#probe`, `#flash/<sökväg>`, `#abort`; värdet 1 medan den är upptagen; en status-JSON.
  - `FX_RP2040` har tappat `swclk`/`swdio` och `#swd`/`#flash`/`#flashabort`. Den får i stället
    `"swd": "<bryggans uid>"`: medan bryggan flashar väntar länken och RUN-resetten, och efteråt startar länken om.
  - Testat i pc_sim: probe; flashning av uf2 och bin med CRC-kontroll; avbrott; saknad fil; FX-länken väntar och kommer
    tillbaka (0 hårda resetter); 0 protokollfel.
  - På hårdvara (ESP32 + RP2040 B2): `#probe` fungerar, båda kärnorna svarar (DPIDR `0x0BC12477`). Flashning fungerar
    också på hårdvara efter de två rättningarna nedan: en `.uf2` på 18 KB på 6 s.
  - Snabbare SWD: direkta GPIO-register (`gpio_ll`) och en halvperiod på 250 ns i stället för `gpio_set_level`,
    `gpio_config` vid varje riktningsbyte och fördröjningar på 1 µs (cirka 1,5 MHz i stället för 300 kHz). Bryggan
    arbetar också upp till 20 ms per loop i stället för 1 KB. På hårdvara tar flashningen på 18 KB nu 3 s i stället för 6 s.
  - När en flashning är klar (done eller failed) skickas resultatet till alla WebSocket-klienter som
    `{"type":"swd_flash","uid","state","path","size","done","ms","error"}`.

### Fixat

- SWD-rescue-reset av RP2040: CDBGPWRUPREQ på rescue-DP:n håller chippet i reset tills biten nollas igen (som OpenOCD
  gör). Den sattes bara, så kärna 0 svarade aldrig efteråt ("core 0 after the rescue reset: no response", sett på
  hårdvara). Nu sätts den och nollas; vid fel nollas den alltid också. Modellen i pc_sim håller reseten på samma sätt nu.
- SWD-flashning av RP2040: boot-ROM:ens funktionstabell ligger bara på jämn 2-byte-adress, och ordläsningar via
  MEM-AP struntar i de lägsta adressbitarna, så posterna lästes förskjutna ("ROM table: a flash function is missing",
  sett på hårdvara). Tabellen läses nu som halvor av justerade ord. ROM:en i pc_sim har nu också tabellen ojusterad.

## 2026-12-20

### Tillagt

- HomeAssistant-återställning: efter varje anslutning till brokern läses de retained lägena för de egna `switch`- och
  `number`-entiteterna tillbaka (prenumeration på `dalhal/<id>/+/state` i 2 s, räknat från senast mottagna läge,
  eftersom en 433 MHz-sändning blockerar en stund) och skrivs till målen innan entiteterna skickar sina egna lägen.
  433 MHz-fjärrströmbrytare (går inte att läsa av) och vanliga reläer ställs in igen efter en omstart, brokern är
  minnet. `"restore": false` stänger av det per entitet; momentary-switchar återställs aldrig. `number`-läget skickas
  nu också retained och vid start. `restored` i `hal/config/list` räknar de återställda lägena. Testat i pc_sim mot
  mosquitto (relä ON/OFF, 433, number 42/17, en switch utan restore på samma relä).

- SWD-drivrutin (`src/DALHAL/Drivers/SWD`, ESP-IDF och pc_sim): bitbangad SWD med väckning ur dormant och multidrop
  (`Port`), DP/MEM-AP-åtkomst och Cortex-M halt/registeråtkomst (`Dap`), samt en RP2040-flashare som gör en
  rescue-reset, anropar boot-ROM:ens flashfunktioner, skriver en `.uf2` eller `.bin` från filsystemet, verifierar via
  XIP och startar om RP2040 (RUN eller watchdog). Den kör ca 1 KB per loop så att andra enheter fortsätter gå.
- `FX_RP2040`: valfria pinnar `swclk`/`swdio` och funktionerna `#swd` (probe), `#flash/<sökväg>` och `#flashabort`;
  status-JSON har ett `flash`-objekt. Testat i pc_sim mot en ny bitnivåmodell av RP2040:s SWD-port, boot-ROM och
  flash (uf2/bin med CRC-kontroll, omstart via RUN och watchdog, avbrott, saknad fil, 0 protokollfel). Inte testat
  på hårdvara.

### Fixat

- HomeAssistant `HA_SWITCH`: tillståndet skickades bara efter ett kommando, så efter en start, en ny MQTT-anslutning
  eller en omstart av HASS visade HASS den som "unknown" (blixt- och överkryssad-blixt-knappar i stället för en
  vippströmbrytare; en `momentary`-switch alltid, eftersom den aldrig får något eget tillstånd). Tillståndet skickas nu
  vid start och vid varje omsändning (ny anslutning, HASS birth-meddelande), och retained. En `momentary`-switch
  rapporterar OFF.

## 2026-12-19

### Tillagt

- [FX_LINK_PROTOCOL.md](FX_LINK_PROTOCOL.md) (utkast, inget byggt): länken från ESP32 (DALHAL) till en RP2040 som
  driver 16 LED-slingor parallellt (en flaggstångsjulgran). UART på 2 Mbaud, COBS-ramar med CRC-16, fråga/svar med
  säkra omsändningar, FXB-laddning i bitar, parametrar, inställningar (ljusstyrka, fps, strömgräns), status och
  uppdatering av RP2040:s firmware via SWD från ESP32.
  Strömgräns (5.5): första versionen är ett fast tak för ljusstyrkan i mjukvaran (`maxBrightness`, ett inbyggt tak
  från start), som originalstyrningen har; uppskattad ström per nätaggregat med valfria strömsensorer beskrivs som
  ett senare steg.
- Själva RP2040-firmwaren är påbörjad i ett eget repo (pico-pio-multichannel-addressable-led): inbyggd regnbåge
  med fast tak, renderloopen på core1 och länkmeddelandena utan FX VM. Den bygger; effektkärnan, bitrotationen och
  ramningen klarar ett PC-test; inte körd på hårdvara ännu.
- `FX_RP2040`-device ([FX_RP2040.md](FX_RP2040.md)): ESP32-sidan av FX-länken. Den skickar inställningarna
  (ljusstyrka, `maxbrightness`, fps, på/av) och effektparametrarna (per namn `#param/<namn>/<värde>` eller per index
  `#param[i]`), läser status varje sekund, gör en full synk när länken kommer upp eller RP2040 startar om, och
  återställer RP2040 via RUN när länken förblir nere. pc_sim har en modell av RP2040-firmwaren (`#simreboot`,
  `#simunplug`, `#simplug`); testat där: hämtning av parametrar, det hårda taket 55 som RP2040 sätter, omsändning
  efter omstart, länk ner/upp, hård återställning. Inte byggd för firmware ännu. Ramningen ligger i
  `Drivers/FX_Link` (samma kod som `link_frame.c` i RP2040-firmwaren).

### Fixat

- API: `dev#fn[3]` (en bracket-funktion på en device, t.ex. `hal/write/value/tree#param[2]/100`) svarade
  `UnsupportedCommand`: hakparentesen letades bara i device-delen, efter att `#fn[3]` redan klippts bort. Den letas
  nu i funktionen när det finns en. `arr[3]` fungerar som förut.

### Ändrat

- [FX_VM_SPEC.md](FX_VM_SPEC.md): kanaler. Nya runtime-slots `C` och `NC` (de fasta slotsen är nu 0..10,
  utgångarna `R G B W` 7..10), pixelpasset körs per kanal, arrayer och `prev` indexeras `C × N + I`. Ett avsnitt om
  RP2040 (core1 renderar och gör bitrotationen, core0 sköter länken, strömgräns, standardeffekt) och ett
  regnbågsexempel för granen.

---

## 2026-12-12

### Fixat

- HomeAssistant sensor / binary sensor "ej tillgänglig" efter en omstart av HASS, MQTT-integrationen eller
  brokern: tillgängligheten (`dalhal/<device>/<hass_uid>/status`) skickades utan retain och bara en gång (vid första
  läsningen), så HASS fick aldrig "online" igen. Den är nu retained, och varje entitet skickar tillgänglighet och
  värde igen när HASS skickar sitt birth-meddelande (`homeassistant/status` = `online`) och efter en återanslutning
  till brokern (`HA_Device::HassResend`, även för items i en grupp). En entitet utan källa skickar sitt senast
  skrivna värde igen. Switchar, number och knappar har ingen tillgänglighet och påverkades inte.
- HomeAssistant-rensningen med ett överstyrt device-id (`DeviceUID::Set`, används inte ännu): device-id:t i topicen
  tolkades som tomt, så varje retained config räknades som "gammalt device-id" och raderades under det aktuella
  id:t. Device-id:t tas nu från topicen, och `RemoveCfgTopic` raderar topicen för det id:t. En borttagen entitet får
  även sin retained status-topic tömd.

### Tillagt

- HomeAssistant-diagnostik i `hal/config/list`:
  - Roten `HOMEASSISTANT`: `deviceId`, `connected`, `mqttState`, `connects`, `hassBirths`, `discoveryFails`,
    `cleanupRemoved` och `lastCleanupRemoved`.
  - Sensor och binary sensor: `mode` (timed / event / manual), `source`, `eventSource`, `online`, `reads`,
    `readFails`, `lastReadError`, `sent`, `sendFails` och `lastSentAgoMs`.
- HomeAssistant-loggposter:
  - en entitet som går online eller offline (offline med källans läsfel);
  - en misslyckad sändning av värde eller tillgänglighet, med hass_uid;
  - varje config som rensningen raderar, med topicen (en entitet som "försvinner" ur HASS syns här);
  - omsändningarna efter ett birth-meddelande från HASS eller en återanslutning.
- Testat med pc_sim mot en lokal mosquitto:
  - statusen är retained;
  - en publicerad `homeassistant/status online` ger status och värde igen direkt;
  - en planterad spök-config raderas med sin status-topic, och `_fb`-sensorn för en switch blir kvar.

### Bygge

- ESP-IDF: `src/DALHAL/Devices` och `src/DALHAL/Drivers` globbas som hela mappar i
  `targets/esp-idf/components/dalhal/CMakeLists.txt` (mappar som inte byggs står i `DALHAL_EXCLUDE_DIRS`, nu
  `Devices/API`), så en ny device-mapp ger inte längre "undefined reference ... RegistryDefine". Nya eller borttagna
  `.cpp`-filer hanteras som förut av `tools/idf_srcwatch.py`. `CONFIGURE_DEPENDS` provades och togs bort igen: den
  fick "Clean" i VS Code att köra ett bygge.

---

## 2026-12-11

### Tillagt

- [SCHEDULER](SCHEDULER.md): spec för schemaläggaren som DALHAL-enheter (root `SCHEDULER`, items vars typ följer av
  fälten via schema-modes: timer, daily, weekly, monthly, yearly, explicit; `once`, tillstånds-enum, `target` via
  CachedDeviceAccess, `@Trigger`, en virtuell `Next()` i `SchedulerItem`).
- Schemaläggaren fas 1 implementerad (`src/DALHAL/Devices/Scheduler`): root `SCHEDULER` + de sex item-typerna,
  fönstret för missade tider (`lastRun` i RTC-minne på ESP32, uppstartstiden efter strömavbrott, från skapandet
  efter en reload), `maxLate`, `once`/enable-tillstånd, `target` + `value`, händelserna `Trigger`/`StateChange`,
  read/write/exec-funktioner. Testad i pc_sim (timers, alla kalendertyper, ogiltiga fältkombinationer, reload,
  skripthändelser). Gamla `src/Scheduler` och TimeAlarms finns kvar (fas 2).
- Tidstjänsten `src/DALHAL/Support/DALHAL_Time` (uptime, giltig klocka, lokal tid med TZ, bakåthopp), anropas från
  `DeviceManager::loop`.
- `NTP`-objekt i `/sys/cfg.json` (ESP32): `tz` (POSIX TZ med sommartid), `servers`, `refreshtimesec` (standard
  86400, SNTP-synkintervallet). Ännu inte byggt för firmware.

- `CachedDeviceWrite` (CDW) och `CachedDeviceExec` (CDE) bredvid `CachedDeviceRead` (CDR): en handler med direkta
  funktionspekare (CDW som CDR: `HALValue`, skrivfunktion eller bracket-skrivning med CDR-index; CDE: enhet +
  exec-funktion, ingen allokering). `CachedDeviceAccess` (CDA) är nu en CDR + en CDW (läs och skriv, ingen `Exec`).
  Användarna tar den minsta: skript CDW för `=`, CDA för `+=` m.fl., CDE för `x#f()`; SSD1306-fält CDR; HA-knapp och
  momentary-switch CDE; `SCHEDULER`-targets CDW/CDE. `Set` i CDR/CDW/CDE kan köras utan loggposter (CDA provar båda
  sidorna). En CDR-läsning före eller efter en misslyckad `Set` ger fel i stället för att anropa en null-handler.
- Timer-intervall i `SCHEDULER` i valfri enhet: `everysec`, `everymin` eller `everyhour` (en OneOf-grupp, ingen
  övre gräns per enhet, t.ex. `"everyhour":72` för tre dagar), lagras som sekunder. Ersätter `every`;
  körtidsfunktionen `every` är kvar i sekunder. Ett jättestort intervall mättas till "aldrig" i stället för att slå runt.
- Veckoscheman i `SCHEDULER` tar en lista med dagar: `"dow":["mon","wed","fri"]` (en dag som text fungerar fortfarande),
  lagras som bitmask; ny schematyp `StringListAnyOfArrayConstrained` (en text eller en lista texter ur en fast lista,
  en bitmask, kryssrutor i Config-fliken). Skrivfunktionen `dow` heter nu `days` (bitmask 1-127). Statusen för ett
  item har `targetError: true` när target inte hittades.
- Tillägget `extensions/scheduler` (+ `scheduler.zip`): schemana som en lista med av/på-knappar och nästa tid, ett
  redigeringsblad med tidsväljare, runda dagknappar, månadsvis/årligen/en gång/timer och enhet + värde, även för
  mobilen; Apply skickar hela cfg:n (kontrolleras av firmware, sparas bara om det fungerar); en cfg utan `SCHEDULER`
  får en. Testat i pc_sim med headless Chrome (lista, redigera, lägg till, av/på, apply, ny root, okänt target,
  mörkt tema).
- Tilläggs-API 2: `ctx.config` (`read`, `apply`, `format`) för tillägg som ändrar `/hal/cfg.json`; en öppen
  Config-flik utan osparade ändringar laddar den nya cfg:n.
- pc_sim: `/fs?path=` läser, skriver och tar bort filer (GET, PUT, DELETE), `op=mkdir` och `op=mounts` (en
  littlefs), så Config- och Files-flikarna fungerar även i pc_sim.
- Files-fliken: zip och unzip (åt båda hållen) körs i en låsande dialog med steg, fil och förloppsindikator i stället
  för bara statusraden; sidan går inte att använda förrän OK (det kunde störa), att lämna sidan frågar först;
  misslyckade filer listas i dialogen.
- GUI:t i mobilen: `index.html` har viewport-meta (innan visade en mobil skrivbordssidan utzoomad). Under 700 px är
  verktygsraden en rad: titeln, namnet på aktuell flik och en menyknapp (☰) vars lista har alla flikar (även
  tilläggens, med sitt tillstånd) och knapparna WiFi/GPIO/Pinout/tema som stora rader (tabs.js `toggleMenu`, byggs
  från flikarna varje gång den öppnas; sidan är inte längre bredare än skärmen). Console visar terminalen ovanför
  loggen. Skrivbordet är oförändrat. Schemabladet i Scheduler sitter fast mot skärmen och stängs vid flikbyte. Config, Files och Scripts
  visar en panel i taget i mobilen: listan först, redigeraren över hela bredden när man valt en fil, ett skript
  eller en enhet, och en tillbaka-knapp (‹) i redigerarens rad går till listan igen (tabs.js `mobileDetail`, klassen
  `m-detail` på fliksidan; reglerna finns i css/main.css). Raderna med knappar radbryts och listraderna är högre så
  de är lättare att trycka på.
- Autocomplete i skripteditorn efter `on`: bara enheter vars typ registret beskriver hade events, så en SCHEDULERs
  items (`hh:open@Trigger`) och bussarna/enheterna i en 1WTG/1WTB saknades. SCHEDULER har nu ett underregister med
  sina item-sorter (timer, daily, weekly, monthly, yearly, explicit) och 1WTG/1WTB ett med sin buss/enhet, bara för
  `hal/meta/reg/events` och `.../functions` (de skapar sina items själva som förut). scripts.js: items utan type-fält
  vars förälder har flera sorter får det som någon av sorterna har (`#namnen` kontrolleras då inte).
- Scheduler-källkoden: item-sorterna ligger i egna filer, `Devices/Scheduler/Kinds/` (SchedTimer, SchedCalendar som är
  basen för kalendersorterna, och SchedDaily/Weekly/Monthly/Yearly/Explicit), som för de andra enheterna.
  `DALHAL_SchedulerItem.cpp` har kvar basen, `DALHAL_SchedulerItem_FunctionTable.h` har makrona som bygger en sorts
  funktionstabell och registry define, och `DALHAL_SchedulerItemKinds.h` inkluderar alla sorter. Basens gemensamma
  funktionslistor har fått sin storlek i headern (sorternas tabeller ligger nu i andra .cpp-filer). Inget ändrat
  beteende. Byggt med idf_esp32dev i PlatformIO utan clean build: de nya filerna kom med.
- `REGO600_PANEL` ([REGO600_PANEL.md](REGO600_PANEL.md)): man in the middle på I2C-kabeln mellan REGO600 och dess
  frontpanel (ESP-IDF klassisk ESP32 + pc_sim). Enheten är slav 0x08 mot REGO600 och master mot panelen. Den håller
  en kopia av skärmen och skickar skrivningarna vidare. Svaret på REGO600:s läsningar är panelens knappar plus
  virtuella, med PIC:ens latch-regler, förberett i TX-FIFO:n (ESP32 kan inte sträcka klockan, och en hållen SCL
  startar om REGO600 via watchdog). `pulsepin` är keep-alive för en bypass-switch. I bypass rörs panelbussen inte.
  pc_sim: `simwrite`/`simread`. Ännu inte byggt för firmware.
- Ny drivrutin `Drivers/I2C/DALHAL_I2C_Slave` (ESP-IDF I2C-slavdrivrutin v2, en SPSC-mottagningskö från ISR:en, en
  läsräknare) och `I2C_Bus::ClaimPort/ReleasePort`. `targets/esp-idf/sdkconfig.defaults` har
  `CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2=y` (radera den genererade `sdkconfig.<env>` en gång).
- Tillägget `extensions/rego600panel` (+ `rego600panel.zip`): LCD:n med REGO600:s båda CGRAM-tabeller, lysdioderna
  (blink), knapparna och ratten, man in the middle av/på, även för mobilen. Testat i pc_sim med headless Chrome.
- pc_sim: Wire-stubben har `Wire1` (två I2C-portar som klassisk ESP32), och `requestFrom` ger 0 (ingen enhet svarar)
  i stället för 0xFF-bytes.

### Borttaget

- Gamla schemaläggaren (fas 2): `src/Scheduler`, `/schedule/list.json`, kommandot `schedule`, funktionerna
  `ntp_sync`/`halcmd` i `src/App`, biblioteken TimeAlarms och Time (TimeLib) (`platformio.ini`, pc_sim och ESP-IDF
  CMake), `Support/Time_ext`. `NTP_TIME_ZONE` (fast +1 h, utan sommartid) ersatt av `NTP_DEFAULT_TZ` (POSIX TZ,
  standard centraleuropeisk tid med sommartid), används när `/sys/cfg.json` saknar `NTP`-objekt; även på ESP8266
  (`configTime(tz, ...)`).

### Fixat

- Skripthändelser (`on x@Event`) kunde trigga en gång vid laddning: `ReactiveEvent::SimpleContext` initierade inte
  `lastSeen`. Den startar nu på aktuellt värde.
- Firmware-bygget (`-Werror=format-truncation`): `Time::FormatLocal` formaterar med unsigned-värden så att GCC kan
  bevisa att bufferten på 20 byte räcker; felkodsbufferten i schemaläggarens logg är 12 byte.

## 2026-12-10

### Tillagt

- Dokumentation av DALHAL i sin helhet (på engelska): [GETTING_STARTED](GETTING_STARTED.md) (första flashning,
  Wi-Fi, GUI:t flik för flik, första enhet och skript), [ARCHITECTURE](ARCHITECTURE.md) (uppstart, enhetsträd,
  register och schema, reaktiva händelser, skriptmotor, kommando-API, nätverk, recovery, minne),
  [CONFIGURATION](CONFIGURATION.md) (`/hal/cfg.json`, enhetstyper, Home Assistant, schemaläggare),
  [SCRIPTING](SCRIPTING.md), [API](API.md) (kommandoträd, WebSocket/seriella ramar, HTTP-rutter) och
  [COMPARISON](COMPARISON.md) (Tasmota, ESPEasy, ESPHome).

### Ändrat

- Skript: en misslyckad `hal/scripts/reload` låter de tidigare laddade skripten fortsätta köra, i sitt körläge
  (förut stoppades alla skript tills felet var rättat). En `hal/config/reload` som byter enheterna tar bort de gamla
  skripten först (de pekar på de gamla enheterna), så de behålls inte då. En tom `list.txt` tar nu bort de laddade
  skripten (förut fortsatte de köra, även med utbytta enheter). Testat i pc_sim.
- `hal/scripts/unload` implementerat (var TODO): stoppar och tar bort alla skript.
- `help/type/<TYP>` implementerat (var TODO): funktioner med hjälptext, händelser och item-typer för en enhetstyp,
  även typer i underregister (I2C-enheter, Home Assistant-entiteter); `help/type` ensamt listar typerna. `help/@`
  borttaget: hjälpen för en enhet är `?<path>` i kommandona själva (`hal/read/value/?hum`).
- Rot-README omskriven: den beskrev den gamla Arduino/WiFiManager/FSBrowser-uppsättningen och WebSocket på port 82.
  Nu en översikt med funktioner, kort, snabbstart (full image, InitialCfgGui, GUI) och ett dokumentationsindex.
- Dokumentationen rättad efter genomläsning:
  - Ingen "rollback": det finns en app-partition, alltså ingen äldre DALHAL att gå tillbaka till. En ny image som
    kraschar eller hänger innan nätverket är uppe markeras ogiltig av bootloadern och recovery-uppdateraren startar i
    stället (README, ARCHITECTURE, COMPARISON, GETTING_STARTED, recovery-README "When it runs").
  - Kraschhantering: failsafe startar efter varje krasch (panic eller watchdog), inte efter upprepade krascher, och
    ligger i DALHAL (den använder WebSocket-API:t, filrouterna och GUI:t), inte i uppdateraren. Den sparar core
    dumpen, kör 10 minuter och startar sedan om som vanligt. Uppdateraren skyddar mot en firmware som är trasig från
    början, failsafe mot en fungerande firmware som kraschar på det den fått att köra.
  - Ett kommandospråk bara utåt (webb-GUI, serieport, schemaläggaren tills vidare med `halcmd`). Skript, Home
    Assistant-entiteter, ThingSpeak, displayfält och knappar når enheterna direkt via
    `CachedDeviceAccess`/`CachedDeviceRead`, uppslaget en gång vid laddning (en direkt `HALValue`-pekare när enheten
    erbjuder det); schemaläggaren flyttas dit senare. README-diagrammet omritat, nytt ARCHITECTURE-avsnitt
    "Direct device access".
- Nya dokumentationsavsnitt:
  - ARCHITECTURE "How an OTA update runs": espota-inbjudan -> DALHAL startar om till uppdateraren -> uppdateraren
    svarar på nästa försök, kontrollerar, skriver `ota_0`, startar den -> pending tills nätverket är uppe; vägen via
    webbläsare/curl; den gamla layouten med två app-partitioner. Uppdateraren gör mest uppdateringar och är det som
    gör OTA möjlig överhuvudtaget (DALHAL kan inte skriva över partitionen den kör från); även i recovery-README:s
    inledning.
  - ARCHITECTURE och recovery-README "A firmware for the wrong board": de fyra kontrollerna (byggets target-kontroll,
    flash-storlek, `esp_image_verify` med chip-id, pending tills nätverket är uppe) och varför en fel image hamnar i
    uppdateraren och inte i en crash loop.

## 2026-12-09

### Tillagt
- `HAN`-enhet: HAN-porten (P1) på en svensk elmätare, bara mottagning.
  `{"type":"HAN","uid":"han","uart":2,"rxpin":32,"invert":true,"baud":115200,"timeout":60}`. Ny drivrutin
  `Drivers/HAN/DALHAL_HAN_P1Parser` (ingen heap, byte för byte, radbuffert på 64 tecken, CRC16/ARC över '/'..'!',
  värdena blir aktuella först med rätt CRC, ett telegram som avbryts av ett nytt '/' räknas som fel). 20 värden som
  läsfunktioner (primär `power`): `energy energyexp renergy renergyexp power powerexp rpower rpowerexp p1 p1exp p2
  p2exp p3 p3exp u1 u2 u3 i1 i2 i3` (1-0:1.8.0 ... 71.7.0); ett värde som mätaren inte skickar, eller inget giltigt
  telegram inom `timeout` s, ger `DataNotReady`. Läs-strängfunktionen ger alla skickade värden som JSON (`%.3f`, så
  energin behåller sina decimaler) med `valid`, `telegrams`, `crcErrors`, `ageMs`. Ett giltigt telegram är en
  värdeändring (reactive). `invert` true = optokopplaren direkt mot pinnen (pull-up till 3.3 V), false = via ett
  inverterande steg (BC547 / 74HC14, skyddar mätarens optokopplare). `Drivers::UART_Port` fick `NO_PIN` (port med
  bara mottagning, TX-pinnen routas eller rörs inte) och `SetRxInvert` (ESP-IDF `uart_set_line_inverse`; Arduino
  ESP32/ESP8266 false, loggas; pc_sim true). Parsern testad på PC (CRC-kontrollvärde, skräp före, långa rader, fel
  CRC, avbrutet telegram); pc_sim bygger och skapar enheten. ESP-IDF-bygget och test mot en mätare återstår.

- GUI-extensions (docs/EXTENSIONS.md): varje katalog i LittleFS `/api/ext/` är en extension, dess `main.js` laddas
  vid start (`ext-loader.js`) och registrerar sig (`DalhalExt.register({id, title, api, requires, init})`), normalt
  som en ny flik efter de inbyggda (`#ext-<id>`). Extensionen får `ctx` (send, request, onTag, onLog,
  onConnect/onDisconnect, devices, addTab, window, modal, loadCss/loadScript, notify) i stället för GUI:ts interna
  globala variabler. Kataloger som börjar med `_`/`.` hoppas över, laddas aldrig i `/failsafe/`, `?noext` stänger av
  dem, en extension som kastar fel eller är för ny rapporteras och hoppas över. `tabs.js` fick `addTab`, `main.js`
  WebSocket-krokar (connect, disconnect, log). Första extensionen `extensions/rego600`: REGO600-frontpanelen från
  värmepumpsenheten (tidigare en uppsättning `/api/`-overridefiler), nu som flik, skalad till flikens bredd, enheten
  vald från den körande cfg:n, LCD:n ritad med CharLCDSim från 80c552-sim-projektet (CDN-biblioteket char-lcd är
  borta). pc_sim svarar på `/fs?op=list` och serverar `/api/`-overrides från sin katalog (extensions kan testas där).
  Testat i pc_sim med headless Edge (flikar, trasig/för ny/avstängd extension, LCD:n med specialtecknen); inte testat
  på värmepumpen än.
- WiFi-knapp i verktygsraden (till vänster om GPIO), öppnar WiFi-fönstret som förut; knappraden i Console-fliken
  (bara WiFi-knappen låg där) och `registerToolbarButton` är borta.
- Script-extension (`extensions/script`): JavaScript i GUI:t under körning mot API:t (kommandon, värden,
  enhetsloggen, egna WebSockets som `/uart/<uid>`, filer), script sparas i `/api/ext/script/scripts/`, Stop
  stänger scriptets sockets, timers och lyssnare. ctx-lyssnarna i en extension returnerar nu en funktion som
  avregistrerar, och `ext-loader.js` startar även när den laddas efter sidan. Testat på esp32dev
  (exempelscript, Stop, spara, syntaxfel) med bara extensionen uppladdad; nya `ext-loader.js` kommer med i
  firmware vid nästa bygge. UART_BRIDGE testad från ett script mot en USB-serieadapter, meddelandena kommer
  fram (testar extensionen och bryggan på samma gång).
- En extension vars `requires` inte är uppfyllt (t.ex. rego600 utan REGO600-enhet) får en gråad flik med
  orsaken överst på sidan, tidigare fick den ingen flik alls och det var oklart varför. Testat på esp32dev.
- ESP32-C6-Zero 8 MB: kortet säljs under samma namn med en ESP32-C6FH4 (4 MB) eller en ESP32-C6FH8 (8 MB, ett
  exemplar från Electrokit hade den, butiksbilderna visar FH4). Nytt env `waveshare_esp32c6_zero_8mb` (DALHAL och
  recovery, rotens `idf_`/`recovery_`-envs, `sdkconfig.defaults.8mb`, 8 MB-recoverytabellen); 4 MB-envet heter
  nu `waveshare_esp32c6_zero_4mb` (ingen enhet kör det gamla namnet). Recovery-updatern och espota vägrar en app-image byggd för mer flash
  än kretsen har (imageheadern mot JEDEC-storleken) redan vid första blocket. Pinout gissar C6-Zero för båda
  envsen. 4 MB-envet heter nu `waveshare_esp32c6_zero_4mb`, ingen enhet körde det gamla namnet.
- Full image för första flashningen: rot-envs `full_<kort>` för alla sex korten (`tools/pio_full_image.py`). De
  bygger recovery och DALHAL och slår ihop bootloader + partitionstabell + tom otadata + recovery + DALHAL till
  `dist/dalhal-full-<kort>.bin` (+ `.txt`: innehåll, flashstorlek, git, esptool-raden), adresser och
  flashinställningar från byggena (`flasher_args.json`, partitionstabellen, båda tabellerna måste vara lika).
  Upload skriver den på 0x0 via serieport (en IP vägras), ingen radering: WiFi och LittleFS finns kvar; tom
  otadata startar recovery, som startar DALHAL direkt. Fungerar också utan PlatformIO (esptool eller en
  webbflashare). ELF-arkivet i `pio_save_elf.py` flyttat till `tools/dalhal_save_elf.py` så att full-uppladdningen
  sparar båda ELF-filerna. `dist/` ligger i .gitignore. Byggt för alla kort och imagen kontrollerad byte för byte
  mot byggena.
  Uppladdningen stoppade först på `upload_speed` (PlatformIO typkontrollerar standardvärdet `""`): standardvärdena
  är None nu.
- Ny firmware rullades tillbaka på en ny enhet: DALHAL bekräftade en ny image bara när nätet var uppe (STA/Ethernet
  med IP). En enhet utan WiFi-inställningar kör sin accesspunkt, bekräftades aldrig, och nästa omstart (ström,
  spara WiFi-inställningarna) gick tillbaka till recovery (otadata-tillstånd ABORTED, sett på ESP32-C6). Starten av
  accesspunkten (`WiFiConnectionManager`, båda ställena) bekräftar nu också. Recoveryns accesspunkt: direkt när den
  saknar WiFi-inställningar och Ethernet, annars efter 20 s utan adress (var 60 s i alla lägen).
  ESP32-C6-Zero-kortet det gällde: esptool säger `ESP32-C6FH4` (eFuse) men flashet svarar 8 MB (0x20/0x4017).
- Accesspunkternas namn visar enheten: `DALHAL-App-Failsafe-<MAC6>` (ingen WiFi-anslutning, var `DALHAL-Failsafe`),
  `DALHAL-App-Crashed-<MAC6>` (failsafe-läget efter en krasch, var `Failsafe-Device`), `DALHAL-Recovery-<MAC6>`.
  MAC6 = de sista 6 hex-siffrorna i STA-MAC:en i alla tre (recovery använde softAP-MAC:en, en högre), samma som
  bekräftelsekoden för format/radering. Defines heter nu `..._AP_SSID_PREFIX`.
- InitialCfgGui (WiFi via USB-kabeln, huvudvägen för en ny enhet): skanningssvaret är sedan en tid ett
  BlockStreamer-block (`start_chunked`, JSON, `end_chunked` med tag `wifi/scan`), sidan väntade fortfarande på de
  gamla raderna `wifi/scanstart`/`wifi/ssid/...` och visade inga nät. Den läser blocken nu (data över flera rader,
  ESP-IDF-loggrader emellan hoppas över), testat i Node med en sådan ström. ESP32-C3/C6: kommandon via den inbyggda
  USB-porten nådde inte DALHAL (ESP-IDF läser stdin bara från primärkonsolen UART0, USB-Serial/JTAG är sekundär
  och bara för utskrift): `Serial` i ESP-IDF-porten läser nu även dess mottagnings-FIFO (pollat, ingen drivrutin).
  `.txt`-filen till en full image nämner InitialCfgGui som nästa steg. Inte byggt än.
- Full image-uppladdningen raderade WiFi-inställningarna: den sammanslagna filen fyller luckorna mellan delarna med
  0xFF, och NVS (0x9000) ligger mellan partitionstabellen och otadata. Uppladdningen skriver nu delarna var för sig
  (NVS rörs inte); den enda filen i `dist/` raderar fortfarande NVS (ny enhet), dess `.txt` och dokumentationen
  säger det nu.
- Recovery: WiFi-inställning via serieporten (`rc_serial.cpp`), samma kommandon och svar som DALHAL (`wifi/scan`
  som BlockStreamer-block, `wifi/set_b64/<ssid>:<lösen>`), från UART0 och på C3/C6 från USB-Serial/JTAG-porten:
  InitialCfgGui fungerar med båda, det finns alltid en väg in för att sätta WiFi. Skanningen körs innan svaret
  skrivs ut (ingen WiFi-loggrad mitt i) och pausar STA-återanslutningen. base64url testat på PC:n (samma kodning
  som DALHAL:s skanning). InitialCfgGui hittar blockmarkörerna var som helst på raden (en loggrad avbruten av en
  omstart kom precis före `start_chunked` på C6:an). Inte byggt än.

- Files-fliken: en ändring uppdaterar bara katalogen den skedde i (uppladdning, uppackning, ny fil/katalog,
  byt namn/flytta, radera) i stället för hela trädet; expanderade kataloger under en omdöpt/raderad katalog följer
  med. Uppdatera-knappen och ett nytt besök i fliken läser fortfarande hela trädet.
- Radera en katalog med innehåll: `/fs?op=delete&path=/dir&recursive=1&confirm=<sista 6 hexsiffrorna i MAC>`,
  bara POST/DELETE (som op=format), båda backends (`FS_Json::RemoveRecursive`, `MacSuffix`, `ConfirmOk`, formateringen
  på ESP-IDF använder samma kontroll nu). Files-fliken raderar en tom katalog som förut och frågar efter
  MAC-siffrorna (från system/info) för en katalog med innehåll. Byggt och testat på esp32dev (ESP-IDF); Arduino-varianten
  är inte byggd.

### Rättat
- `REGO600::PrintTo` avslutade sin `items`-array med `}`: `hal/config/list` var ogiltig JSON med en REGO600.

### Ändrat
- `UART_BRIDGE` utan `std::string`/`std::vector`: uid är `Device::uid` (ingen egen kopia, WebSocket-sökvägen jämförs
  som `HAL_UID`), klienterna är fasta arrayer (`DALHAL_UART_BRIDGE_MAX_CLIENTS` 8, även schemats gräns för
  `maxClients`), bryggorna en länkad lista, textsvaren skrivs i en stackbuffert med `snprintf`. En mottagen
  WebSocket-ram är en `malloc`/`free`. ESP-IDF-bygget och hårdvarutestet återstår fortfarande.

## 2026-12-08

### Tillagt
- Boot-display, steg 2 av systemkonfigurationen (docs/SYSTEM_CONFIG.md "Boot display"): `/sys/cfg.json`-item
  `BootDisplay`, en SSD1306 på I2C, egna pinnar (`sda`, `scl`, `bus`, `freq`; temporära, reserverade DYNAMIC bara
  medan filen valideras) eller `sys` (ett `I2C`-item), `addr`, `height` 32|64, `onBootEnd` keep|clear|off (standard
  keep). Skapas direkt efter bussarna så att den även visar vad SD/W5500 loggar. Den visar "DALHAL booting",
  "network connecting", IP:n (Up-eventet kommer inne i `Network::Begin`, som väntar upp till 8 s), "loading hal cfg",
  varje varning/fel som loggas under tiden (ny hake `GlobalLogger.onEntry`) och "hal cfg ok, N devices". Precis innan
  enheterna i `/hal/cfg.json` skapas (ny hake `DeviceManager::BeforeCreateDevices`) släpper den: Adafruit-objektet
  tas bort utan att något skickas, den egna porten stängs och pinnarna tri-statas, panelen behåller texten. Med en
  saknad/ogiltig `/hal/cfg.json` ligger den kvar och visar felen. `DALHAL::BootDisplay::Print` gör inget utan display
  (och på andra plattformar). Byggd och testad på hårdvara av användaren: fungerar.
- `UART_BRIDGE` (TCP2UART och WEBSOCKET2UART från TODO.txt i en enhet, ESP-IDF): en UART-port som nås från
  nätverket. `{"type":"UART_BRIDGE","uid":"ser","uart":2,"rxpin":32,"txpin":33,"baud":115200,
  "tcpPort":2323,"ws":true,"maxClients":4}`. Rå TCP på `tcpPort` (0 = av, som ser2net, TCP_NODELAY) och/eller en
  WebSocket `ws://<ip>/uart/<uid>` (en route `/uart/*` på port 80-servern): binära ramar är rådata åt båda hållen,
  textramar är kommandon som besvaras med JSON (`status`, `baud <n>` tills omstart/omladdning av cfg, `discard`,
  `help`). Flera klienter (TCP + WebSocket, högst `maxClients`): UART-datan går till alla, alla kan skicka; en
  TCP-klient som inte kan ta emot datan direkt tappar den (räknas, `dropped`). En stängd WebSocket-session tas bort
  via sin sessionskontext (`free_ctx`), en omladdning av cfg stänger klienterna och porten. `Drivers::UART_Port` fick
  `Open(..., rxBufferSize, txBufferSize)` (bryggan: 4 KB / 2 KB, en klientskrivning returnerar direkt) och
  `SetBaud` (ESP-IDF; Arduino returnerar false). pc_sim bygger (enheten är bara ESP-IDF); ESP-IDF-bygget och
  hårdvarutestet återstår.

### Bygg och verktyg
- Upload-skydd mot fel enhet (ett esp32dev-bygge laddades upp till värmepumpsenheten, en WROVER, genom att fel IP
  valdes): `tools/dalhal_target_check.py` frågar enheten om `system/info` via WebSocket-API:t (en minimal klient,
  inget paket behövs) före en OTA-upload och vägrar om dess build-env inte är den env som laddas upp, innan något
  byggs. Meddelandet namnger enheten (env, chip, MAC, version). Anropas av `pio_subproject.py` (rot-envs `idf_*`,
  `recovery_*`) och av pre-scriptet `pio_target_check.py` i `targets/esp-idf` och `targets/recovery` (direkta
  körningar). Även en vanlig build kontrolleras när env:en har ett IP som `upload_port` (porten som väljs i VS
  Codes statusrad ges bara till uploaden). Svarar recovery-updatern (ingen env känd) eller svarar enheten inte alls
  (offline, 3 s timeout) släpps det igenom med en varning, så ett bygge blockeras aldrig av en enhet som inte nås;
  en gammal firmware utan build-env vägras. Seriella portar kontrolleras inte. Hoppa över med miljövariabeln
  `DALHAL_SKIP_TARGET_CHECK=1` (ett kort som flyttas till en annan env med avsikt). Testat mot .29: env esp32dev
  släpps igenom, esp32wroverIE_F8R8 vägras.

## 2026-12-06

### Tillagt
- GPIO-listan / Pinout-fönstren: funktionsfilter. Med "all functions" har förklaringen under listan / ritningen en
  kryssruta per funktionstyp (ADC, touch, UART, SPI, ... och "other"), alla ikryssade som standard, samt "all" /
  "none"; bara funktionerna av de ikryssade typerna visas vid pinnarna, en pinne utan någon visar inga (ritningen
  visar då bara användaren, inte hårdvarusignalen, som kan vara en bortfiltrerad funktion). En inställning för båda
  fönstren, sparad i webbläsaren (`funcHide`: de dolda typerna, så typer som läggs till senare visas). Förklaringen
  listar alla typer för chipet / kortet, även de dolda. Testat med headless Edge mot pc_sim (live-filer).

### Rättat
- HASS-feedback på en enhet (esp32dev .29, inget relä inkopplat): latching-reläet rapporterar "motion timeout, no
  set feedback within 1000 ms" för varje kommando, och inget "could not send the command answer"-fel loggas.
  Attributen syns bara i entitetens dialog i HASS (Attribut), inte på dashboards, därav feedback-entiteten nedan.
- HomeAssistant feedback-entitet: varje switch / number / button skickar även discovery för en sensor
  "<namn> feedback" (hass_uid `<hass_uid>_fb`, samma HASS-enhet, `HA_DeviceDiscovery::SendFeedbackDiscovery`) vars
  state är "<result>: <message>" för senaste kommandot (läst från kommandoentitetens attr-topic, max 255 tecken),
  attributen också, `force_update` så att samma svar igen ändå uppdaterar. Den kan läggas på en dashboard bredvid
  reglaget. Attr-topicet är nu retained (senaste svaret visas efter omstart av HASS). Kommandoentitetens
  discovery-tillägg kopieras inte (device_class m.m. passar inte en sensor); en omdöpt entitet (`hass_prev_uid`) flyttar
  även sin feedback-sensor. Config-städningen behåller `<hass_uid>_fb` så länge kommandoentiteten finns
  (`HA_DeviceEntity::hasFeedbackEntity`), tar bort den med entiteten. Testat med pc_sim mot lokala mosquitto: de fyra
  sensorerna skickas och ligger kvar efter städningen, ON / PRESS / okänd payload besvaras ("ok: done (the target
  gives no feedback)", "warning: birel: already set ...", "error: unknown command ...").
- HomeAssistant switch / number / button: ett kommando från HASS besvarades direkt med det beordrade läget
  (skrivningen till målet startar bara ett latching-relä eller en aktuator), så HASS visade ON medan reläet aldrig
  rörde sig (värmepumpsenheten: varmvatten hela dagen med felkonfigurerad feedback). Nu följer entiteten målet: den
  prenumererar på målets `StateChange`-event (i `begin()`, `HA_DeviceEntity::FeedbackSetup`) och publicerar läget
  läst från målet när det ändras; mål utan `StateChange` fungerar som förut (beordrat läge). Varje kommando får ett
  svar på ett nytt `json_attributes_topic` (`dalhal/<enhet>/<hass_uid>/attr`, tillagt i discovery för switch, number,
  button): `{"result":"ok|info|warning|error","message":...,"command":...}`. Meddelandet är målets rapport ("set
  reached after 85 ms", "already at set, nothing driven ...", "motion timeout ..."), resultatkoden för en vägrad
  skrivning, eller "no answer from the target" efter `DALHAL_HA_FEEDBACK_TIMEOUT_MS` (15 s, längre än målens
  timeouts så deras förklaring kommer först). En switch som studsar tillbaka i HASS har därför alltid en förklaring;
  ingen alls betyder att själva DALHAL-enheten inte svarade. Bara entiteten som skickade kommandot svarar (ingen
  överhörning mellan entiteter på samma mål). Okända payloads och saknade mål besvaras också; en number utan värde
  publicerar inte längre `null`.
- `DeviceReports` (`Core/Types/DALHAL_DeviceReport`): senaste rapporten (nivå + text) per enhet med ett
  sekvensnummer; `LatchingRelay` och `Actuator` postar sin `Report()` dit (även logg + WebSocket som förut), rensas
  vid omladdning av cfg. `CachedDeviceAccess::GetDevice()`; konstruktorn nollställer nu även `device` och
  `writeFromHalValueFunc`.
- Testat med pc_sim mot en lokal mosquitto (test-cfg utan inloggningsuppgifter, användarens cfg orörd): switch ON
  där reläet vägrar ("already set"), okänd payload, knapptryck, switch mot ett mål utan feedback, number som målet
  vägrar och som inte är ett tal. StateChange-vägen (reläet når sitt läge) kräver riktig GPIO (simulatorn har ingen
  GPIO-backend, dess relä driver aldrig): testas på en enhet.

## 2026-12-05

### Tillagt
- GPIO/pinout-fönster (`pinout.js`, `css/pinout.css`, knappen "📌 GPIO" i verktygsfältet, på alla flikar): en
  fritt flyttbar `Modal` (modal.js, som REGO600-panelen) med chipets GPIO från `hal/meta/gpio` (vad varje pinne kan,
  den dedikerade hårdvarusignalen, boot/UART0/JTAG-noteringar, reserverade pinnar överstrukna, pinnar låsta av
  `/sys/cfg.json`, och de items i filen som är öppen i Config/System-fliken som använder den:
  `ConfigTab.pinUsage()`), ett filter "only free", och en pinout-bild av kortet vald ur en lista (DevKitC V4, XIAO
  ESP32C3 fram/bak, Waveshare C3-Zero, C6-Zero: tillverkarnas bilder, laddade från internet, adresserna
  kontrollerade) eller valfri URL (även en fil på enheten). Valet sparas i webbläsaren, utan val gissas kortet från
  build-env (`system/info`). Testat med headless Edge mot .29 (inte flashat än: enhetens index.html saknar knappen).
- Pinout-fönstret: ritade kort. Ett kort kan beskrivas med sin stiftlist-ordning (`"silk:gpio"` per sida) och ritas
  då som SVG med live-status för varje ben (ledigt, används i cfg, låst av /sys/cfg.json, boot/UART0, reserverat,
  ström/GND), hårdvarusignalen och användaren bredvid, alla detaljer vid hovring; genererat från fakta, så det är
  ingen kopia av en tillverkarbild och fungerar offline. Första ritade kortet: ESP32 DEVKIT V1, 30 ben (DOIT-typ,
  användarens esp32dev-kort, t.ex. .29; benordningen skiljer sig från DevKitC-bilden), gissas för `esp32dev`-envet.
  Testat med headless Edge mot .29.
- Pinout-fönstret: ritade kort för alla targets och råmodulerna: ESP32-DevKitC V4 (38 ben, WROOM eller WROVER),
  Seeed XIAO ESP32C3, Waveshare ESP32-C3-Zero, ESP32-C6-Zero (med sina 7 pads på undersidan), och modulerna
  ESP32-WROOM-32E/32UE, ESP32-WROOM-32 (gammal, flash-pinnar utdragna) och ESP32-WROVER-E/IE (ben 1-14 vänster,
  15-24 botten, 38-25 höger; GPIO16/17 NC på WROVER) för egna kort. Ritningen har fått bottenrad och pads på
  undersidan. Benordningar kontrollerade mot Espressifs header-tabeller för DevKitC V4 och pin-tabellerna i
  databladen för WROOM-32/32E/WROVER-E, Seeeds och Waveshares pinouts. Gissning per env: esp32dev -> DEVKIT V1,
  esp32wroverIE_F8R8 -> WROVER-E-modul, C3/C6-envsen -> sina kort; tillverkarbilderna finns kvar i listan
  ("picture: ...").
- GPIO-listan och Pinout-fönstret: kryssrutan "all functions" (sparas per fönster) visar alla funktioner för varje
  pinne för ESP32, ESP32-C3 och ESP32-C6: IO MUX-funktionerna (F0, F1, ...: U0TXD, HSPIQ, SD_DATA2, EMAC_TXD3,
  FSPICLK, MTMS ...), ADC/DAC/touch-kanaler, RTC_GPIO / LP_GPIO, XTAL_32K, SENSOR_VP/VN, USB_D-/D+ och C6:ans LP
  UART/I2C. Listan får en kolumn, ritningen hela listan bredvid varje ben (efter användaren inom hakparentes) och blir
  bredare; tooltipen har den alltid. Datat (`www/pinfuncs.js`, `PIN_FUNCS` + `pinFunctions(variant, gpio)`) genereras
  av `tools/gen_pinfuncs.py` från ESP-IDF 5.5.0:s soc-headrar (`io_mux_reg.h`, `adc/dac/touch_sensor/rtc_io_channel.h`)
  plus de analoga pinnar headrarna inte listar, kontrollerat mot Espressifs chip-datablad; ett nytt chip är ett namn
  i skriptet. GPIO-matrisens routing (vilken signal som helst på vilken pinne som helst) listas inte. Testat med
  headless Edge mot .29 (ritningarna DEVKIT V1 och WROOM-32E, listan).
- GPIO-listan / Pinout "all functions": varje funktionsnamn i färgen för sin sort (ADC, DAC, touch, RTC/LP GPIO,
  LP UART/I2C, UART, SPI, SD/SDIO, EMAC, JTAG, USB, klocka/32k-kristall, analog sensor, flash-matning) med en
  förklaring av de sorter som visas; en tabell `FUNC_COLORS` (förklaringstext, färg, regex) överst i `pinout.js`,
  bredvid separatorerna. Testat med headless Edge mot pc_sim (live). Kryssrutan "colors as background" (båda
  fönstren, en inställning): färgen som bakgrund med vit text (etiketter i listan/förklaringen, en rundad rektangel
  bakom varje namn i ritningen, mätt med getBBox, roterad med bottenraden).
- VS Code-tasks för pc_sim (`.vscode/tasks.json`, Terminal > Run Task): "pc_sim: run (live)", "pc_sim: run
  (embedded)", "pc_sim: build + run (live)", "pc_sim: stop"; varje start stänger först en körande simulator,
  arbetskatalog pc_simulation. En pio-build av pc_sim/pc_sim_debug stänger den körande simulatorn när den börjar
  (varje build, även utan ny länkning; inte idedata/clean; `tools/pio_native.py`, bara processen med envets
  exe-sökväg; Windows låser en exe som kör).
- pc_sim GUI-liveläge, valt med startargument (pio-envet `pc_sim` och CMake-bygget): `--www=live` (standard)
  serverar `FrontendFiles/www` direkt från disk (`DALHAL_PC_WWW_DIR` i `pc_simulation/CMakeLists.txt`, annars letad
  uppåt från arbetskatalogen och från exe-filens katalog, t.ex. .pio/build/pc_sim), `--www=embedded` bara de inbakade filerna som på enheten,
  `--www=<katalog>` en annan www-katalog; `--`-flaggor räknas inte som engångstest-argumentet; skrivs ut vid start; `Cache-Control: no-store`, MIME-typ efter filändelse, även nya filer), de inbakade
  filerna bara när en fil saknas. GUI-arbete: starta `test.exe`, öppna `http://127.0.0.1:82/`, ändra, F5; inget
  omköp och ingen flashning. GPIO-fönstren fungerar mot sim:en (den använder esp32dev-pinntabellen, `pinFunctions`
  mappar chipnamnet "PC" till ESP32). Testat med
  headless Edge.

### Ändrat
- `RELAY_LATCHING`: en drivbegäran som inte gör något eftersom målet räknas som nått (feedback-pinnen aktiv, eller
  den låsta positionen från ett tidigare avbrott) loggar en varning med feedback-pinnens nivå, dess aktiva nivå och
  den låsta positionen (`LatchingRelay::logAlreadyThere`); en nådd position loggar hur länge spolen drevs (0-1 ms:
  feedback-avbrottet kom direkt, inte från reläet). Felsökning för värmepumpens enhet, där reläet bara byter läge
  en gång per cfg-inläsning utan timeout. `setup()` driver bara till reset när den inte redan står där (ingen
  varning vid varje cfg-inläsning). Byggt (esp32wroverIE_F8R8), inte testat på enheten.
- `ActiveHigh` för ingångspinnarna i `ACTUATOR` (MinEndStop/MaxEndStop) och `RELAY_LATCHING` (ResetState/SetState)
  är nu true som standard (var false): "aktiv" betyder hög, en pinne som är aktiv när den är låg sätter
  `"ActiveHigh": false`. En cfg som förlitade sig på det gamla standardvärdet utan fältet blir nu inverterad. Dessutom:
  de aktiva nivåerna var inte initierade i klasserna, och en ej ansluten feedback-/ändlägespinne (läst som 0)
  räknades som aktiv med aktiv-låg nivå, så reläet/aktuatorn såg målet som nått och gjorde ingenting; en NC-pinne är
  aldrig aktiv nu.
- `ACTUATOR` och `RELAY_LATCHING` skickar sina fel, varningar och nådda lägen även till WebSocket-klienterna
  (Console-fliken, "Actuator error: ...", "LatchingRelay warning: ..."), inte bara till loggen: motion timeout (vilken
  riktning, timeouten), "already ..., nothing driven" (pinnens nivå, aktiv nivå, låst position), avbrottet som inte
  stoppade drivningen, "... reached after N ms", en skrivning som inte är 0/1. `ACTUATOR` har fått samma
  "already at min/max"-rapport som reläet.
- Typade WebSocket-meddelanden (`src/DALHAL/API/WebSocket/DALHAL_WebSocketEvent.h/.cpp`, alla backends, ovanpå
  `WebSocketAPI::Broadcast`): `WebSocketEvent::Info/Warn/Error(source, msg)` skickar
  `{"type":"log","level":...,"source":...,"msg":...}` (JSON-escapat); Console-loggen visar det som en färgad rad
  "[warn] LatchingRelay: ..." (`logEvent` i log-helpers.js, stilar i main.css). Används av `ACTUATOR`,
  `RELAY_LATCHING`, REGO600:s felrapport, `ThingSpeak` (post misslyckades + http-kod, aldrig URL:en med nyckeln) och
  `BUTTON` (var en chunkad "log entry"-text). Testat i GUI:t med headless Edge (simulerade events).

### Rättat
- pc_sim byggde inte: `Adafruit_SSD1306`-stubben saknade den 4:e `begin`-parametern (`periphBegin`) som SSD1306:s
  SPI-läge använder; tillagd som i det riktiga biblioteket.
- `hal/write/value` stängde sitt JSON-objekt två gånger vid lyckad skrivning (`{"info":"Value written","value":1}}`):
  Console visade "(chunk parse error)". `hal/read/value` skrev `"hex"` utan citattecken (`"hex":0000001A`), ogiltig
  JSON för alla UINT-värden.
- `targets/esp-idf`: en ny eller borttagen källfil kräver inte längre en clean. PlatformIO kör om CMake bara när
  projektets/main:s CMakeLists.txt, sdkconfig(.defaults), dependencies.lock eller ramverket ändrats, så dalhal-
  komponentens globbade källista blev kvar gammal ("undefined reference" till en ny .cpp). Pre-scriptet
  `tools/idf_srcwatch.py` sparar en hash av .cpp/.c/.S-listan under src/ och ports/ i byggkatalogen och tar bort
  CMakeCache.txt när den ändrats: CMake konfigurerar om (sekunder), bara den nya filen kompileras.
- De GPIO som den laddade /hal/cfg.json använder visades aldrig som upptagna i pinout-fönstret (lista och ritning)
  om inte Config-fliken hade filen laddad: `DeviceManager::ParseJSON` rensar valideringens pin-reservationer innan
  devicerna skapas, så enheten visste inte om dem längre. `GPIO_manager` sparar nu vilket item som reserverade
  varje pinne (`SetReserveOwner`, satt per item i `ValidateArrayOfRegistryItems`, uid-sökvägar som "i2c:oled") och
  en ögonblicksbild av den laddade cfg:n (`SnapshotCfgUse`, rensas med devicerna); `hal/meta/gpio` skickar den som
  `"used": {"pin": "uid-sökväg"}`. Fönstret visar den körande cfg:n därifrån, eller editorns fil (även osparade
  ändringar) när Config/System-fliken har en laddad. Byggt (esp32wroverIE_F8R8), inte testat på enhet.
- Fönster: `appwindow.js`, författarens AppWindow från WebScope (flyttbart, storleksändring från alla kanter och
  hörn, z-ordning vid klick, minimering), avskalat (ingen taskbar/fabriker) och utökat med id/width/height/x/y och
  `persistKey` (storlek och placering sparas i webbläsaren). `Modal` (modal.js) är nu en tunn subklass med samma API,
  så WiFi-dialogen och Config-flikens valdialoger använder den oförändrade; kromen (modal.css) använder
  temafärgerna i main.css (även mörkt läge). Pinout-fönstret blev två fönster med egna knappar i verktygsfältet och
  egna storlekar: "📋 GPIO" (listan) och "📌 Pinout" (ritning eller bild); ritningen (SVG, viewBox) och bilderna
  skalar med fönstret. Testat med headless Edge mot .29 (ritningen växte med fönstret).
- Pinout-ritningen: texterna utanför och innanför kortet låg inte i linje med sina ben (olika teckenstorlek med samma
  fasta baslinjeförskjutning). Varje ben är nu en grupp placerad vid benet (translate) med alla texter relativt den
  och vertikalt centrerade (dominant-baseline central), så de håller sig i linje (uppmätt: högst 0,5 px avvikelse);
  texterna utanför ligger längre från kortkanten (~12 px).

## 2026-12-03

### Tillagt
- `tools/pio_save_elf.py` (post:-script i targets/esp-idf och targets/recovery). Efter varje lyckad uppladdning
  sparas ELF-filen, så att en coredump från en enhet kan avkodas med exakt den ELF som körde på den. Sökvägen är
  `secrets/flashed/<ip eller COM-port>/<projekt>_<env>_<tid>_<sha8>.elf`, och `flashed.log` får tid, env,
  ELF-sha256 och git-commit. Varje build lagras en gång i `secrets/flashed/_elf/` (~30 MB), och enhetsfilerna
  är hårda länkar till den. De 5 senaste per projekt/env och enhet sparas, och oanvända builds tas bort.
  sha8 är början på `app_elf_sha256`, som även coredumpen har. secrets/ finns i .gitignore.
- Recovery-migreringen patchar flashstorleken i bootloaderns header när den är mindre än chipet och den nya
  tabellen (en Arduino-bootloader byggd för 4 MB på en 8 MB WROVER). Det är samma sak som `esptool --flash_size`
  gör: storleksfältet i headerns byte 3 ändras och den bifogade SHA256 räknas om (checksumman täcker bara
  segmentdata). Hashen för den gamla bootloadern kontrolleras först. Bara de två sektorer som ändras (0x1000
  och den med hashen) skrivs och läses tillbaka. Om en skrivning misslyckas skrivs originalet tillbaka. Tidigare
  rullade migreringen bara tillbaka (2026-12-02), som på växthusenheten .28 (WROVER,
  `recovery_esp32wroverIE_F8R8`), som kom tillbaka med sin gamla DALHAL. Strömavbrott under de ~100 ms mellan
  radering och skrivning av de sektorerna lämnar ingen bootloader, och då måste bootloadern flashas via serie.
  Görs inte med secure boot eller flash encryption. Parse- och hashlogiken kontrollerades mot en Arduino
  2.0.17-bootloader och IDF-bootloadern (Python). Testad på .28: recovery gick in via OTA (från den gamla
  Arduino-DALHAL) och därefter DALHAL, utan problem.
- Recovery-migreringen, chipets storlek: om chipet inte anger sin storlek i JEDEC-id används recovery-buildens
  storlek (som en serieflashning av den builden skulle göra). I båda fallen kontrollerar sedan ett lästest den
  storlek tabellen behöver. Ett chip ignorerar adressbitarna över sin storlek, så ett mindre chip speglar: på ett
  4 MB-chip ger 0x401000 samma data som 0x1000. Bootloader-sektorn och partitionstabellens sektor jämförs med
  samma offset plus halva storleken, och om båda är lika är chipet mindre. Testet läser bara. Speglingen
  kontrollerades på esp32dev (XMC, JEDEC 20 4016, 4 MB) med esptool: 0x401000/0x801000 = 0x1000, 0x408000/0xC08000
  = 0x8000, medan 0x201000 (inom chipet) skiljer sig.
  För litet eller okänt rullar nu tillbaka till den tidigare DALHAL (tidigare stannade recovery kvar i den gamla
  app-platsen utan att migrera).
- System Info → Chip visar två flashstorlekar: `flash (chip)` läses från själva chipet (JEDEC-id,
  `esp_flash_get_physical_size`), och `flash (header)` är storleken i firmwarens image-header (den storlek den
  är byggd för, `esp_flash_get_size`). De skiljer sig åt för en 4 MB-build på ett 8 MB-chip. I system/info är det
  `flash_size` (nu chipet, tidigare headern) och `flash_size_header`. `Platform::FlashSizeHeader()` har lagts
  till (ESP8266: `ESP.getFlashChipSize()`).

### Rättat
- Cfg-editorn: pinnar med flaggan UART0 (`UARTFLASH`) eller `JTAG` gick inte att välja, de behandlades som
  `Reserved`. De går att använda: på C3/C6 går konsol och JTAG via USB (xiao C3: GPIO 4-7, 20, 21; en manuell cfg
  med dem fungerade). De är nu varningar (`⚠ UART0`, `⚠ JTAG` i pinlistan), bara `Reserved` spärrar.
- HA switch/button: ett kommando från Home Assistant kraschade enheten (null-pekare, `CachedDeviceAccess::
  WriteSimple(this=0x0)` från `HA_Switch::ha_apply`, coredump från hönshusets xiao C3 2026-12-03) när entitetens
  `target` inte hittades när cfg:n laddades: ett okänt uid, eller en enhet längre ned i cfg:n (ett target slås
  upp när entiteten skapas, då finns bara enheter tidigare i arrayen). Den loggar nu ett fel och returnerar
  `DeviceNotFound`. HA_Number kontrollerade redan detta.
- Cfg-editorn, laddordning: firmware skapar posterna på toppnivån i arrayens ordning och slår upp en referens
  när den skapar posten som har den. En använd enhet måste därför ligga tidigare i filen (firmware är
  oförändrad). Vid spara och apply flyttar editorn nu upp använda enheter, före posterna som använder dem.
  Ordningen är stabil: annars flyttas inget. Statusraden säger vad som flyttades, och före sparning varnar
  problemlistan för varje sådan referens. Fel är: en referens in i den egna toppnivåposten (till exempel en
  knapp i en CONTAINER vars `on_press` pekar på ett syskon: den toppnivåposten finns inte i enhetslistan medan
  den skapas), och cirkulära referenser (ingen ordning fungerar). Referenserna är alla `StringUID_Path` (inte de
  in i /sys/cfg.json), med `#funktion` och `[..]`-operander, även i inline-objekt, plus `on_press` för BUTTON
  (en vanlig sträng i schemat). Hönshusets cfg hade `btn` (on_press `omlet`) före `omlet`, så knappen gjorde
  ingenting. Logiken testades i node med den cfg:n, en cykel, en självreferens och en kedja.
  En ny toppnivåpost läggs nu till enligt samma tanke. En enhet som andra kan använda hamnar före den första
  posten vars typ kan referera till enheter (HOMEASSISTANT, BUTTON, en display, en CONTAINER, ...). En post vars
  typ kan referera hamnar sist. Filen läses då som enheter först, sedan deras användare. Om en typ kan referera
  läses ur schemat, inklusive dess barntyper.

## 2026-12-02

### Tillagt
- System Info → Firmware visar recovery i factory: version, byggdatum och byggtid samt ESP-IDF-version från dess
  app-beskrivning (`"recovery"` i system/info). Recoveryns app-version är nu `RECOVERY_VERSION` i
  `main/rc_version.h` (`PROJECT_VER` i dess CMakeLists.txt), inte `git describe`.
- Snabbare uppdateringar via recovery. Appen skrivs med `esp_partition_write` och raderas 64 KB i förväg
  (blockradering) i stället för sektorraderingarna på 4 KB i `esp_ota_write`. `End()` kontrollerar den med
  `esp_image_verify` innan den startas. espota-mottagaren svarar på varje paket innan det skrivs (nästa paket är på
  väg medan flashen skrivs) och använder `TCP_NODELAY`. Ännu inte mätt på hårdvara.
- Rå backup och formatering av LittleFS (ESP-IDF), i System Info → LittleFS. `/fs?op=raw` strömmar hela
  partitionen som den ligger i flash, monterad eller inte, som `littlefs_<sista 6 hex-tecknen av MAC>.bin`. Ett
  filsystem som inte går att montera kan packas upp på en PC (`mklittlefs -u`) och skrivas tillbaka med recovery
  eller esptool. `POST /fs?op=format&confirm=<sista 6 hex-tecknen av MAC>` formaterar. MAC-suffixet stoppar en länk,
  en crawler eller ett anrop till fel enhet, och användaren skriver in det i dialogen. Formateringsknappen laddar
  först ner den råa backupen och formaterar först när den är klar (eller efter en andra fråga om backupen
  misslyckas). LittleFS formateras fortfarande aldrig automatiskt. Files-tabben säger var man ska gå när littlefs
  inte är monterat. Ännu inte testat på hårdvara.

### Rättat
- Byggdatum och byggtid i app-beskrivningen (System Info → recovery, recoveryns /info) stod kvar på ett gammalt
  bygge. Värdet är `__DATE__`/`__TIME__` i ESP-IDF:s `esp_app_desc.c`, som bara kompileras om när dess komponent
  byggs om. `tools/pio_app_desc_time.py` (pre-skript i targets/recovery och targets/esp-idf) tar bort dess objektfil,
  så den kompileras vid varje bygge.
- Att byta till ett `idf_*`- eller `recovery_*`-env i VS Code tog ungefär 2 minuter. IDE:n frågar efter
  IntelliSense-data (`pio run -t __idedata`), och `tools/pio_subproject.py` svarade med ett fullständigt bygge av
  sub-projektet. Nu kör det `__idedata` i sub-projektet (bara CMake-konfigurering) och kopierar dess `idedata.json`,
  så root-envet får också ESP-IDF:s riktiga include-sökvägar. Uppmätt: 6 s för `recovery_esp32dev`, 166 av 169
  include-sökvägar från ESP-IDF.
- Långsam OTA via recovery. Recovery behöll ESP-IDF:s standardläge med WiFi modem sleep (DALHAL stänger av det).
  espota väntar på svar efter varje paket på 1 KB, och med modem sleep kunde varje paket vänta på en DTIM-beacon.
  Recovery sätter nu `WIFI_PS_NONE`. Dessutom lämnar DALHAL över inbjudan till recovery utan att svara, så espota.py
  väntade hela sin `--timeout` (10 s) innan den försökte igen. `tools/pio_espota_timeout.py` (ett post-skript i
  targets/esp-idf och targets/recovery) skickar `--timeout 3`. Ännu inte mätt på hårdvara.
- Recovery-migreringen gjorde en WROVER (.30, 8 MB-chip) obrukbar. Dess Arduino-bootloader var byggd för 4 MB, och
  en IDF-bootloader vägrar en partitionstabell med en partition bortom flashstorleken i sin egen header, så den
  loopade i `SW_RESET`. Själva migreringen med 8 MB-recovery gick igenom (ny tabell, factory byte för byte lika med
  bygget). Migreringen kontrollerade bara den fysiska flashstorleken. Nu läser den också bootloaderns header
  (`CONFIG_BOOTLOADER_OFFSET_IN_FLASH`), och när tabellen inte ryms ändrar den ingenting och gör rollback till den
  DALHAL som laddade upp den (`esp_ota_mark_app_invalid_rollback_and_reboot`). Ännu inte testat på hårdvara.
- Recovery: att ladda upp `recovery.bin` till en enhet som redan har recovery-layouten skulle få enheten att loopa.
  DALHAL lämnar över uppladdningen till recovery, som skriver den till app-sloten. Recovery där såg en giltig app
  (sig själv), satte den som boot-partition och startade om, om och om igen, innan något nätverk. Hittat under
  felsökningen av .30, men det var inte orsaken där. Nu
  vägrar `Update::AppValid` en bild i app-sloten med recoveryns eget projektnamn. En recovery som körs från
  app-sloten med den nya tabellen kopierar sig till factory, raderar otadata och startar om, så den här
  uppladdningen är nu en recovery-uppdatering via nätverket. Ännu inte testat på hårdvara.
- `tools/pio_subproject.py` skickar vidare uploadporten som valts i statusraden i VS Code till sub-projektet
  (`$UPLOAD_PORT`, den läste bara `upload_port` i ini-filen). En upload utan port stoppas, där sub-projektet
  tidigare autodetekterade en serieport (det flashade esp32dev på COM4 i stället för enheten på en IP).

## 2026-12-01

### Tillagt
- Recovery: OTA-migrering från den gamla layouten med två OTA-slots, så ingen serieflashning behövs
  (`main/rc_migrate.cpp`). Byggets partitionstabell bäddas in (`gen_esp32part.py` på byggets CSV i
  `main/CMakeLists.txt`). När tabellen i flash har andra poster kontrollerar recovery flashstorleken, kopierar vid
  behov sig själv från gamla app1 till factory-adressen (gamla app0) och startar om där, raderar sedan otadata,
  skriver och kontrollerar tabellen och startar om i factory. DALHAL laddar upp `recovery.bin` med sin vanliga OTA.
  `CONFIG_SPI_FLASH_DANGEROUS_WRITE_ALLOWED=y` är satt i alla recoveryns sdkconfig. Tabellen görs när CMake konfigurerar, som en C-header (`rc_ptable.h`): PlatformIO:s
  espidf-byggare kör inte custom commands, så `target_add_binary_data` av en genererad fil byggs inte där.
  - Testat på esp32dev 2026-12-02 med den gamla 4 MB-tabellen skriven via serieporten. Med recovery i gamla app0 och
    tom otadata skrevs tabellen om, factory startade och DALHAL kom upp med WiFi, Ethernet och `/sys/cfg.json`. Med
    recovery i gamla app1 och otadata på ota_1 kopierade den sig till 0x10000, startade om, skrev om tabellen och
    startade factory. Tabellen i flash var sedan byte för byte lika med den byggda.
  - Den riktiga fältvägen testades också 2026-12-02. En Arduino 2.0.17-DALHAL (env esp32dev från dde3269, med Arduinos
    IDF 4.4-bootloader och den gamla tabellen) flashades via serieporten, och `recovery.bin` laddades upp med ArduinoOTA
    (espota). Den hamnade i app1, migrerade, och recovery kom upp. ESP-IDF-DALHAL som laddades upp till den startade och
    bekräftade sig (rollback fungerar med den gamla bootloadern).
- Recovery (`targets/recovery`): `POST /wifi` och ett formulär "Save WiFi" på dess sida. Kroppen är
  `<ssid b64url>:<pass b64url>`, samma format som DALHAL:s `wifi/set_b64`, så alla tecken fungerar.
  Inställningarna skrivs till esp_wifi:s NVS-plats som DALHAL läser dem från (bara här skriver recovery
  dem) och den ansluter direkt. Kräver OTA-lösenordet om ett är satt. För en enhet vars WiFi-inställningar
  är borta: anslut till accesspunkten `DALHAL-Recovery-xxxxxx`, spara WiFi, ladda sedan upp eller starta DALHAL.
- Typade referenser i cfg-schemat: `SchemaStringUID_Path` har fått ett valfritt `refType` (vilken item-typ sökvägen
  måste peka på, exporteras som `"refType"`) och GUI-flaggan `Gui::Dropdown` (bit 7). Config-tabben visar ett sådant
  fält som en lista med filens items av den typen (`Dropdown`), annars som autocomplete med bara de items, och
  rapporterar en uid som saknas eller har fel typ som fel ("\"eth\" is a W5500, it must be a SPI").
  Används i `/sys/cfg.json` för `bus` på W5500 och `spi` på SD_SPI.
- Instansgränser i registren: `Registry::Item` har fått `maxCount` (hur många påslagna items av typen en array får
  ha, 0 = obegränsat) och `countGroup` (typer som delar gränsen). `ValidateArrayOfRegistryItems` vägrar fler
  ("2 items of SD, at most 1"), schemaexporten har dem i en ny toppnivå `"limits"`, Config-tabben rapporterar dem och
  lägger inte till eller duplicerar förbi dem. Systemregistret: `SPI` så många som chipet har bussar (ESP32 2,
  C3/C6 1), `SD_SDMMC` + `SD_SPI` tillsammans 1 (grupp "SD"), `W5500` 1. Systemregistret avslutas med
  `Registry::TerminatorItem` (Arduino ESP32-C3 har ingen av typerna, en tom array kompilerar inte).
- SD-itemet i `/sys/cfg.json` är nu två typer: `SD_SDMMC` (`width`, `pullup`; bara ESP32) och `SD_SPI` (`spi`, `cs`,
  `khz`; ESP-IDF), så varje formulär visar och kräver bara sina egna fält (schemats lägen väljs efter vilka fält som
  finns, inte efter ett värde). `auto` är borta: utan SD-item körs autodetekteringen, som förut.
  - Testat på esp32dev: en fil med två W5500 och båda SD-typerna ger båda gränsfelen och standardvärdena; i editorn
    läggs W5500 och SD_SDMMC (efter SD_SPI) inte till, SPI dupliceras en gång, en felaktig referens är ett fel,
    W5500:s bus-lista erbjuder `spi0`; inget sparat (den fungerande filen återställd, editorn omladdad).

- Popup-notiser i frontenden (`notify.js`, `css/notify.css`), som `RED.notify` i Node-RED:
  `notify(msg, type, { fixed, sticky, timeout, onClose })`, typer info/success/warning/error, överst i mitten;
  info/success/warning stänger sig själva, ett fel står kvar tills det eller något annat på sidan klickas, klick
  stänger, max 5 samtidigt; bara ren text (aldrig html). Varje meddelande skrivs också till Console-tabbens logg med
  tid och typ (`[09:59:35 warning] ...`), så det kan läsas och kopieras efteråt. Config-tabben visar en vägrad
  åtgärd både som popup och i sin statusrad, t.ex. ett item som inte läggs till eller dupliceras på grund av en
  instansgräns, med tydligare text: "SD_SDMMC not
  added: this firmware supports at most 1 SD item (SD_SDMMC or SD_SPI) here. Already there: \"sd_spi1\"".
  Firmware-loggen säger samma sak ("too many items: 2 SD items (SD_SDMMC/SD_SPI), this firmware supports at most
  1"): en gräns är vad hårdvaran har (SDMMC-porten, SPI-bussar) eller vad drivern stöder (ett monterat kort, en
  W5500-länk), inte bara hårdvara.
- Config-tabben: ett obligatoriskt referensfält (`StringUID_Path` med `refType`) som är tomt är ett fel ("choose a
  SPI"), ett nytt item får det första itemet av den typen (oftast den enda SPI-bussen).
  - Testat på esp32dev med headless Edge: vägran i popup, statusrad och Console-logg, varningen stängde sig själv,
    ett fel stod kvar till nästa klick på sidan, nya SD_SPI har `spi0`, ett tömt `spi` är ett fel; inget sparat.

- Config-tabbens statusrad: ett fel har en röd rund ikon med kryss, röd fet text och en röd linje ovanför raden,
  en varning ett gult "!" och gul text (det var en prick på 6 px och grå text, ett fel syntes inte).

- System-tabb: `/sys/cfg.json` har en egen huvudtabb (i stället för Config-tabbens filväljare), samma editorsida
  (`tabs.js`: en tabb kan visa en annan tabbs sida, `config.js` laddas en gång). Båda filerna behåller sitt
  tillstånd, även osparade ändringar och valt item, när den andra tabben visas; en tabb med osparade ändringar får
  en röd prick. Filerna kontrolleras mot varandra med tillståndet i editorn: i `/hal/cfg.json` är en pinne från
  `/sys/cfg.json` ett fel, även när den inte är sparad än ("GPIO 32 is locked at boot by W5500 \"eth\", not saved
  yet"), i `/sys/cfg.json` är en pinne som `/hal/cfg.json` använder en varning ("that device would not start");
  `/sys/cfg.json` laddas i bakgrunden för det. Att spara `/hal/cfg.json` när `/sys/cfg.json` har osparade ändringar
  öppnar en dialog: "Save both" (apply: "Save both + restart", enheten kan kontrollera DALHAL-cfg mot den nya
  systemcfg först efter en omstart) eller Cancel. Djuplänkar `#system=uid` som `#config=uid`.
  - Testat på esp32dev med headless Edge: båda kontrollerna med osparade värden, den röda pricken, dialogen
    (Cancel), System-tabben hade kvar sin ändring efter att Config-tabben visats; inget sparat (samma md5 på båda
    filerna). Inte testat på enheten: själva "Save both" (det skulle skriva om /hal/cfg.json).

- Systembussar för `/hal/cfg.json` (steg 1-3): `/sys/cfg.json` har fått typen `I2C` (`bus`, `sda`, `scl`, `freq`;
  en per port: ESP32 2, C3/C6 1). `I2C`-noden i `/hal/cfg.json` har nu två lägen: "own pins" (`sckpin`/`sdapin`, som
  förut) och "system bus" (`"sys": <uid för ett I2C-item i /sys/cfg.json>`, då inga `freq`/`busindex`, inga pinnar
  reserveras, bussen lånas och raderas aldrig av noden, `I2C_Master::ownsBus`). Att välja en systembuss är beslutet
  att dela den (en första version hade även en `"shared"`-flagga på systembussen, borttagen igen: den var bara ett
  extra steg). `SchemaStringUID_Path` har fått `refFile` ("sys", exporteras som `"refFile"`): Config-tabben listar
  System-tabbens bussar (även osparade) och rapporterar en tom, saknad eller felaktig buss. Firmware kontrollerar
  samma sak när noden skapas (`FindSystemI2CBus`); på ESP8266 är systemläget ett fel (ingen systemcfg).
  - Testat på esp32dev: I2C-noden i /hal/cfg.json bytt till systembussen `i2c1` (21/22) i Config- och System-tabben
    med "Save both + restart" (av användaren): noden rapporterar `"bus":"system (/sys/cfg.json)"`, dess SSD1306 och
    PCF8574 skapas, 21/22 låsta av "I2C bus"; läget own pins laddas som förut; editorfallen testade med headless Edge
    (inget sparat). Inte byggt: Arduino-envs.
- SPI-nod för `/hal/cfg.json` (steg 4, ESP32-familjen): typen `SPI` med lägena "own pins" (`sck`, `mosi`, `miso`
  valfri, `busindex`) och "system bus" (`"sys": <uid för ett SPI-item i /sys/cfg.json>`, ESP-IDF), dess devicer i
  `items` (registret `ROOT.SPI_Master`). Första devicen: `SSD1306` i SPI-läge (`Display_SSD1306_SPI`: `cs`, `dc`,
  `rst` valfri, `mhz` 1-10 standard 8, samma element som på I2C). ESP-IDF: `ports/esp-idf/SPI` är nu en riktig
  `SPIClass` (en `spi_master`-device utan hårdvaru-CS på en buss från `Drivers::SPI_Bus`, transaktioner tar bussen,
  `SPI_HAS_TRANSACTION`), `Drivers::SPI_Bus::Close` med användarräknare (en delad systembuss förblir öppen).
  - Testat på esp32dev: bygger och startar, enhetens schema har SPI-noden och dess SSD1306. Inte testat än: en
    display på SPI (hårdvara). Inte byggt: Arduino-envs.
- Minimalt ESP8266-bygge `esp01_1m_minimal` (1 MB smarta pluggar, `eagle.flash.1m64.ld`): byggflaggan
  `DALHAL_MINIMAL` (bara DIN, DOUT, BUTTON, HOMEASSISTANT i registret, ingen script-motor: kommandona
  `hal/scripts/...` och anropen till `ScriptEngine` utelämnas, `build_src_filter` kompilerar inte
  `DALHAL/ScriptEngine/` och `DALHAL/Devices/Script/`; ingen bootdisplay `USE_DISPLAY`, som körde `Wire.begin(4, 5)`,
  ofta relä-/knappinnar på en plugg) och `DALHAL_NO_EMBEDDED_FRONTEND` (inga GUI-filer i firmware, -65 KB). Storlek
  532 844 byte (esp12e med allt: 722 KB). Vanlig OTA på 1 MB kräver <= ~470 KB, Arduino-ESP8266-plattformen ensam
  (SDK, kärna, lwIP, AsyncWebServer) är ~340 KB: en 1 MB-plugg behöver också en uppdaterarplats (planerad, efter
  ESP32-varianten).
- Recovery-uppdaterare (`targets/recovery`, ESP32-familjen, första version, inte flashad än): en minimal ESP-IDF-app
  i `factory`-partitionen som tar emot ny DALHAL-firmware (HTTP `POST /update` med uppladdningssida, espota på UDP
  3232) och skriver den till den enda app-partitionen. Ny layout `partitions_recovery_32mbit.csv`: factory 768 KB,
  app 2.125 MB (var 2 x 1.44 MB); nvs/otadata/coredump/spiffs ligger kvar på samma ställen. WiFi använder
  uppgifterna som esp_wifi sparat åt DALHAL; W5500, statisk adress, hostname, lösenord och timeout kommer från NVS
  `recovery`. Den stannar bara när DALHAL bett om det (`req` = 1) eller appen är ogiltig, annars startar den appen
  direkt (serieflash skriver en tom otadata, som startar factory). Accesspunkt `DALHAL-Recovery-xxxxxx` efter 60 s
  utan nätverk, tillbaka till appen efter 10 min utan uppdatering. Storlekar: ESP32 595 KB, C3 613 KB, C6 695 KB
  (byggda). DALHAL-sidan (`system/update`, NVS-inställningar, rollback) är inte gjord än, se
  `targets/recovery/README.md`. Envs: `targets/esp-idf` `esp32dev_recovery` (nya layouten, appen laddas upp till
  0xD0000), rotens `platformio.ini` `recovery_esp32dev`/`_esp32c3`/`_esp32c6` (bygger uppdateraren via
  `tools/pio_recovery.py`).
  - Testat på esp32dev (.29): uppdateraren flashad via serieport (bootloader + tabell + factory), den startade med
    WiFi-uppgifterna som DALHAL sparat (samma IP), DALHAL uppladdad genom den med `curl --data-binary` (1.25 MB på
    20.9 s, ~60 KB/s), DALHAL startade från 0xD0000 med LittleFS-datan intakt (/sys/cfg.json, 25 devicer, W5500
    och WiFi uppe).
- System Info-flik i webb-GUI:t (`sysinfo.js`, `css/sysinfo.css`): `system/info` som paneler (Build, Chip,
  Firmware, Runtime, LittleFS), uppdateras var 5:e s medan den visas; webbläsaren minns senaste bygget den sett och
  markerar ett nytt. `system/info` har fått `build` (version, datum, tid, env, git-commit, git_dirty), och på ESP32
  `sdk`, `chip_revision` ("v1.0"), `cores`, `mac`, `partition` (label, offset, storlek, recovery_layout), `cpu_mhz`;
  på ESP8266 `sdk`, `mac`, `sketch_size`, `free_sketch_space`. `tools/gen_buildinfo.py` (pre-script i båda
  platformio.ini) skriver `src/BUILD_INFO_Generated.h` (gitignorerad) före varje bygge, bara `Info.cpp`
  inkluderar den (`__DATE__`/`__TIME__` utan den). Testat på esp32dev (headless Edge, bara den fliken).
- Recovery-uppdateraren, DALHAL-sidan (steg 2, ESP-IDF, `src/System/RecoveryUpdater.cpp`): `system/update` (och en
  knapp i System Info-fliken, bara med recovery-layouten) sätter NVS `recovery`/`req`, gör factory till
  bootpartition och startar om; en espota-inbjudan till appen gör samma sak (`ArduinoOTA::onInvitation`-kroken i
  IDF-porten, uppdateraren svarar på espota.py:s nästa försök), även i failsafe-läget efter en krasch. Vid boot
  skrivs W5500-kopplingen och den statiska adressen till NVS `recovery` (`EthW5500Link::GetConfig`), så
  uppdateraren har Ethernet också. Rollback påslaget (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`, båda projekten): en
  ny app bekräftar sig när dess nätverk är uppe (`RecoveryUpdater::ConfirmApp`), startas den om innan dess startar
  bootloadern uppdateraren.
  - Testat på esp32dev (.29): `system/update` -> uppdateraren med WiFi .29 och W5500 .195; `espota.py` mot appen
    -> omstart, uppdateraren tog nästa inbjudan, 1.26 MB, ny app uppe, 37 s totalt; rollback: den nya appen
    återställd 0.3 s efter att den laddats -> "invalid (rolled back)", uppdateraren stannar; uppladdad igen ->
    "confirmed (reachable)", en reset behåller appen.

### Rättat
- Recovery-uppdateraren: idle-timeouten ("no update for 600 s") löste ut direkt efter en espota-överföring
  (loopen tog tiden före den blockerande överföringen, den osignerade skillnaden mot den nyare aktiviteten slog
  runt); vid en HTTP-uppladdning (annan task) kunde den ha startat den gamla appen efter en misslyckad uppladdning.
  Tiden tas efter överföringen och jämförs signerat.
- Den första bootloadern med rollback var ingen: PlatformIO bygger inte om bootloadern när sdkconfig.defaults
  ändras, bootloader-bygget måste tas bort.

### Borttaget
- Arduino-ESP32-envsen i rotens `platformio.ini` (esp32dev, esp32wroverIE_F8R8, seeed_xiao_esp32c3,
  waveshare_esp32c3_zero) och det avstängda pioarduino-W5500-envet: ESP32-familjen byggs nu bara på ESP-IDF
  (`targets/esp-idf`), roten har `idf_<board>`- och `recovery_<board>`-envs som bygger delprojekten
  (`tools/pio_subproject.py`, ersätter `tools/pio_recovery.py`), `default_envs = idf_esp32dev`. Roten behåller
  ESP8266 och pc_sim. `targets/esp-idf`: alla envs har recovery-layouten (`[env]`: tabell, app-partition,
  upload-offset 0xD0000), `esp32dev_recovery` blev `esp32dev`, `esp32dev_w5500` är borta (W5500 via
  `/sys/cfg.json`; byggflaggorna finns som utkommenterad exempelrad i varje env). Nytt env `esp32wroverIE_F8R8`
  (även i `targets/recovery`): `partitions_recovery_64mbit.csv` (app 5.06 MB på 0xD0000, LittleFS 2 MB på
  0x600000, flyttad: säkerhetskopiera datan), `sdkconfig.defaults.f8r8` (8 MB flash, PSRAM) via
  `-DSDKCONFIG_DEFAULTS`, byggt: 1.29 MB = 24.4 %. `targets/recovery` har fått en `.gitignore` (dess genererade
  sdkconfig.<env> var committade) och envsen `esp32wroverIE_F8R8`, `waveshare_esp32c3_zero`. Används inte längre av
  något env: `partitions_32mbit.csv`, `partitions_64mbit.csv` och rotens `sdkconfig.defaults` (Arduino-ESP32).
- Serieuppladdning med recovery-layouten skrev DALHAL till 0x10000 över uppdateraren: espidf-buildern tar
  standard-bootpartitionen (factory) som app-offset och ignorerar `board_upload.offset_address`. Post-scriptet
  `tools/pio_app_offset.py` (`custom_app_offset = 0xD0000`) sätter den och skriver ut vad som skrivs.
- Config-tabben: "load" frågade inte innan osparade ändringar kastades (klickeventet togs som `force`), och
  statusraden behöll ett gammalt fel efter att ett item lagts till.

## 2026-11-30

### Tillagt
- Config-tabben redigerar även `/sys/cfg.json`: ett filval (`/hal/cfg.json` | `/sys/cfg.json (system)`), samma
  editor med schemat för `SystemRegistry` (nytt kommando `hal/meta/reg/syscfgschema`; `cfgSchema.js` är nu en
  fabrik, `CfgSchema.create(cmd)`, Import/Export-tabben behåller DALHAL-instansen). Systemcfg läses bara vid boot,
  så "apply" är "save + restart": efter omstarten visar tabben läget för varje item (nytt kommando `system/syscfg`:
  SPI open, W5500 up + IP, SD mounted). I `/hal/cfg.json` är en pinne som systemcfg låst ett fel ("GPIO 5 is locked
  at boot by W5500 (/sys/cfg.json)") och märkt 🔒 i pinnlistan. Spara/apply vägras när schemat eller filen inte
  kunde läsas (ingen skrivning av en okontrollerad eller tom cfg).
  - Testat på esp32dev med headless Edge: byte till systemfilen, formuläret för W5500-itemet, en CS på SCK-pinnen
    visas som krock, save + restart visar `SPI spi0: open`, `W5500 eth: up 192.168.50.195`, den låsta GPIO5 i
    DALHAL-cfg (ändrad bara i webbläsaren); `/hal/cfg.json` har samma md5.
- Systemkonfiguration `/sys/cfg.json`, steg 1 ([SYSTEM_CONFIG.md](SYSTEM_CONFIG.md)), `src/DALHAL/Devices/System`:
  läses vid boot efter LittleFS och före nätverket och `/hal/cfg.json` (`DALHAL::SystemConfig::Load` i `App`).
  En array av items som `/hal/cfg.json`, validerad med samma JsonSchema-system mot ett eget `SystemRegistry`;
  items är `Device`-objekt i en egen lista. Typer: `SPI` (en buss, `Drivers::SPI_Bus`, ESP-IDF), `SD`
  (`auto`/`sdmmc`/på en SPI-buss), `W5500` (på en SPI-buss, delad med SD-kortet, egen CS). En saknad eller trasig
  fil loggas och standardvärdena används (SD-autodetektering, W5500-byggflaggor); failsafe läser den inte.
  - Pinnar: reserveras `DYNAMIC` under valideringen (krockar inom filen hittas), itemet tar över dem med
    `ReserveSystemPin` när det skapas (ägare "SPI bus", "W5500", "SD card"), resten rensas, så temporära items inte
    blockerar `/hal/cfg.json`. `GPIO_manager::IsPinFree`: SD-autodetekteringen lämnar pinnar som systemcfg använder
    ifred, 4-bit SDMMC faller tillbaka till 1-bit när D1..D3 används.
  - `Drivers::SD_Card::Config` / `Begin(cfg)` (byggflaggor: `DefaultConfig()`), `Drivers::SPI_Bus` (ESP-IDF: öppnar
    en buss en gång, delar den med samma pinnar, andra pinnar är fel), `EthW5500Link::Config` / `Configure()`
    (byggflaggor: `ConfigureFromBuildFlags()`, används av `Network::Begin` och failsafe).
  - W5500-stödet är en byggflagga, `DALHAL_NET_W5500_SUPPORT`, påslagen som standard på ESP-IDF (ESP32-familjen),
    så en firmware fungerar med eller utan W5500; `=0` tar bort det. ESP-IDF esp32dev 1341 KB (89,0 %, +61 KB).
  - Testat på esp32dev (vanliga `esp32dev`-envet, utan W5500-flaggor): utan filen bara WiFi; med SPI + W5500 i
    `/sys/cfg.json` startar W5500 och får adress, `hal/meta/gpio` visar de låsta pinnarna
    (`{"4":"W5500","5":"W5500","18":"SPI bus","19":"SPI bus","23":"SPI bus"}`), `/hal/cfg.json` laddas utan fel
    (25 devicer), /fs-testet 19/19 över Ethernet; en pinnkrock i filen (W5500:s CS på SCK-pinnen) rapporteras och
    standardvärdena används.
  - Byggen: Arduino esp32dev 95,9 %, esp12e 68,4 %, ESP-IDF C3 (xiao) 94,1 %, C6 (zero) 96,1 % av app-partitionen
    på 1,44 MB (C3/C6 får FAT/SDSPI och W5500-drivaren för första gången). C6 har ~58 KB kvar:
    `DALHAL_NET_W5500_SUPPORT=0` per env sparar ~45 KB, större app-partitioner är den varaktiga lösningen.
- ESP-IDF-storlek: firmwaren hade ~800 diagnostiksträngar från ESP-IDF självt (ett meddelande för varje
  `ESP_RETURN_ON_*`/`ESP_GOTO_ON_*`-kontroll, uttryck + filsökväg för varje assert), varje ny drivrutin (FAT, SD,
  SPI, Ethernet) gav fler. `sdkconfig.defaults`: `CONFIG_COMPILER_OPTIMIZATION_CHECKS_SILENT`,
  `CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_SILENT` (kontrollerna och asserts finns kvar: felkoder, abort med
  backtrace och coredump, bara texterna försvinner) och `CONFIG_ESP_WIFI_ENTERPRISE_SUPPORT=n` (EAP, används inte).
  C6 96,1 % -> 87,9 % (-123 KB), esp32dev 89,0 % -> 82,1 % (-104 KB), nu mindre än före SD och W5500. Testat på
  esp32dev: systemcfg, W5500, WiFi, 25 devicer, /fs-testet 19/19.
- W5500 Ethernet på ESP-IDF (`src/System/Network/Links/EthW5500Link_ESPIDF.cpp`): esp_eth:s W5500-drivare (rå MAC)
  på spi_master med eget esp_netif, samma `EthW5500Link`-API och byggflaggor som Arduino 3.x-versionen
  (nu `EthW5500Link.cpp` bara för Arduino-backenden). MAC från eFuse-intervallet för Ethernet, interrupt eller pollning
  (`DALHAL_ETH_W5500_IRQ=-1`), statisk reserv-IP när DHCP inte svarar, pinnarna låses i GPIO-managern
  (ägare "W5500"), en SPI-buss som SD-kortet redan öppnat på samma host delas. `CONFIG_ETH_SPI_ETHERNET_W5500=y`,
  `esp_eth` i komponenten. Nytt env `esp32dev_w5500` i `targets/esp-idf` (W5500 + WiFi, VSPI-pinnar som platshållare).
  Länk upp/ner och fått/förlorat IP loggas (`[ETH] link up`, `[ETH] got IP ...`). `EthW5500Link::Begin` väntar inte
  (Arduino 3.x-versionen väntar upp till 13 s): `Network::Begin` startar alla länkar och väntar på den första som får
  IP, högst WiFi:s STA-timeout (8 s) (`WiFiConnectionManager::WaitForConnectionUntilTimeout` fick en
  stopEarly-callback), så cfg (HomeAssistant-discovery) hittar ett fungerande nät vid boot; den andra länken fortsätter
  i bakgrunden. Länkändringar senare ger Up/Down (`Network::Loop`), som (om)startar nätverkstjänsterna, även efter
  att kabeln varit borta. En modul som inte svarar vid boot
  (ej inkopplad, ingen ström) provas igen var 10:e sekund, dess pinnar låses vid boot ändå.
  - Testat på esp32dev med en riktig W5500-modul (VSPI 18/19/23, CS 5, INT 4, ingen RST): länk upp, DHCP-adress,
    WiFi ansluten parallellt, /fs-testet 19/19 över Ethernet, cfg laddas utan fel (25 devicer), kabeln utdragen
    och isatt under drift: Ethernet-adressen fungerar igen. Omförsöket för en saknad modul är inte testat.
    Flash 1325 KB (87,9 %), W5500-länken kostar ~45 KB.
- Design av systemkonfigurationen `/sys/cfg.json` ([SYSTEM_CONFIG.md](SYSTEM_CONFIG.md), inte implementerad än):
  SD-kort, bussar, W5500 och en bootdisplay sätts upp före DALHAL, `/hal/cfg.json` oförändrad. Temporära
  boot-enheter reserverar sina pinnar som `DYNAMIC`, så valideringen av `/hal/cfg.json` frigör dem; permanenta låser
  sina med `ReserveSystemPin`. Bootdisplayen behåller sitt sista innehåll vid boot-slut om inte `onBootEnd` säger
  annat. Samma JsonSchema-system och Config-tabb-editor som `/hal/cfg.json`.
- `/failsafe/`: den inbyggda frontenden, som en LittleFS `/api/`-override inte kan dölja (båda backends,
  `WebSocketAPI::GetAnyFile_Handler` / `FileHandler` i ports/esp-idf). När en egen `/api/index.html` förstör
  huvudsidan ger `http://<ip>/failsafe/` fortfarande Files-tabben för att rätta det. `/failsafe` omdirigeras till
  `/failsafe/` (sidan laddar sina filer relativt sin mapp), bara inbyggda filer finns där (annars 404, ingen
  LittleFS-reserv), `/failsafexyz` är inte failsafe.
  - Testat på esp32dev med båda firmwarena med en egen test-`/api/index.html` (borttagen efteråt): `/` ger
    overriden, `/failsafe/` med main.js och css den inbyggda frontenden, 404 för okända filer; samma md5.

### Rättat
- SD-kortets autodetektering (`Drivers::SD_Card`): en DHT-sensor på GPIO2 (dess pull-up på SDMMC D0) togs för en
  SD-plats, monteringsförsöket drev då CLK/CMD (GPIO14/15, GPIO15 var en TX433-utgång) vid boot. Proben kräver nu
  pull-up på både D0 och CMD, som varje SD-plats har. Testat: "SD: no SDMMC slot" med DHT:n på GPIO2.

## 2026-11-29

### Tillagt
- ESP32-C6 på ESP-IDF: env `waveshare_esp32c6_zero` i `targets/esp-idf/platformio.ini` (board esp32-c6-devkitc-1,
  4 MB flash, samma partitionstabell och samma låsta ESP-IDF 5.5-plattform som esp32dev). Bygger, inte kört på
  hårdvara än. CMake-bygget väljer redan `DALHAL_BOARD=waveshare_esp32c6_zero` utifrån `IDF_TARGET`.
  - Env:et med samma namn i rotens `platformio.ini` (`framework = espidf`) kan inte bygga: `platform =
    espressif32` utan version löses upp till en gammal plattform med ESP-IDF 4.4.8, som saknar ESP32-C6
    (`KeyError: 'toolchain-xtensa-esp32c6'`), och den bygger rotprojektet (Arduino), inte `targets/esp-idf`.
    Borttaget; en kommentar på dess plats pekar på `targets/esp-idf`. I VS Code är `targets/esp-idf` ett eget
    PlatformIO-projekt (lägg till mappen i arbetsytan för att få dess env:er i env-väljaren).
- ESP32-C3 på ESP-IDF: env:erna `seeed_xiao_esp32c3` (COM8) och `waveshare_esp32c3_zero` (board
  esp32-c3-devkitm-1, OTA till 192.168.50.26 som Arduino-env:et) i `targets/esp-idf/platformio.ini`, 4 MB flash,
  samma partitionstabell. Båda är `IDF_TARGET` esp32c3, så board-define:n (GPIO-lista, heartbeat-LED) skickas per
  env med `board_build.cmake_extra_args = -DDALHAL_BOARD=...`. Inga kodändringar behövdes: drivrutinerna tar antal
  portar och kanaler från SOC-caps (2 UART, 1 I2C, 2 RMT TX). Båda bygger (1293 KB, 85,8 % av app0, RAM 12,3 %),
  inte körda på hårdvara än.
- THINGSPEAK på ESP-IDF: `ports/esp-idf/HTTPClient`, den del av Arduinos HTTPClient som DALHAL använder
  (`begin(client, url)`, `setTimeout`, `addHeader`, `GET`, `POST`, `getString`, `end`) på `WiFiClient`-porten (ett
  vanligt lwIP-socket, så den fungerar även över en Ethernet-länk). HTTP/1.0-requests: servern stänger anslutningen
  efter svaret och svarar aldrig chunked; bodyn begränsas till 4 KB. Bara http://, som förut (Arduino-env:erna
  använder också WiFiClient utan TLS). Device-koden är oförändrad, den registreras nu på alla backends.
  - Inte `esp_http_client`: den går alltid via `transport_ssl`/esp-tls och länkar in mbedtls, även för http:// och
    med `CONFIG_ESP_HTTP_CLIENT_ENABLE_HTTPS` avstängd (provat: 1294 KB i stället för 1224 KB). Med den egna
    klienten kostar ThingSpeak 5 KB: esp32dev 1219 -> 1224 KB (81,2 %).
  - Bygger; inte testad på hårdvara: ts1 är avstängd i enhetens cfg.
  - REST_VAR/REST_CMD registreras fortfarande inte (föråldrade, bortkommenterade i registret); en senare utgående
    REST-device kan använda samma HTTPClient.

- Core dump på ESP-IDF (den var avstängd: `CONFIG_ESP_COREDUMP_ENABLE_TO_NONE`): `CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH`
  (ELF-format) i `sdkconfig.defaults`, partitionen `coredump` fanns redan i `partitions_32mbit.csv`. Efter en krasch
  kopierar `App_ESPIDF.cpp` dumpen till `/last_core.dump` före failsafe: bara en giltig image
  (`esp_core_dump_image_check`), med sin verkliga storlek (16 KB här, inte partitionens 128 KB), sedan raderas den i
  flash. Hur den avkodas: `targets/esp-idf/README.md`. +14,5 KB flash.
  - Testat på esp32dev med en avsiktlig krasch (`system/EnterRecoveryMode` = `abort()`), ESP-IDF- och
    Arduino-firmware: dumpen sparades, hämtades via `/fs` och avkodades med `esp-coredump` + gdb: orsaken, den
    kraschade tasken (`httpd` / `async_tcp`), stacken ner till `DALHAL::WsHandler` / `WebSocketAPI::onWsEvent` med
    fil och rad, alla tasks. Arduino kopierar hela partitionen på 128 KB och raderar den inte (oförändrat).
    Testdumparna togs bort efteråt, cfg.json och skripten har samma md5.
- SD-kort, hittas vid boot (`src/DALHAL/Drivers/SD`, Arduino ESP32 och ESP-IDF), monteras på `/sd`:
  `sd`-filsystemet i Files-tabben (`/fs?fs=sd`, nu även på ESP-IDF) och `/StartTimes.log` vid varje nätverk upp
  (i App, så på båda backends). Inget cfg.json-item: kortet är board-hårdvara. `Drivers::SD_Card::Detect()` körs
  efter LittleFS och före cfg:
  - SDMMC (ESP32, fasta pinnar CLK 14, CMD 15, D0 2, D1 4, D2 12, D3 13): bara när D0 har en extern pull-up
    (laddas ur med den interna pull-downen och läses sedan flytande), så inget drivs på ett kort utan plats;
    4-bit först, sedan 1-bit.
  - SPI bara med byggflaggan `DALHAL_SD_SPI_CS`, på chipets dedikerade SPI-pinnar (ESP32 VSPI 18/19/23,
    C3/C6 FSPI 6/2/7) för full hastighet, andra pinnar med `DALHAL_SD_SPI_SCK/MISO/MOSI`.
  - Board-flaggor: `DALHAL_SD_DISABLE`, `DALHAL_SD_SDMMC_PULLUP_PIN` (en GPIO som matar pull-upparna),
    `DALHAL_SD_SDMMC_MAX_WIDTH`, `DALHAL_SD_SPI_KHZ`. På ESP-IDF ges de med
    `board_build.cmake_extra_args = -DDALHAL_DEFINES=...` (nytt, `components/dalhal/CMakeLists.txt`).
  - Formateras aldrig (kortet kan ha data). ESP-IDF: FAT med långa filnamn (`CONFIG_FATFS_LFN_HEAP`).
- GPIO-managern: pinnar som låses vid boot (`ReserveSystemPin`, `SYSTEM_RESERVED`), SD-kortet låser sina pinnar
  med den. De ligger kvar över cfg-omladdningar, tri-statas inte, en cfg.json-device som använder en får "pin locked
  at boot by: SD card, GPIO n", och GPIO-listan (`GPIO_manager::GetList`) har dem i `"locked": {"pin": "ägare"}`.
- ESP-IDF:s LittleFS-port: `VfsFS`, POSIX/VFS-delen av `LittleFSFS` (File, open, mkdir, rename, ...), delas med
  SD-kortets FAT; `FS_Json::FsType` är `VfsFS` på ESP-IDF. FS_Json-storlekar är 64 bit (kort > 4 GB).
  - Ersätter `InitSD_MMC()` (System.cpp, bortkommenterad i main.cpp, GPIO23 -> GPIO2 på ett visst kort) och
    `SD_MMC` i main.cpp. Flash: ESP-IDF esp32dev +55 KB (85,0 %), Arduino esp32dev +56 KB (95,6 %, SD_MMC var
    länkad men startades aldrig innan), C3/C6 utan SDMMC oförändrade om inte SPI slås på (C3 med SPI 91,5 %).
  - Testat på esp32dev (192.168.50.29), båda firmwarena: den har ingen SD-plats på SDMMC-pinnarna (GPIO15 = TX433,
    GPIO23 = DHT i dess cfg), "SD: no SDMMC slot", inget drivs, `fs=sd` svarar "not mounted", cfg laddas utan fel,
    /fs-testet 19/19, samma md5. Inte testat med kort än. Byggen: ESP-IDF esp32dev, C3 (även med
    `DALHAL_SD_SPI_CS`), C6, Arduino esp32dev (även med SPI), esp12e.

### Rättat
- ESP-IDF kunde inte längre montera LittleFS (`Invalid version v2.1 != v2.0`, bara i serieloggen; inga data
  förlorade, ESP-IDF monterar med `begin(false)`): den officiella Arduino-ESP32 2.0.17 från den rena
  PlatformIO-installationen skriver LittleFS disk-version 2.1, den inofficiella kärnan innan skrev 2.0, som
  `sdkconfig.defaults` var låst till. Nu `CONFIG_LITTLEFS_DISK_VERSION_2_1` (med `MULTIVERSION`, så ett
  2.0-filsystem fortfarande monteras). De genererade `sdkconfig.<env>`-filerna togs bort för att få med det.
  Testat på esp32dev: ESP-IDF och sedan Arduino igen på samma filsystem, 26 devicer, inga fel, samma md5.
- WiFi gick till portal-AP:t fast anslutningen höll på att lyckas: routern nekade första associationen efter
  snabba omstarter, omförsöket associerade vid ~8,3 s och DHCP gav IP vid ~9,4 s, efter STA-timeouten på 8 s.
  `WiFiConnectionManager` väntar nu upp till en timeout till medan länken är uppe och bara IP saknas (ESP-IDF:
  ny `WiFi.isLinkUp()` från `WIFI_EVENT_STA_CONNECTED`; Arduino ESP32: `STA_CONNECTED_BIT`; ESP8266 oförändrad).
  Ett nät som verkligen är borta ger fortfarande AP:t efter 8 s.
- Task-watchdog "IDLE0 did not reset" medan WiFi ansluter (ESP-IDF): `WaitForConnectionUntilTimeout()` snurrade
  med `yield()`, som aldrig låter idle-tasken köra (ESP-IDF:s main-task kör på kärna 0, där IDLE0 bevakas;
  Arduinos loopTask är på kärna 1). Nu `delay(1)`.
- ESP-IDF varnade `handler /fs ... already registered` vid varje nätverk upp: `FS_Http::setup()` lägger nu till
  routen en gång per server.
  - Testat på esp32dev (ESP-IDF) med nekad första association: STA_CONNECTED, ingen watchdog, /fs-testet
    19/19, samma md5. Arduino esp32dev och esp12e bygger.

### Ändrat
- En route för filsystemen: `/fs?op=mounts|list|get|put|delete|mkdir|rename&fs=..&path=..` (rename
  `&from=..&to=..`) i stället för de sju `/fs/mounts`, `/fs/list`, `/fs/file` (GET/PUT/DELETE), `/fs/mkdir`,
  `/fs/rename`, på båda backends (`src/System/FS_Http.cpp`, `ports/esp-idf/FS_Http`). Alla op utom uppladdningen
  fungerar med GET, så en fil kan döpas om eller tas bort från webbläsarens adressfält, t.ex. en trasig
  `/api/index.html`-override som döljer frontenden:
  `http://<ip>/fs?op=rename&from=/api/index.html&to=/api/index.html.bak`. Utan `op` avgör metoden
  (GET = get, PUT/POST = put, DELETE = delete), GET på en mapp ger dess listning; `op=put` med GET nekas
  (405, en länk får aldrig tömma en fil), en okänd op svarar med användningen. En handler i stället för sju:
  mindre heap på Arduino, 1 i stället för 7 av de 16 `max_uri_handlers` på ESP-IDF. ESPAsyncWebServer ger även
  `/fs/...` till `/fs`-handlern, den svarar 404 där som ESP-IDF. Frontenden (Files, Config, Scripts, Transfer)
  använder den nya formen.
  - Testat på esp32dev med båda firmwarena (19 kontroller: alla op, GET/PUT/POST/DELETE, 405, 400, mapplistning,
    gamla routes borta), bara i en egen mapp `/fsoptest`; cfg.json och skripten har samma md5.
- En firmware-kärna för alla targets: `src/App/App.cpp` (`App::Setup()`, `App::Loop()`) har startordningen,
  nätverkstjänsterna (WebSocket, NTP, OTA, Scheduler med sin funktionslista, webbservern) och huvudloopen;
  startpunkterna är tunna: `src/main.cpp` (Arduino: `setup()`/`loop()`) och `targets/esp-idf/main/app_main.cpp`
  (`App::Setup(); while (true) { App::Loop(); vTaskDelay(1); }`). Förut var de två main-filerna separata kopior som
  måste hållas i synk.
  - Det som skiljer per backend är `App::Backend` (`App_Arduino.cpp`, `App_ESPIDF.cpp`): failsafe efter en krasch,
    monteringen av LittleFS, webbroutes, webbservern när nätverket kommer upp. ESP-IDF:s failsafe flyttades dit från
    `targets/esp-idf/main/failsafe.cpp`; kopieringen av core dump för ESP32 Arduino ligger i `App_Arduino.cpp`.
  - Tillägg per target körs från `App::Hooks` (`afterCrashCheck`, `onNetworkUp`), så en krasch går fortfarande till
    failsafe före allt annat. Arduinos startpunkt behåller sina tillägg oförändrade: debugkonsolen, OTA:s
    logg-callbacks, WiFi-status på bootdisplayen (`USE_DISPLAY`), starttidsloggen på SD-kortet.
  - ESP-IDF får det som bara Arduino-main hade: Schedulerns funktionslista (`ntp_sync`, `halcmd`) och
    `Info::startTime`. Webbroutes läggs nu till före `DALHAL::begin()` på båda (som Arduino gjorde).
  - pc_sim behåller sin egen loop tills vidare (`ports/pc` har ingen OTA / webbserver).
  - Testat på esp32dev, ESP-IDF- och Arduino-firmware med användarens cfg: 26 enheter, inga fel, `/fs`, frontend
    och WebSocket-kommandona, alla enheters värden, OTA åt båda hållen.
- ESP-IDF-byggena använder `-Os` (`CONFIG_COMPILER_OPTIMIZATION_SIZE=y` i `sdkconfig.defaults`), som Arduino-kärnan;
  ESP-IDF:s default är `-Og`. esp32dev 1312581 -> 1204627 byte (80 % av app-partitionen), C6 1434211 ->
  1310265 byte (95 % -> 87 %). De genererade `sdkconfig.<env>` behåller sina värden: ta bort dem efter en ändring i
  `sdkconfig.defaults` (bara optimeringsinställningarna skilde). Kontrollerat på esp32dev med hela cfg:n: 26 enheter,
  inga fel, 1-Wire 75 av 75, DHT, I2C (de bittimade drivrutinerna fungerar likadant med -Os).

## 2026-11-28

### Tillagt
- Scripts-flik (`scripts.js`, `css/scripts.css`): en skripteditor.
  - Skriptfilerna i `/scripts` med en kryssruta "aktiv" som ändrar `list.txt` varsamt: dess kommentarer och ordning
    behålls, ett avstängt skript kommenteras ut (`//script2.txt`), att slå på det igen tar bort kommentaren.
  - ACE med färgmarkering för skriptspråket (on/then/do/endon, if/elseif/else/endif, and/or, eachloop, tal, hex,
    kommentarer, uid-sökvägar, `#namn`, `@Event`) och indrag efter then/do.
  - Autokomplettering från den körande enheten (cfg.json + `hal/meta/reg/functions` och `events`): uid-sökvägar
    (`temps:a:b`), `uid#` ger typens namngivna värden och funktioner (`neo#color`, `birel#set()`), `uid@` dess events,
    efter `on` triggers (`eachloop`, `i2c:pcf2@Interrupt` ...), mallar för on/endon och if/endif.
  - Kontroller medan man skriver (varningar): uid som inte finns i konfigurationen, okända `#namn` och `@events` (bara där
    registret beskriver typen; t.ex. enheterna i en 1-wire-grupp beskrivs inte, så de kontrolleras inte).
  - Spara (Ctrl+S) låter enheten kontrollera filen (`hal/scripts/validate`), dess fel med radnummer markeras i editorn
    och listas under den. "reload scripts" laddar de aktiva skripten (`hal/scripts/reload`).
- Firmware: `hal/scripts/validate/<fil>` (`ScriptEngine::ValidateScriptFile`): parsar bara en skriptfil i `/scripts`,
  felen hamnar i loggen; de laddade skripten och deras körläge påverkas inte.
- Firmware: `hal/scripts/check/<namn>/<skripttext>` (`ScriptEngine::ValidateScriptText`): kontrollerar ett skript som
  skickas med kommandot, i RAM, inget skrivs till flash (inget slitage, snabbare); felen har rad/kolumn i texten.
  Parsern är delad för det: `Parser::ParseScriptText(text, namn, callback)` gör jobbet, `ReadAndParseScriptFile`
  läser bara filen och anropar den (laddning av skript fungerar som förut).
  Scripts-fliken använder det vid sparande (aktiva skript) och för check-knappen, så editorns text kontrolleras som den är.
  Båda kontrollkommandona svarar success även när skriptet inte är giltigt (svaret säger det), eftersom ett misslyckat
  kommando skulle eka hela kommandot, här skriptet, som ett extra fel.
- Arduino WebSocket-API: ett meddelande som kommer i delar (större än ett TCP-paket, t.ex. ett skript till
  hal/scripts/check) sätts ihop per klient (max 16 kB, som ESP-IDF-versionen); förut kastades det med
  "WS EVT_DATA rx error". Testat med ett skript på 12 kB: kontrollerat, felrad 172 rapporterad rätt.
- `codeEditor.js`: ACE-/textrute-editorn delas av Files- och Scripts-flikarna (låg i files.js); `loadScript()` flyttad till
  `domHelpers.js`.

- Skript och konfiguration hålls i takt (firmwaren laddar om skripten efter varje konfigurationsladdning, och ett
  skript som använder en saknad enhet stoppar alla skript):
  - Scripts-fliken: ett aktivt skript är alltid giltigt. Att spara det vägras när det använder en enhet som saknas
    eller är avstängd i konfigurationen (kontrolleras direkt), eller när enheten inte godkänner det (texten
    kontrolleras först i RAM, se hal/scripts/check, filen skrivs bara när den är giltig). Ett skript aktiveras bara
    när det är giltigt. Inaktiva skript är utkast: sparas, med felen visade. Saknade/avstängda enheter är fel i editorn.
  - Config-fliken: läser skripten och kontrollerar dem mot konfigurationen medan man redigerar (`scriptTools.js`, delad
    med Scripts-fliken): "active script script1.txt line 3 uses "var1", which is disabled"; klick öppnar skriptet.
    Save och apply vägras så länge ett aktivt skript använder en enhet som konfigurationen inte skapar.
    Inaktiva skript ger varningar. Byta namn på en enhet som ett skript använder: gör skriptet inaktivt, ändra
    konfigurationen, rätta skriptet, aktivera det igen.
- Schemats gui-flaggor `Secret` och `NoExport` (`DALHAL_JSON_Schema_FieldGuiFlags`), satta på HOMEASSISTANT `host`
  (NoExport, default "example.com"), `user` (NoExport) och `pass` (Secret + NoExport) och THINGSPEAK `key`
  (Secret + NoExport). Schemat visar dem som
  `"gui":["Secret","NoExport"]`.
  - Config-fliken: ett `Secret`-fält är ett lösenordsfält (visas som prickar) med en ögonknapp för visa/dölj; förut
    gissades det från fältnamnet. Config-flikens Export-knapp utelämnar NoExport-fälten, dess Import behåller de
    nuvarande värdena för NoExport-fält som den importerade filen saknar.
- Frontend: ny flik Import/Export (`transfer.js`, `css/transfer.css`): hela uppsättningen som en zip.
  - Export: `hal/cfg.json` utan NoExport-fältens värden + alla filer i `/scripts` (även list.txt) + `export.json`
    (datum, vilka fält: bara namn, aldrig värden). Ett obligatoriskt NoExport-fält får sitt default-värde (så den
    delade cfg:n förblir giltig och ändras i Config-fliken efter importen), ett valfritt utelämnas.
    Kryssruta "complete backup": cfg.json som den är, med lösenord och nycklar (en backup åt sig själv, eller för att
    kopiera uppsättningen till en egen enhet), visas med en varning; zip-filen heter dalhal-backup-<datum>.zip.
    Görs i webbläsaren med `zip.js`, som Files-fliken.
  - Import: en sådan zip (eller en zip från Files-fliken med hal/ och scripts/ i). Förhandsvisning först: antal
    enheter, skripten (✓ = aktiv i list.txt), vilka NoExport-fält som behålls från konfigurationen på enheten (samma
    uid-sökväg; även de med default-värde, export.json listar dem) och vilka som inte finns på enheten (default-värde
    eller inget, sätts efteråt). En komplett backup importeras som den är. Sedan: backup av nuvarande cfg.json (byte för byte) och skript i
    webbläsaren, skripten skrivs, cfg kontrolleras och laddas av enheten (cfg.new.json + hal/config/reload), skripten
    laddas igen (hal/scripts/reload). När enheten inte godkänner cfg eller skripten läggs allt tillbaka från backupen
    (den gamla cfg laddas igen), så en konfiguration och skript som inte passar ihop blir aldrig kvar.
  - Testat på esp32dev: exporten innehåller inga NoExport-värden (kontrollerat mot enhetens cfg, utan att skriva ut
    dem), skripten är byte-lika; import av oförändrade skript fungerar; en ogiltig cfg och ett ogiltigt aktivt skript
    vägras båda och läggs tillbaka; cfg.json och alla skript har samma md5 före och efter testerna.
- Frontend: `cfgSchema.js` innehåller schemahjälparna (expandera byref-grupper, fält/typ-uppslag, genomgång av alla
  enheter inkl. objektarrayer och objekt, `flagged`/`strip`/`fillFrom` per gui-flagga, cfg.json-formateringen), används
  av Config- och Import/Export-fliken; schemat hämtas från enheten en gång per sida. config.js använder den i stället
  för sin egen kopia; kontrollerat: samma problemlista som förut på enhetens konfiguration.
  Inbäddad frontend nu 24 filer, 57987 byte.
- GPIO-managern: vilka periferienheter en pinne kan bära (förberedelse för ESP-IDF-drivrutinerna, där bara riktigt
  hårdvarustöd räknas). `DALHAL_GPIO_MGR_PINFUNC_TYPE` är nu `uint32_t`, de gamla bitarna är som förut.
  - Protokollbitar: `I2C`, `UART`, `SPI`, `PWM`, `PULSE` (exakt timing: RMT på ESP32 för WS2812/1-Wire/DHT/RF433,
    bitbang på Arduino), `TOUCH`. Ett fält begär protokollet tillsammans med signalens riktning:
    I2C sda/scl `I2C|IN|OUT`, REGO600 rx `UART|IN` och tx `UART|OUT`, servo `PWM|OUT`, WS2812/TX433 `PULSE|OUT`,
    1-Wire/DHT `PULSE|IN|OUT` (nya gemensamma fält `PwmOutputPinField`, `PulseOutputPinField`, `PulseInputOutputPinField`).
    En pinne som bara är ingång (ESP32 34-39) kan alltså vara UART RX, men aldrig TX eller SDA.
  - Dedikerade bitar `DED_I2C`, `DED_UART`, `DED_SPI`, `DED_SDMMC`: en periferienhets IO MUX-pinnar (ingen GPIO-matris
    emellan, högsta datahastigheterna) och de enda hårdvarupinnarna på ESP8266; varje sådan pinne har också ett
    hw-namn (`gpio_pin::hw`, t.ex. "VSPI_MOSI", "HSPI_CS0/SD_CMD", "U0TXD", C6 "FSPICLK/LP_I2C_SDA").
  - `DALHAL_GPIO_MATRIX`: alla protokoll som ESP32-familjens GPIO-matris kan dirigera, satt på alla användbara
    ESP32-, C3- och C6-pinnar. `DALHAL_GPIO_BITBANG` ("Arduino any gpio support"): I2C/UART/PULSE i mjukvara, satt på
    ESP8266-pinnarna; på med Arduino-backend, 0 på ESP-IDF, `DALHAL_GPIO_NO_BITBANG` stänger av det även på Arduino.
  - `hal/meta/gpio` har de nya namnen i "PinModes" och ett "hw"-objekt (pinne -> hw-namn). Ett pinmode-fel i loggen
    säger nu vad som saknas ("GPIO 34 needs 0x1810, has 0xF860, missing: OUT").
  - Config-fliken: tar bitnamnen från enheten (PinModes) i stället för en egen lista, så nya bitar kräver ingen
    frontendändring. Pinlistan visar hw-namnet, ★ när pinnen är en dedikerad pinne för protokollet fältet behöver
    (det snabba valet), och pinnar utan protokollet/riktningen som behövs är avstängda; felet säger vad som saknas.
  - Kontrollerat på esp32dev: konfigurationen laddas utan fel, samma 16 problem i editorn som förut; GPIO 34 kan
    väljas som REGO600 rx men inte som tx, I2C sda eller WS2812.
- I2C på alla backends, första drivrutinen i steg 5: `src/DALHAL/Drivers/I2C/DALHAL_I2C_Bus.h`, klassen
  `Drivers::I2C_Bus` (globalt `Drivers`-namespace, som `Drivers::REGO600`): `Open(port, sda, scl, freq)`, `Probe`,
  `Write`, `Read`, `WriteRead` (repeated start), `SetFreq`; att ta bort bussen stänger den.
  - `DALHAL_I2C_Bus_Arduino.cpp`: Wire/Wire1 (ESP32), Wire i mjukvara (ESP8266), Wire-stubben (pc_sim);
    `Wire()` ger TwoWire till Arduino-bibliotek (Adafruit_SSD1306).
  - `DALHAL_I2C_Bus_ESPIDF.cpp`: `driver/i2c_master.h` (IDF 5.x) via GPIO-matrisen, interna pull-ups på,
    ett device-handle per adress som skapas vid första användning (klockan sitter per handle, SetFreq skapar dem igen), 50 ms timeout.
  - Portarna delas ut av drivern (första delen av hanteringen av periferiinstanser): en port som inte finns på chipet
    eller redan används av en annan buss vägras med en loggpost, den bussen får då inga enheter.
  - I2C_Master, PCF8574x och I2C-registret använder bara drivern (ingen Wire.h); SSD1306 tar `bus.Wire()` och är
    kvar som bara Arduino (Adafruit). På ESP-IDF är I2C-typen registrerad nu (ute ur gruppen bara-Arduino),
    SSD1306 är det inte; `targets/esp-idf` bygger `Devices/I2C_Master` och `Drivers/I2C`.
  - I2C_Master-schemat: `freq` (10k-1M Hz, default 100k) och `busindex` (porten, 0-1, default 0) finns nu i
    fältlistan (de lästes men var inte deklarerade, så editorn visade dem inte; busindex hade min/max/default
    omkastade: default 1, max 0).
  - Testat på esp32dev med den riktiga bussen (PCF8574A 0x38/0x39, SSD1306 0x3C), Arduino- och ESP-IDF-firmware:
    skanning, raw-läsning, läsning av en adress som saknas (fel), 100/400 kHz, PCF8574x-enhetens värde (ESP-IDF, med
    en test-cfg som bara har I2C-itemet; cfg.json och skripten har samma md5 före och efter).
- UART på alla backends: `src/DALHAL/Drivers/UART/DALHAL_UART_Port.h`, klassen `Drivers::UART_Port` (8N1):
  `Open(port, rx, tx, baud)`, `Available`, `Read` (en byte eller en buffert, väntar aldrig), `Write`, `Flush`,
  `DiscardInput`; att ta bort porten stänger den och släpper pinnarna.
  - `DALHAL_UART_Port_Arduino.cpp`: Serial (Serial0 med USB CDC)/Serial1/Serial2 (ESP32), Serial (ESP8266, rx 3/tx 1
    eller swappad rx 13/tx 15), Serial-stubbarna (pc_sim).
  - `DALHAL_UART_Port_ESPIDF.cpp`: `driver/uart.h` via GPIO-matrisen, 256 byte RX-ringbuffert, ingen TX-buffert.
  - Portarna delas ut av drivern som I2C-portarna: en port som saknas, en port som en annan enhet använder och
    konsolens port (Arduino Serial = UART0, ESP-IDF `CONFIG_ESP_CONSOLE_UART_NUM`) vägras med en loggpost.
    ESP8266 har ingen konsolreservation (UART0 är dess enda fulla port, som förut).
  - `DALHAL_UART_DEFAULT_PORT` = sista porten: ESP32 2 (Serial2 som förut), C3/C6 1 (Serial1 som förut).
    seeed_xiao_esp32c3 använde `Serial` = USB CDC, nu är det UART1 på rx/tx-pinnarna.
  - REGO600: drivern får en öppnad `UART_Port` (inga `REGO600_UART_TO_USE`/Serial-makron), schemat har
    `uart` (porten, valfri, default sista porten). Utan port skapas enheten men startas inte
    (loggpost, dess funktioner svarar med fel). REGO600 är registrerad på ESP-IDF nu (ute ur gruppen
    bara-Arduino); `targets/esp-idf` bygger `Devices/REGO600`, `Drivers/REGO600` och `Drivers/UART`.
  - Testat på esp32dev, Arduino- och ESP-IDF-firmware, med en test-cfg med tre REGO600 (ingen värmepump inkopplad):
    den första öppnar port 2 och skickar (request-timeout var 2:a s, som utan värmepump), den andra (port 2 igen)
    och den tredje (port 0 = konsolen) vägras; en andra reload öppnar port 2 igen (porten lämnades tillbaka).
    cfg.json och skripten har samma md5 före och efter.
  - Testat mot en REGO600-simulator som kör originalprogrammet för REGO (rx 32/tx 33, port 2): Arduino- och
    ESP-IDF-firmware läser alla 14 register (temperaturer och tillstånd) och hela LCD:n (4 rader, 42-byte-svar),
    inga timeouts, checksum- eller ramfel (ESP-IDF med en test-cfg med bara REGO600-itemet, eftersom hela cfg:n
    har typer som inte är portade än).
- 1-Wire på alla backends: `src/DALHAL/Drivers/OneWire/`, klassen `Drivers::OneWire_Bus` (en buss per pinne) och
  `Drivers::DS18B20` (ersätter DallasTemperature; DS18B20, DS18S20, DS1822, DS1825, DS28EA00, extern matning).
  - Backenden ger bara de tidsstyrda slotsen (`Reset`, `WriteBit`, `ReadBit`); bytes, MATCH/SKIP ROM, ROM-sökningen
    (Maxim AN187) och CRC-8 är en implementation för alla backends (`DALHAL_OneWire_Bus.cpp`).
  - Arduino: OneWire-bibliotekets slots (dess chipspecifika timing). ESP-IDF: samma timing på GPIO-drivern,
    open drain, bara den tidskritiska delen av en slot med avbrott av (max ~80 us). ESP-chippen har ingen
    1-Wire-periferi; RMT användes inte (det kräver en managed component eller en egen encoder), hanteringen av
    RMT-kanaler kommer med WS2812 där den behövs. pc_sim: en tom buss.
  - DS18B20: scratchpad kontrolleras (CRC, inte bara nollor), de odefinierade låga bitarna under 12 bit maskas,
    DS18S20 använder COUNT_REMAIN; -127 C / -196.6 F när en sensor inte svarar, som förut.
  - `getAllTemperatures`/`getAllNewDevicesWithTemp` väntar tills konverteringen är klar (bussen läser 1, max 1 s).
    Förut väntade DallasTemperature högst 94 ms (den antog 9 bit, `begin()` anropades aldrig), så 12-bitssensorerna
    kunde ge det förra värdet.
  - OneWireTempBus/Device/Group använder bara drivern (ingen OneWire.h/DallasTemperature.h); 1WTG, 1WTB och 1WTD är
    registrerade på ESP-IDF nu; `targets/esp-idf` bygger `Devices/Sensors/OneWireTemp` och `Drivers/OneWire`.
    Arduino esp32dev: -676 byte flash.
  - Testat på esp32dev med den riktiga bussen (pinne 27, 3 st DS18B20), Arduino- och ESP-IDF-firmware: skanning,
    nya enheter, temperaturer, enheternas värden; ESP-IDF 75 av 75 läsningar OK (test-cfg med bara 1WTG-itemet).
    cfg.json och skripten har samma md5 före och efter.
- DHT på alla backends: `src/DALHAL/Drivers/DHT/DALHAL_DHT_Sensor.h`, klassen `Drivers::DHT_Sensor` (ersätter DHTesp):
  `Open(pin, model)` (DHT11, DHT22; AM2302 och RHT03 är DHT22), `Read(temperature, humidity)` ->
  OK / TooSoon / Timeout / Checksum.
  - Timingen är DHTesp:s: startsignal 18 ms (DHT11) / 2 ms (DHT22), 83 nivåer på max 90 us, en bit är 1
    när dess höga nivå är > 30 us, avbrott av medan bitarna läses (~5 ms). Backenden ger bara pinnens setup och
    den här läsningen av ramen (Arduino: digitalRead/micros, ESP-IDF: GPIO-drivern open drain + esp_timer,
    pc_sim: alltid timeout); checksumma, avkodning och minsta sampelintervall (1 s / 2 s) är gemensamma.
  - DHT-enheten släpper pinnen när den tas bort (destruktorn var `default`). Modellsträngen var `RTH03`,
    nu är den `RHT03` (en cfg med `RTH03` måste ändras).
  - DHT är registrerad på ESP-IDF nu; `targets/esp-idf` bygger `Devices/Sensors/DHT` och `Drivers/DHT`.
    Arduino esp32dev: -244 byte flash.
  - Testat på esp32dev med den riktiga DHT11:an (pinne 23), Arduino- och ESP-IDF-firmware: värdena följer med
    (22.1-22.2 C, 54 %), inga fel. ESP-IDF med en test-cfg med DHT-, 1WTG- och REGO600-itemen tillsammans: alla tre
    fungerar (1-Wire 75 av 75, värden från REGO600-simulatorn). Av användarens cfg saknas nu bara SSD1306 och
    WS2812 på ESP-IDF. cfg.json och skripten har samma md5 före och efter.
- WS2812 på ESP-IDF, med alla WS2812FX-effekter: de riktiga biblioteken WS2812FX och Adafruit_NeoPixel byggs på
  ESP-IDF (från `.pio/libdeps/esp32dev`), bara deras pixelutgång är ny: `espInit`/`espShow` (som
  Adafruit_NeoPixel anropar på ESP32) i `src/DALHAL/Drivers/WS2812/DALHAL_WS2812_RMT_ESPIDF.cpp` på ESP-IDF:s
  RMT TX-driver (`driver/rmt_tx.h`, bytes encoder, 10 MHz, timingen från bibliotekets esp.c, 800 och 400 kHz).
  Bibliotekets esp.c (Arduinos RMT-HAL) byggs inte där; på Arduino ändras ingenting.
  - RMT-kanaler (ESP32 8, C3/C6 2 TX): en per pinne, öppnas vid första show (INFO-logg med pinne, hastighet och
    kanaler i bruk), lämnas tillbaka när slingan tas bort (Adafruit_NeoPixels destruktor visar 0 byte, den får
    `ARDUINO_ARCH_ESP32` för det); ingen ledig kanal = en fellogg en gång, den slingan förblir släckt.
  - `DALHAL_NeoPixel_Prelude.h` tvingas in (`-include`) före bibliotekens källor (Adafruit_NeoPixel.h inkluderar
    Arduino.h bara när ARDUINO är definierat, och testar ESP_IDF_VERSION). ports: `map()` (gemensam), `min`/`max`,
    `random(max)`, `random(min, max)`, `randomSeed` (esp_random, som Arduino ESP32-kärnan) i ESP-IDF:s Arduino.h.
  - WS2812 är registrerad på ESP-IDF nu; `targets/esp-idf` bygger `Devices/Lights/WS2812`, `Drivers/WS2812` och de
    två biblioteken (+36 KB flash, ungefär vad WS2812FX tar på Arduino).
  - Testat på esp32dev, ESP-IDF-firmware, test-cfg med WS2812-, DHT-, 1WTG- och REGO600-itemen: 10 reloads, varje
    gång öppnas kanalen igen med 1 kanal i bruk (lämnades tillbaka), de andra enheterna behåller sina värden.
    Arduino-firmware: 10 reloads av hela cfg:n, inga fel. Inte kontrollerat här: själva lysdioden (ingen kamera).
- SSD1306 på ESP-IDF: de riktiga Adafruit_GFX (bara `Adafruit_GFX.cpp`) och Adafruit_SSD1306 byggs på ESP-IDF,
  I2C går via Drivers::I2C_Bus. Därmed finns alla typer i användarens cfg på ESP-IDF.
  - `ports/esp-idf/Wire`: den del av TwoWire som Adafruit_SSD1306 använder (begin, setClock, beginTransmission,
    write/send, endTransmission, requestFrom/read med repeated start) som en adapter på en öppnad I2C_Bus;
    `I2C_Bus::Wire()` finns nu på alla backends (ESP-IDF: en adapter som bussen äger, skapas första gången).
  - `ports/esp-idf/SPI`: bara det API som SPI-konstruktorerna i Adafruit_SSD1306 refererar till; `begin()` loggar att
    SPI inte är portat än, inget skickas. `ports/esp-idf/AdafruitBusIO`: tomma platshållare för de två
    BusIO-headrarna som Adafruit_GFX.h inkluderar (Adafruit_GFX.cpp och Adafruit_SSD1306 använder dem inte).
  - `src/DALHAL/Devices/Display/SSD1306/DALHAL_Adafruit_SSD1306.h`: det enda sättet att inkludera de två biblioteken.
    På ESP-IDF behöver de Arduino >= 1.0-API:t (`#if ARDUINO >= 100`) och en egen typ för `__FlashStringHelper`
    (ports gör den till char, Adafruit_GFX har överlagringar för båda): båda sätts medan deras headrar läses
    (efter Platform.h, så backenden förblir ESP-IDF) och återställs i DALHAL-koden; bibliotekens två källfiler får
    headern inlagd med tvång och behåller dem (`DALHAL_ADAFRUIT_LIB_SOURCE`).
  - `I2C_Bus::SetFreq` på ESP-IDF gör ingenting när klockan redan är satt (Adafruit_SSD1306 sätter den runt
    varje överföring).
  - ESP-IDF-firmware +11 KB (GFX + SSD1306 + ports), 87 % av app-partitionen.
  - Testat på esp32dev, ESP-IDF-firmware med användarens hela cfg.json (första gången den laddas där): 27 enheter,
    inga fel, skripten valideras, alla värden läses (DHT, 1-Wire, REGO600, PCF8574x, I2C-skanning), displayen
    startar (inget fel); 5 reloads utan fel. Arduino-firmware: samma, 27 enheter, inga fel.
    Inte kontrollerat här: vad displayen visar (ingen kamera). cfg.json och skripten har samma md5 före och efter.

### Ändrat
- Config-fliken: enhetsträdet har hopfällbara noder (▸/▾, dubbelklick fäller också), hopfällda från start så bara
  rotenheterna syns; antal och problemprickar syns även på hopfällda noder. När något väljs någon annanstans ifrån
  (formulär, länk, problemlista, ny enhet) fälls vägen dit ut. Knappar för fäll ut allt / fäll ihop allt. Utfällda noder
  sparas i webbläsaren (per uid-sökväg), så en omladdning behåller trädet som det var.
- Frontend: alla element byggs med `newEl()` från `domHelpers.js` (laddas först) i stället för
  createElement/className/textContent/appendChild-kedjor: `newEl('div', { cls, text, title, onclick, styles }, ...barn)`,
  plus `downloadUrl()`. config.js tappade sin egen kopia (`h`), kommandoförslagen byggs som element
  (texter från enheten visas som text, inte längre som HTML). Storlek som inbäddat (gzip -9 per fil): 52016 -> 51924 byte
  (kodfilerna krymper med ca 660 byte, domHelpers.js lägger till 181); framför allt blir koden kortare och lättare att läsa.
  Kontrollerat i en riktig webbläsare på esp32dev: konsolens knappar/förslag/logg, WiFi-dialogen, filträd/meny/editor, config-fliken.
- Config-fliken: problemlistan visar fel före varningar.
- Config-fliken: cfg.json skrivs som en handskriven: en enhet är kompakt JSON på en rad, men dess arrayer med
  underenheter (items, units ...) expanderas, en per rad, indenterade efter djup, `]}` på egen rad.
  Övriga värden (objekt, arrayer med värden) förblir inline. Ca 6 % större än en rotenhet per rad.
- Frontend: `el(id)` (getElementById) ligger i `domHelpers.js` och används överallt; config.js använder inte längre `$`
  för det (det såg ut som jQuery, som inte används), files.js tappade sin egen kopia.
- `tools/gen_frontend.py` minifierar JS, CSS och HTML före gzip: kommentarer, indentering och avslutande mellanslag bort.
  Varje rad behåller sitt radnummer (en kommentar eller tom rad blir en tom rad), så ett fel på rad N i webbläsarens
  dev tools finns på rad N i källfilen; det kostar ca 300 byte efter gzip.
  En liten tokenizer kopierar strängar, template literals (nästlade `${}`) och regex-literaler exakt, så `//` i en URL
  tas inte för en kommentar. Inget nytt beroende. Inbäddad frontend: 51960 -> 41870 byte (-19 %). Kontrollerat: varje
  JS-fil har identiskt syntaxträd före/efter (TypeScripts parser) med varje nod på samma rad, och hela gränssnittet fungerar på esp32dev.
  `DALHAL_FRONTEND_MINIFY=0` behåller filerna som de är.

### Rättat
- SSD1306 (alla backends): Adafruit_SSD1306 skapades med sin default `clkAfter` på 100 kHz, så efter varje
  uppdatering av displayen sattes I2C-bussen tillbaka till 100 kHz, vilket skrev över bussens `freq` i cfg:n och
  `#speed`. Nu går den tillbaka till bussens klocka (400 kHz medan displayen skrivs är kvar). En display som inte
  startar (inget svar, inget minne för bildbufferten) loggas nu (var tyst).
- WS2812 (alla backends): enheten tog aldrig bort sin WS2812FX (`~WS2812() = default`): varje reload av
  konfigurationen behöll det gamla objektet, dess pixelbuffert och dess utgång (RMT-kanal). Tas bort nu (WS2812FX
  har ingen egen destruktor, dess små segmentarrayer förblir en läcka i biblioteket).
- WS2812 (alla backends): `ifspeed` lästes omvänt (`if (strcasecmp(...))` är sant när strängarna skiljer sig):
  `KHZ400` gav 800 kHz och `KHZ800` (default) gav 400 kHz. En cfg som fungerade med fel värde kan behöva det
  andra nu.
- REGO600 utan giltiga items (eller nu utan UART-port) kraschade i begin/loop (`rego600` var nullptr).
- I2C_Master registrerades utan sin funktionstabell: `list`, `raw` och `speed` svarade FunctionTableNotFound.
  Skanningen (`#list`) svarade `["0x38":"PCF8574x"]` (inte giltig JSON), nu ett objekt `{"0x38":"PCF8574x"}`.
  `DALHAL_I2C_Master_cmds.txt` visar den riktiga syntaxen (`hal/read/string/<uid>#list`).
- Upptäckt, inte ändrat: `hal/read/value` svarar `"hex":00000000` utan citattecken (inte giltig JSON).
- `hal/meta/gpio/string` skrev varje pinbeskrivning med dubbla citattecken (`""OUT|IN""`, inte giltig JSON).
- pc_simulation CMake-bygget: startat från Git Bash stannar kompilatorn utan meddelande på första filen
  (`Error 1` i make); från PowerShell/cmd byggs det. Inget kodproblem.
- `hal/scripts/reload` svarade `"info":"ok"` utan `{}` (inte giltig JSON), nu ett JSON-objekt.
- Upptäckt, inte ändrat: en misslyckad `hal/scripts/reload` lämnar skripten stoppade (`ScriptBlocks::running = false`
  före valideringen), Scripts-fliken säger det.

## 2026-11-27

### Tillagt
- ESP-IDF: en HTTP-server för allt, `ports/esp-idf/HttpServer` (esp_http_server på port 80).
  Den äger bara servern, modulerna lägger till sina routes med `HttpServer::On()`; GET-reserven hålls sist
  (esp_http_server matchar i registreringsordning). `/reset` är inbyggd.
- Filsystemen över HTTP, samma routes och svar på båda backends (`ports/esp-idf/FS_Http`,
  Arduino `src/System/FS_Http`): `GET /fs/mounts`, `GET /fs/list`, `GET`/`PUT`/`DELETE /fs/file`,
  `POST /fs/mkdir`, `POST /fs/rename`, alla med `fs=` (filsystem, `littlefs` om den saknas) och `path=`.
  En uppladdning skrivs till `<path>.tmp` och ersätter filen först när den är komplett. Sökvägar måste vara absoluta, utan `..`.
  HTTP och inte WebSocket-kommandon med avsikt: en request får sitt svar direkt, enklare för frontenden.
  Filsystemsväljaren, listningen och monteringarna kommer från nya portabla `src/Support/FS_Json`
  (ESP32 Arduino, ESP8266, ESP-IDF), så alla firmware ger samma JSON:
  `/fs/mounts` = `[{"fs":"littlefs","total":983040,"used":389120},{"fs":"sd",...}]` (bara monterade),
  `/fs/list` = `[{"name":"cfg.json","dir":false,"size":2482}]`.
  `fs=sd` är SD-kortet (ESP32 med SDMMC på Arduino-kärnan, när ett kort är monterat); SD på ESP-IDF återstår.
- Arduino: `src/System/HttpServer` (`HttpServer::Get()`), den enda `AsyncWebServer` på port 80, samma idé som på ESP-IDF.
- Frontend med flikar (`tabs.js`, väljs med url-hash `#console` / `#files`, WebSocket delas):
  - Console: den befintliga terminalen, knapparna och loggen.
  - Files (`files.js`, laddas första gången fliken visas, `css/files.css`), upplagd som gamla FSBrowsers edit-sida:
    ett fast mappträd till vänster med en rot per monterat filsystem (flash, SD-kort), (fäll ut/ihop, högerklicksmeny: ladda upp hit, ny fil/mapp, byt namn/flytta,
    radera, hämta; dra och släpp-uppladdning på en mapp), ACE-editorn till höger (läge efter filändelse,
    Ctrl+S sparar, JSON kontrolleras innan sparning, `{ } format`), bilder visas (små förstoras), andra binärfiler
    som hexdump. Filsystemets användning i huvudet.
    ACE 1.36.2 ligger inte i firmwaren: den laddas från cdnjs, annars från LittleFS `/edit/ace.js` (som FSBrowser),
    annars används en enkel textruta (failsafe-AP utan internet). `#files=/cfg.json` (eller `#files=sd:/a.txt`)
    öppnar en fil direkt.
    Använder `/fs/...`-routerna, så den är likadan på Arduino- och ESP-IDF-firmwaren.
  - Packa upp zip (`zip.js`, inget bibliotek, ~2 kB gzip): en .zip från datorn (`⇪ unzip`, högerklick på mapp) eller en
    på enheten (klicka på den: förhandsvisning av innehållet, eller högerklick `unzip into`) packas upp i webbläsaren till
    aktuell mapp, mappar skapas, sedan skickas filerna en och en med `PUT /fs/file`. En fråga när filer redan finns:
    skriv över eller behåll. `..`, `__MACOSX/` och `.DS_Store` hoppas över.
    Zip-filens innehållsförteckning läses i JS, deflate görs av webbläsaren (`DecompressionStream`), så det fungerar
    även offline; stored och deflate, inte ZIP64, inte kryptering. Testat mot zip från Python zipfile och Windows
    `Compress-Archive`, och på esp32dev (Arduino) i en riktig webbläsare: byte-identiska filer.
  - Hämta som zip (backup), åt andra hållet: `⬇ zip` i verktygsraden (aktuell mapp) eller `download as .zip` i mappens
    högerklicksmeny. Mappen läses fil för fil och packas i webbläsaren (`zip.js`: CRC32 i JS, deflate med
    `CompressionStream` när det gör filen mindre, UTF-8-namn, tomma mappar följer med); roten ger
    `dalhal-<fs>-<datum>.zip`. Kontrollerat med Python `zipfile.testzip` och Windows `Expand-Archive`, och på esp32dev:
    en zip av hela LittleFS gjord i webbläsaren stämde med varje fil på enheten.

- Config-flik (`config.js`, `css/config.css`): en cfg.json-editor i "cfg::editor"-utseendet från `html/cfgeditor/from claude ver3`
  (enhetsträd till vänster, formulär till höger, JSON-panel, statusrad), omskriven för att följa firmwaren exakt:
  - Schemat kommer från den körande firmwaren (`hal/meta/reg/cfgschema`), GPIO-listan från `hal/meta/gpio`,
    så editorn stämmer alltid med firmwaren den pratar med; cfg är `/hal/cfg.json` via `/fs/...`.
  - Lägen som i `ModeSelector::evaluate`: en conjunction med required måste finnas, en utan får inte finnas,
    exakt ett läge ska matcha, en AllOfFieldsGroup räknas bara när den är komplett. Val av läge lägger till/tar bort fälten.
  - Formulär per fälttyp: GPIO-lista (bara pinnar som klarar läget, strapping-pinnar markerade, vem som använder en pinne,
    negativ pinne = avstängd pinne som i firmwaren), tillåtna värden som lista, one-of-grupper (t.ex. enhet + värde för
    uppdateringstid), allt-eller-inget-grupper, nästlade objekt, underenheter (registertyper och objekt-arrayer, t.ex. 1-wire,
    TX433-enheter, HomeAssistant-entiteter), REGO600-register som chips, autokomplettering av uid-sökvägar, fria JSON-fält,
    okända fält, kommentarer (strängar) behålls och kan redigeras. Valfria fält kan tas bort (standardvärdet används).
    Lösenords-/nyckelfält maskeras.
  - Validering direkt med firmwarens regler (obligatoriskt, intervall där maxValue 0 = ingen gräns, stränglängder, hex-bytes,
    uid max 8 och unikt, GPIO-förmåga och konflikter, constraints som minPulseLength < maxPulseLength, lägen);
    fel under fälten, prickar i trädet, klickbar problemlista. Avstängda enheter ger bara varningar.
  - Lägg till/duplicera/flytta/radera, import/export, `#config=uid:uid`-länkar (adressen följer valet).
  - Save skriver `/hal/cfg.json`. Apply skriver `/hal/cfg.new.json`, låter firmwaren validera och ladda den
    (`hal/config/reload/cfg.new.json`) och skriver först då `/hal/cfg.json`; när firmwaren vägrar fortsätter den
    körande konfigurationen och firmwarens nya loggrader visas. Filer skrivs en rotenhet per rad
    (firmwaren reserverar ungefär dubbla filstorleken i RAM för att läsa den).
  - Testat på esp32dev (Arduino) med den riktiga konfigurationen på 32 enheter i en riktig webbläsare: laddar, validerar
    (stämmer med vad firmwaren rapporterar), redigering, lägesbyten och en underkänd apply (enheten behöll sin konfiguration
    och visade varför).
- `main.js`: `wsRequest(cmd, tag)` ger ett Promise med svaret på ett kommando (efter dess BlockStreamer-tagg);
  svar som hämtas så skrivs inte ut i konsolloggen.
### Ändrat
- ESP-IDF: WebSocket-API:t (`/ws`) och den inbyggda frontenden flyttade från en egen server på port 82 till den
  gemensamma servern på port 80. Filer letas upp så här: LittleFS `/api/...` (åsidosätter), inbyggd frontend, annan
  LittleFS-fil (en mapp ger sin `index.htm`), annars 404.
- ESP-IDF failsafe: ingen egen server längre, den använder samma server (frontend, `/ws` i failsafe-läge, `/fs/...`
  för att rätta en trasig `cfg.json`, `/reset`) och monterar LittleFS för det.
- Arduino: allt på port 80 även här, inget portnummer att skriva längre. WebSocket-API:t (`/ws`, reserv för frontenden)
  ligger på den gemensamma servern i stället för en egen server på port 82; `main.h` har ingen egen `webserver` längre.
  Filreserven är densamma som på ESP-IDF (LittleFS `/api/...`, inbyggd frontend, andra LittleFS-filer, 404).
  Failsafe använder samma server.
- Arduino: gamla FSBrowser (`FSBrowser.h`, `FSBrowserAsync.h`, flyttade till `attic/`) är borta, Files-fliken ersätter den.
  Med den försvann dess routes (`/edit`, `/list`, `/status`, `/upload`, `/mkdir`, `/sdcard_listfiles`) och
  sökvägsprefixen `/LittleFS/...` och `/sdcard/...`: filsystemet väljs med `fs=` i stället.
  LittleFS monteras nu i `System::Setup()` och i failsafe (det gjordes av `FSBrowser::setup()`).
  `/` visar nu frontenden (eller LittleFS `/api/index.html`), en gammal LittleFS `/index.htm` nås på `/index.htm`.
- PC-simuleringen behåller en egen port (82 som standard, `WebSocketAPI::setup(port)`), eftersom port 80 ofta är upptagen på en PC.
- Frontend `main.js`: WebSocket ansluter till servern som sidan kom ifrån (var alltid port 82).
- ESP-IDF-bygget: frontenden genereras vid varje bygge (`extra_scripts = pre:../../tools/gen_frontend.py`
  i `targets/esp-idf/platformio.ini`, generatorn hittar repo-roten därifrån), tidigare bara vid ett rent bygge.
  För vanliga `idf.py`-byggen körs cmake om när en `www/`-fil ändras.

### Testat på hårdvara (esp32dev, ESP-IDF-firmware)
- USB-flashning, uppstart, WiFi STA med uppgifterna som Arduino-firmwaren sparat, LittleFS med befintliga filer, NTP.
- GPIO-listan med det nya kortmakrot: felen vid tri-state och pinreservation är borta.
- WebSocket-API på port 82: `system/info`, `system/heap`, hälsningen "normal mode".
- OTA med espota (utan lösenord): image mottagen, MD5 ok, startade från den andra app-partitionen.
- Failsafe: `system/EnterRecoveryMode` gör abort, nästa uppstart går till failsafe (WiFi, OTA, sida på port 80,
  WebSocket med "failsafe/recovery mode is active", kommandon fungerar), `/reset` går tillbaka till normalt läge.
- Gemensam server på port 80 (uppdaterad via OTA): frontend, kommandon via `/ws`, uppladdning/hämtning/radering med
  `/fs/file`, LittleFS-filer via sökväg, 404, failsafe på port 80 inklusive `/fs/file`, `/reset` tillbaka till normalt läge.
- Inte verifierat än: HomeAssistant/MQTT och enheter, eftersom testkonfigurationen använder enhetstyper som inte
  är portade än (1WTG, DHT, I2C, WS2812) och en ogiltig konfiguration laddas inte alls.

- Upptäckt, inte ändrat: `DeviceManager::ParseJSON` rensar alla GPIO-reservationer innan den validerar, så en underkänd
  `hal/config/reload` lämnar de körande enheterna utan sina reservationer (påverkar bara dubblettkontrollen vid nästa laddning).
### Rättat
- **LittleFS förlorat på esp32dev** vid byte från ESP-IDF-firmwaren tillbaka till Arduino-firmwaren: esp_littlefs 1.23
  (ESP-IDF-bygget) skriver diskformat 2.1 och uppgraderar filsystemet vid första skrivningen, Arduino-kärnan 2.0.18
  är byggd med `CONFIG_LITTLEFS_DISK_VERSION_2_0` och kan inte montera 2.1, och `LittleFS.begin(formatOnFail = true)`
  formaterade det då. ESP-IDF-bygget använder nu samma diskformat (`CONFIG_LITTLEFS_MULTIVERSION=y`,
  `CONFIG_LITTLEFS_DISK_VERSION_2_0=y`), så båda firmware kan flashas om vartannat utan att filer försvinner.
- Arduino: `/` gav 404, filreserven mappade inte `/` till den inbyggda `index.html` (ESP-IDF gjorde det).
- ESP-IDF: frontendens WebSocket kunde inte ansluta efter att Files-fliken använts: lwIP hade bara
  10 sockets, httpd (7 anslutningar + 2 interna) och OTA tog alla, så accept() misslyckades (ENFILE) innan httpd
  hann stänga sin äldsta anslutning. Nu `CONFIG_LWIP_MAX_SOCKETS=20` och httpd `max_open_sockets = 12`;
  testat med 14 öppna keep-alive-anslutningar: WebSocket, HTTP och OTA fungerar fortfarande.
  (OTA behöver också en ledig socket, så även den misslyckades i det läget.)
- Loggposter på serieporten avslutas nu med radbrytning (de skrevs på en lång rad, även på Arduino).

## 2026-11-26

### Tillagt
- **Nätverk på ESP-IDF** (steg 4a): `ports/esp-idf/WiFi`, den del av Arduinos WiFi-API som DALHAL använder, på esp_wifi/esp_netif,
  så att `WiFiConnectionManager`, `WiFiLink`, konfigurationsportalens AP, failsafe-AP:n och `wifi/...`-kommandona byggs oförändrade.
  Inloggningsuppgifterna ligger i esp_wifi:s NVS-lagring, samma som arduino-esp32, så Arduino- och ESP-IDF-firmwaren delar dem.
  `ports/esp-idf/WiFiClient`: TCP-klient på lwIP-sockets (`Network::TcpClient`).
- **Webbserver och WebSocket på `esp_http_server`** (steg 4b): port 82, `/ws`, LittleFS `/api/...` före den inbyggda frontenden (gzip),
  kommandon via `CommandExecutor`-kön, `Broadcast` till alla klienter, säkert från vilken task som helst.
- **OTA på ESP-IDF** (steg 4c): `ports/esp-idf/ArduinoOTA` talar arduino-esp32:s espota-protokoll (port 3232, valfritt lösenord),
  firmware- och filsystemsavbilder, MD5 kontrolleras innan något aktiveras. `pio run -t upload` med en IP fungerar som förut.
- **Failsafe på ESP-IDF** (steg 4d): efter en krasch startas bara nätverkets failsafe, OTA, en HTTP-sida på port 80 (`/`, `/reset`) och
  WebSocket-API:t i failsafe-läge, omstart efter 10 minuter, som på Arduino-targetet. `system/EnterRecoveryMode` via WebSocket.
- **HomeAssistant på ESP-IDF**: MQTT via PubSubClient-forken på `Network::TcpClient`.
- `Platform::ResetWasCrash()`, `ResetReasonStr()`, `FlashSize()`, `BackendName()`, förmågemakrot `DALHAL_HAS_WIFI`.
- **Kommando-API över seriekonsolen på ESP-IDF** (steg 3c): `CommandExecutor` och `SerialAPI` byggs på ESP-IDF.
  `app_main` använder samma `DALHAL::begin()` / `DALHAL::loop()` (`src/DALHAL/DALHAL.cpp`) som Arduino-targetet,
  plus HeartbeatLed och Scheduler. Firmware: 507 KB flash.
- `system/info` på ESP-IDF returnerar chip, ramverk och heap.
- NTP på ESP-IDF via `esp_sntp`, samma tidszon och servrar som på Arduino (kräver nätverket, steg 4).
- `[env:pc_sim_debug]`: PC-simuleringen med `-O0 -ggdb` för gdb, med egen byggkatalog så att ett byte inte bygger om allt.

### Ändrat
- `IPAddress` i `ports/common` beter sig som Arduinos: konvertering till `uint32_t`, `fromString`, `==`, kan skrivas ut med `Serial.print`.
- WiFi-kommandona styrs av `DALHAL_HAS_WIFI` (Arduino-kärnan och ESP-IDF), inte av backend:en.
- `PubSubClient_ErrorStrings.h` (biblioteksforken) inkluderar `<WString.h>` istället för att gissa vad `__FlashStringHelper` är.
- **`SerialAPI` läser rader utan att blockera**: tecken samlas tills `\n` kommer, sedan körs kommandot.
  Tidigare kunde `Serial.readStringUntil` blockera huvudloopen i upp till en sekund.
  Ett kommando kräver nu radslut (PlatformIO-monitorn skickar CR LF vid Enter). Rader över 1024 tecken kastas.
- WiFi-kommandona (`wifi/scan`, `wifi/set_b64`, `wifi/set_json`) finns bara på Arduino-backend:en, som på PC.
- `DALHAL_WebSocketAPI.cpp` (ESPAsyncWebServer) byggs bara på Arduino-backend:en.

### Rättat
- Första körningen av ESP-IDF-firmwaren på hårdvara (esp32dev, flashad via USB): startar, WiFi STA, LittleFS med
  befintliga filer, NTP, WebSocket-API och `system/info` fungerar. Problem som hittades och rättades:
  - OTA avbröts med "Receive Failed": `WiFiClient::available()` använder `ioctl(FIONREAD)`, som lwIP bara
    stödjer med `CONFIG_LWIP_SO_RCVBUF=y` (nu i `sdkconfig.defaults`). Det påverkade även MQTT.
  - OTA raderade hela image-ytan i `esp_ota_begin` innan mottagning, nu `OTA_WITH_SEQUENTIAL_WRITES`
    (raderar per sektor under skrivning, som Arduino `Update`).
  - Inget kortmakro på ESP-IDF, så GPIO-listan blev fel ("GPIO_PIN mask error", "Pin to reserve - not found").
    Komponenten definierar nu `DALHAL_BOARD` utifrån `IDF_TARGET` (esp32 = `ESP32DEV`), går att ändra.
- `system/info` svarar igen (den returnerade en tom sträng sedan gamla `Info::getESP_info()` kommenterades bort):
  nu `Info::getInfo(sbs)` (var `getESP_info()`), strömmas med `BlockStreamer` som de andra kommandona, likadant på alla plattformar via `Platform::`
  (chip, ramverk, byggversion, drifttid, omstartsorsak, heap, flashstorlek, LittleFS totalt/använt).
- `DALHAL_HA_DeviceDiscovery`: `%.*s` fick en `uint32_t` som precision, den måste vara `int` (fel på 32-bitars ARM/RISC-V).
- `DeviceUID`: `%X` för `uint32_t`, nu `PRIX32`. `esp_read_mac` kräver `<esp_mac.h>` sedan ESP-IDF 5.
- Ytterligare två temporära `JsonVariant` bundna till referenser (HomeAssistant-schemat).

### Bygg och verktyg
- **pioarduino borttaget ur PlatformIO-installationen.** I penv låg både paketet `platformio` och `pioarduino`
  installerade i samma modulmapp. pioarduinos IDE-generator tillsammans med originalets `.gitignore`-mall
  skrev över projektets `.gitignore` varje gång VS Code genererade om IntelliSense
  (det gjorde en gång att `secrets/` hamnade i staging, inget committades). Nu finns bara originalets `platformio` 6.2.0,
  som aldrig skriver över en befintlig `.gitignore`. Installera inte pioarduino igen, ESP-IDF kommer från den officiella
  `platformio/platform-espressif32`.

---

## 2026-11-25

### Tillagt
- **Plattformskontrakt** ([PLATFORM_CONTRACT.md](PLATFORM_CONTRACT.md)): lager A (ren mjukvara) till E (plattformsspecifikt),
  vad varje backend måste erbjuda, mappstruktur för portar och plattformsmakron.
- **Plattformslager (lager E)** i `src/System/Platform/`:
  - `Platform.h`: `DALHAL_PLATFORM_*` (chip) och `DALHAL_BACKEND_ARDUINO / _ESPIDF / _PC` (vad som levererar Arduino-delmängden),
    `Restart()`, `Abort()`, `FreeHeap()`, `LargestFreeBlock()`, `ChipName()`.
  - `Pwm`: PWM-utgång för arduino-esp32 2.x och 3.x, ESP-IDF (LEDC-drivern), ESP8266 och PC.
  - `FastGpio`: snabb GPIO med flankavbrott och ISR-säkra skrivningar (var direkta ESP-IDF-anrop `gpio_*` i enheterna).
- **Mappstruktur för portar** (steg 2):
  - `ports/common`: plattformsoberoende Arduino-delmängd (`String`, `Print`, `IPAddress`, `pgmspace.h`, `ArduinoCommon.h`, `WProgram.h`).
  - `ports/pc`: PC-implementationer (tid, sockets, filer, `Serial`, `DALHAL_WebSocketAPI_PC`).
  - `ports/pc/stubs`: låtsasdrivrutiner för simuleringen.
  - `ports/esp-idf`: `Arduino.h` (esp_timer, FreeRTOS, gpio-drivern, `Serial` på konsolen), `LittleFS` (på esp_littlefs,
    samma partition och monteringspunkt som arduino-esp32), `Ticker` (esp_timer), platshållare för WebSocket-API:t.
  - `attic/`: filer som ingenting längre refererar till, sparade för genomgång.
- **ESP-IDF-target** `targets/esp-idf` (steg 3a/3b): eget litet PlatformIO-projekt med `framework = espidf`
  (officiella espressif32-plattformen, ESP-IDF 5.5), går även att bygga med `idf.py`. Kärnan, JSON-konfigurationen,
  skriptmotorn och de enkla enheterna bygger och länkar. Enheter utan portade drivrutiner eller nätverk är bortvalda
  ur registret på ESP-IDF (`DALHAL_REGISTRY_ARDUINO_ONLY_DEVICES`).
- `[env:pc_sim]` i `platformio.ini` fungerar (var trasig) och ger IntelliSense för PC-koden. `tools/pio_native.py` lägger till
  källkoden utanför `src/`.
- `DALHAL_WebSocketAPI_Backend.h`: en header som väljer WebSocket-API:t för aktuell backend.

### Ändrat
- **Arduinos `String` borttagen ur DALHAL-kärnan**:
  - `ZeroCopyString` kan peka direkt på flash-strängar (`F("...")`). På ESP8266 kopierar mottagarna direkt från flash,
    på alla andra plattformar kostar det ingenting.
  - ~190 `String(F(...)).c_str()` ersatta med `F(...)` eller `ToStdString(F(...))`.
  - Egna hjälpfunktioner (`b64urlEncode`, `convertISO88591toUTF8`, `getSSID` …) använder `std::string`.
  - 40 headers hade `#include <Arduino.h> // Needed for String class`, borttagen eller flyttad till .cpp-filen med det som faktiskt används.
  - `String` finns bara kvar i Arduino-specifik plattformskod (webbserver, WiFi, HTTP-klient, OTA, FSBrowser).
- Villkor som betydde "det finns en separat flash-strängstyp" testar `DALHAL_FLASH_STRING_IS_CHAR` istället för "inte PC".
- PC-porten bytte namn `DALHAL_WebSocketAPI_Windows` → `DALHAL_WebSocketAPI_PC`.
- `PWM_Servo`, `Actuator`, `LatchingRelay` använder `Platform::Pwm` / `Platform::FastGpio` istället för ESP-IDF- och ledc-anrop.
- `Info::getESPVariant()` (returnerade alltid "") ersatt med `Platform::ChipName()`.
- PC-simuleringen serverar den riktiga frontenden från `FrontendFiles/www` (gzip), så webbgränssnittet kan utvecklas utan att flasha.

### Rättat
- Actuator: körning mot max satte fel riktning. LatchingRelay: körning mot set hade fel datanivå.
- Actuator / LatchingRelay: ändlägesavbrottet kunde stänga av fel avbrott.
- `GPIO_Manager`: en `std::string` skapades från `nullptr` (odefinierat beteende på alla plattformar).
- `DALHAL_Value`: `%d` / `%u` för `int32_t` / `uint32_t`, som är `long` på Xtensa, RISC-V och ARM, nu `PRId32` / `PRIu32`.
- REGO600: ett felmeddelande skrev på PC 16 kopior av ett tecken istället för ett hextal.
- Sex ställen band ett temporärt `JsonVariant` till en referens, nu som värde.
- PC-simuleringens bygge lagat (includes, `String`-klass, omdöpta funktioner i skriptmotorn).

### Bygg och verktyg
- `output.map` (länkarens map-fil) ligger i `.gitignore`.
- PC-bygget med CMake behöver de lokala patcharna av `Time` i `.pio/libdeps/esp32dev`; `pc_sim` i PlatformIO använder
  originalbiblioteket med `-D __time_t_defined` och `WProgram.h` istället.

---

## 2026-11-24

### Tillagt
- **Nätverksabstraktion** `src/System/Network`: `Network::IsUp()`, `LocalIP()`, `HostByName()`, `Network::TcpClient`,
  upp/ned-händelser, failsafe-start. Länkar: `WiFiLink` (omsluter `WiFiConnectionManager`, konfigurationsportal bara med WiFi)
  och `EthW5500Link` (W5500 i MAC raw-läge under lwIP, statisk reserv-IP från build flags, inte kompilerad än).
  HomeAssistant, ThingSpeak, REST och OTA använder den istället för WiFi direkt.

### Rättat
- HomeAssistant: prenumererar på kommandotopics igen efter en MQTT-återanslutning (switchar slutade reagera).

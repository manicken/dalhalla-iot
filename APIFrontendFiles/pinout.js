// ── GPIO list + Pinout: two resizable windows (AppWindow, appwindow.js), opened from the toolbar on every tab ────
// GPIO list: the GPIOs of this chip from hal/meta/gpio (the same data as the pin dropdowns of the Config tab): what
// each pin can do, its dedicated hardware signal, boot/flash/JTAG notes, the pins locked at boot by /sys/cfg.json and
// the items that use it (the running cfg, hal/meta/gpio "used", or the file open in the Config/System tab).
// Pinout: the board drawn from its pin order with the live state of every pin, or a picture from the vendor's
// pages (loaded from the internet by the browser) or any URL. It scales with the window. The choice is remembered
// by the browser; without one the board is guessed from the build env (system/info). Each window remembers its own
// size and place (persistKey).
(() => {
  const STORE_KEY = 'dalhal.pinout';

  // "all functions": the separators between the function names (the drawing's width follows the text length).
  // Several spaces in a row are kept in the drawing (.po-extra has white-space: pre).
  const FUNC_SEP_LIST = ' ';     // GPIO list window, the "all functions" column
  const FUNC_SEP_BOARD = '  ';   // drawing, between the function names beside a pin
  const USER_SEP_BOARD = '   ';  // drawing, between [user] and the first function
  const FUNC_SEP_TIP = ', ';     // tooltip of a pin, the "functions:" line

  // "all functions": the color of a function by its kind, the first matching row wins (order matters: LP_GPIO before
  // LP_). Shown as a legend under the list / drawing. The colors may be the same as the pin state colors (another
  // meaning). A function no row matches gets FUNC_COLOR_OTHER.
  const FUNC_COLORS = [
    // [legend text,      color,     matches the function name]
    ['ADC',               '#16a34a', /^ADC|^A\d+$/],
    ['DAC',               '#0d9488', /^DAC/],
    ['touch',             '#d97706', /^TOUCH/],
    ['RTC / LP GPIO',     '#7c3aed', /^(RTC_GPIO|LP_GPIO)/],
    ['LP UART / I2C',     '#c026d3', /^LP_/],
    ['I2C (Teensy Wire)', '#9333ea', /^(SDA|SCL)\d?/],
    ['UART',              '#2563eb', /^U\dRXD|^U\dTXD|^U\dRTS|^U\dCTS|^[RT]X\d|^CTS\d/],
    ['SPI (flash, HSPI, VSPI, FSPI)', '#dc2626', /^[HVF]?SPI|^(MISO|MOSI|SCK|CS)\d?(\(|$)/],
    ['CAN (Teensy)',      '#b45309', /^C[RT]X\d/],
    ['audio: I2S / S/PDIF / MQS (Teensy)', '#be185d', /^(OUT[12]|IN[12]|LRCLK|BCLK|MCLK|SPDIF|MQS)/],
    ['PWM / timer (Teensy)', '#0f766e', /^(PWM\d|QT\d)/],
    ['i.MX pad name (Teensy)', '#475569', /^(AD_B\d|EMC_\d|B[01]_\d|SD_B\d)/],
    ['PSRAM / flash pads (Teensy 4.1)', '#6b7280', /^MEM$/],
    ['SD / SDIO / SD host', '#db2777', /^(SD_|SDIO_|HS\d_)/],
    ['Ethernet (EMAC)',   '#0891b2', /^EMAC/],
    ['JTAG',              '#ea580c', /^MT(MS|DI|CK|DO)$/],
    ['USB',               '#1d4ed8', /^USB/],
    ['clock / 32k crystal', '#57534e', /^(XTAL|CLK_OUT)/],
    ['analog sensor',     '#65a30d', /^SENSOR/],
    ['flash supply',      '#6b7280', /^VDD/],
  ];
  const FUNC_COLOR_OTHER = '#6b7280';
  const FUNC_KIND_OTHER = 'other'; // the legend/filter text of the functions no row matches
  const funcRow = (name) => FUNC_COLORS.find(([, , re]) => re.test(name));
  const funcColor = (name) => { const r = funcRow(name); return r ? r[1] : FUNC_COLOR_OTHER; };
  /** the kind of a function = its legend text (the filter works on it, colors can be shared by kinds) */
  const funcKind = (name) => { const r = funcRow(name); return r ? r[0] : FUNC_KIND_OTHER; };
  /** function filter (the checkboxes of the legend, both windows): state.funcHide lists the kinds NOT shown, so
      all kinds are shown by default, also kinds added later */
  const funcShown = (name) => !(state.funcHide || []).includes(funcKind(name));

  // the color as text color, or as background (white text on it): checkbox "colors as background", both windows
  const FUNC_BG_TEXT = '#ffffff';
  const FUNC_BG_PAD_X = 4;   // px between the text and the left/right edge of its color block (the names move apart as much)
  const FUNC_BG_PAD_Y = 2;   // px between the text and the top/bottom edge of its color block
  const FUNC_BG_RADIUS = 3;  // px, the rounded corners of the block
  const funcStyle = (c) => (state.funcBg
    ? { background: c, color: FUNC_BG_TEXT, padding: `${FUNC_BG_PAD_Y}px ${FUNC_BG_PAD_X}px`, borderRadius: `${FUNC_BG_RADIUS}px`, display: 'inline-block', margin: '1px 0' }
    : { color: c });

  /** the function color legend and filter: one checkbox per kind that occurs in names (all functions of the chip /
      board, not only the shown ones, so a hidden kind can be chosen again), "all" / "none" */
  function funcLegend(names) {
    const used = new Set(names.map(funcKind));
    const kinds = [...FUNC_COLORS.map(([t, c]) => [t, c]), [FUNC_KIND_OTHER, FUNC_COLOR_OTHER]].filter(([t]) => used.has(t));
    const setHidden = (hide) => { state.funcHide = hide; save(); renderTable(); renderImage(); };
    const hidden = () => state.funcHide || [];
    const items = kinds.map(([t, c]) => {
      const cb = newEl('input', { type: 'checkbox' });
      cb.checked = !hidden().includes(t);
      cb.addEventListener('change', () => setHidden(cb.checked ? hidden().filter((k) => k !== t) : [...hidden(), t]));
      return newEl('label', { cls: 'po-leg' + (cb.checked ? '' : ' po-off'), title: 'show the ' + t + ' functions' }, cb,
        newEl('span', { styles: funcStyle(c), text: t }));
    });
    const btn = (text, title, hide) => newEl('button', { cls: 'cmd-btn po-fbtn', text, title, onclick: () => setHidden(hide) });
    return newEl('div', { cls: 'po-legend po-funclegend' }, newEl('span', { cls: 'po-leg', text: 'functions:' }), ...items,
      btn('all', 'show all kinds', []), btn('none', 'hide all kinds (then choose some)', kinds.map(([t]) => t)));
  }

  // The boards: drawn here from their pin order with the live pin state of the device, or a picture from the vendor's
  // documentation. A drawn board is generated from facts (which GPIO is on which pin), not copied from a picture.
  // Pins: "silk:gpio" ("GND", "3V3" ... without a GPIO). left/right: top to bottom (top = the antenna / USB end as
  // in the vendor's pictures), bottom: left to right (the bottom row of a module), under: pads on the underside.
  // Pin orders checked 2026-12-05 against: Espressif esp-dev-kits DevKitC V4 header tables J2/J3, the ESP32-WROOM-32,
  // WROOM-32E/UE and WROVER-E/IE datasheets (pin definition tables), Seeed's XIAO ESP32C3 pinout, Waveshare's
  // ESP32-C3-Zero / C6-Zero pinouts, and for the DEVKIT V1 the 30 pin board of the user (botland 8893).
  // Teensy 4.0 / 4.1 (2026-12-26): the PJRC pin cards (USB at the top, the pin numbers are the silk) and the pad
  // order of Teensyduino 1.162 core_pins.h. "funcs" = the key of the pin function table (pinfuncs.js) when it is
  // not the chip name, "pinPrefix" = the name of a pin number on the board (default GPIO).
  const MOD_LEFT = ['GND', '3V3', 'EN', 'VP:36', 'VN:39', 'IO34:34', 'IO35:35', 'IO32:32', 'IO33:33', 'IO25:25', 'IO26:26', 'IO27:27', 'IO14:14', 'IO12:12'];
  const MOD_RIGHT = (io16, io17) => ['GND', 'IO23:23', 'IO22:22', 'TXD0:1', 'RXD0:3', 'IO21:21', 'NC', 'IO19:19', 'IO18:18', 'IO5:5', io17, io16, 'IO4:4', 'IO0:0'];
  const BOARDS = [
    { id: 'esp32-devkit-v1-30', name: 'ESP32 DEVKIT V1, 30 pins (DOIT type)', envs: ['esp32dev'],
      chip: 'ESP32', topText: 'antenna', bottomText: 'micro USB · EN · BOOT',
      left: ['EN', 'VP:36', 'VN:39', 'D34:34', 'D35:35', 'D32:32', 'D33:33', 'D25:25', 'D26:26', 'D27:27', 'D14:14', 'D12:12', 'D13:13', 'GND', 'VIN'],
      right: ['D23:23', 'D22:22', 'TX0:1', 'RX0:3', 'D21:21', 'D19:19', 'D18:18', 'D5:5', 'TX2:17', 'RX2:16', 'D4:4', 'D2:2', 'D15:15', 'GND', '3V3'],
      notes: { 2: 'blue LED on the board' } },
    { id: 'esp32-devkitc-v4', name: 'ESP32-DevKitC V4, 38 pins (WROOM or WROVER)', envs: [],
      chip: 'ESP32', topText: 'antenna', bottomText: 'micro USB · EN · Boot',
      left: ['3V3', 'EN', 'VP:36', 'VN:39', 'IO34:34', 'IO35:35', 'IO32:32', 'IO33:33', 'IO25:25', 'IO26:26', 'IO27:27', 'IO14:14', 'IO12:12', 'GND', 'IO13:13', 'D2:9', 'D3:10', 'CMD:11', '5V'],
      right: ['GND', 'IO23:23', 'IO22:22', 'TX:1', 'RX:3', 'IO21:21', 'GND', 'IO19:19', 'IO18:18', 'IO5:5', 'IO17:17', 'IO16:16', 'IO4:4', 'IO0:0', 'IO2:2', 'IO15:15', 'D1:8', 'D0:7', 'CLK:6'],
      notes: { 0: 'Boot button', 6: 'flash (do not use)', 16: 'PSRAM on WROVER modules', 17: 'PSRAM on WROVER modules' } },
    { id: 'xiao-esp32c3-drawn', name: 'Seeed XIAO ESP32C3', envs: ['seeed_xiao_esp32c3'],
      chip: 'ESP32-C3', topText: 'USB-C', bottomText: 'BOOT (GPIO9) · RESET',
      left: ['D0:2', 'D1:3', 'D2:4', 'D3:5', 'D4:6', 'D5:7', 'D6:21'],
      right: ['5V', 'GND', '3V3', 'D10:10', 'D9:9', 'D8:8', 'D7:20'],
      notes: { 9: 'BOOT button', 20: 'UART0 RX', 21: 'UART0 TX' } },
    { id: 'waveshare-c3-zero-drawn', name: 'Waveshare ESP32-C3-Zero', envs: ['waveshare_esp32c3_zero'],
      chip: 'ESP32-C3', topText: 'USB-C', bottomText: 'BOOT (GPIO9) · RESET',
      left: ['5V', 'GND', '3V3', 'GP0:0', 'GP1:1', 'GP2:2', 'GP3:3', 'GP4:4', 'GP5:5'],
      right: ['GP21:21', 'GP20:20', 'GP19:19', 'GP18:18', 'GP10:10', 'GP9:9', 'GP8:8', 'GP7:7', 'GP6:6'],
      notes: { 9: 'BOOT button', 10: 'WS2812 RGB LED (DIN)', 18: 'USB D-', 19: 'USB D+', 20: 'UART0 RX', 21: 'UART0 TX' } },
    { id: 'esp32c3-wroom-02u-drawn', name: 'ESP32-C3-WROOM-02U module (4 MB, also WROOM-02)', envs: ['esp32c3_wroom_02u'],
      chip: 'ESP32-C3', topText: 'U.FL antenna (02U) / PCB antenna (02)', bottomText: 'pad 19 under the module: GND',
      left: ['3V3', 'EN', 'IO4:4', 'IO5:5', 'IO6:6', 'IO7:7', 'IO8:8', 'IO9:9', 'GND'],
      right: ['IO0:0', 'IO1:1', 'IO2:2', 'IO3:3', 'IO19:19', 'IO18:18', 'TXD0:21', 'RXD0:20', 'IO10:10'],
      notes: { 2: 'strapping: keep high at boot', 8: 'strapping: high for the serial download', 9: 'BOOT: low at reset = download mode',
               18: 'USB D-', 19: 'USB D+', 20: 'UART0 RX (flashing)', 21: 'UART0 TX (flashing)' } },
    { id: 'waveshare-c6-zero-drawn', name: 'Waveshare ESP32-C6-Zero',
 envs: ['waveshare_esp32c6_zero_4mb', 'waveshare_esp32c6_zero_8mb'],
      chip: 'ESP32-C6', topText: 'USB-C', bottomText: 'RST · BOOT (GPIO9)',
      left: ['5V', 'GND', '3V3', 'GP0:0', 'GP1:1', 'GP2:2', 'GP3:3', 'GP4:4', 'GP5:5'],
      right: ['TX:16', 'RX:17', 'GP14:14', 'GP15:15', 'GP18:18', 'GP19:19', 'GP20:20', 'GP21:21', 'GP22:22'],
      under: ['13:13', '12:12', '23:23', '9:9', '8:8', '7:7', '6:6'],
      notes: { 8: 'WS2812 RGB LED (DIN)', 9: 'BOOT button', 16: 'UART0 TX', 17: 'UART0 RX' } },
    { id: 'teensy41-drawn', name: 'Teensy 4.1 (native Ethernet)', envs: ['teensy41'],
      chip: 'i.MX RT1062', funcs: 'teensy41', pinPrefix: 'pin ', topText: 'micro USB', bottomText: 'micro SD socket (pins 42-47)',
      left: ['GND', '0:0', '1:1', '2:2', '3:3', '4:4', '5:5', '6:6', '7:7', '8:8', '9:9', '10:10', '11:11', '12:12', '3V3', '24:24', '25:25', '26:26', '27:27', '28:28', '29:29', '30:30', '31:31', '32:32'],
      right: ['VIN', 'GND', '3V3', '23:23', '22:22', '21:21', '20:20', '19:19', '18:18', '17:17', '16:16', '15:15', '14:14', '13:13', 'GND', '41:41', '40:40', '39:39', '38:38', '37:37', '36:36', '35:35', '34:34', '33:33'],
      under: ['48:48', '49:49', '50:50', '51:51', '52:52', '53:53', '54:54'],
      notes: { 13: 'orange LED on the board', 48: 'pad for the extra PSRAM/flash chip (underside)', 49: 'pad for the extra PSRAM/flash chip (underside)', 50: 'pad for the extra PSRAM/flash chip (underside)', 51: 'pad for the extra PSRAM/flash chip (underside)', 52: 'pad for the extra PSRAM/flash chip (underside)', 53: 'pad for the extra PSRAM/flash chip (underside)', 54: 'pad for the extra PSRAM/flash chip (underside)' } },
    { id: 'teensy40-drawn', name: 'Teensy 4.0', envs: ['teensy40'],
      chip: 'i.MX RT1062', funcs: 'teensy40', pinPrefix: 'pin ', topText: 'micro USB', bottomText: 'pins 24-39: pads on the underside',
      left: ['GND', '0:0', '1:1', '2:2', '3:3', '4:4', '5:5', '6:6', '7:7', '8:8', '9:9', '10:10', '11:11', '12:12'],
      right: ['VIN', 'GND', '3V3', '23:23', '22:22', '21:21', '20:20', '19:19', '18:18', '17:17', '16:16', '15:15', '14:14', '13:13'],
      under: ['24:24', '25:25', '26:26', '27:27', '28:28', '29:29', '30:30', '31:31', '32:32', '33:33', '34:34', '35:35', '36:36', '37:37', '38:38', '39:39'],
      notes: { 13: 'orange LED on the board', 34: 'SD card pad (underside)', 35: 'SD card pad (underside)', 36: 'SD card pad (underside)', 37: 'SD card pad (underside)', 38: 'SD card pad (underside)', 39: 'SD card pad (underside)' } },
    // raw modules (soldered on an own board): the module pins 1-14 left, 15-24 bottom, 38-25 right (top view)
    { id: 'mod-wroom-32e', name: 'module ESP32-WROOM-32E / 32UE', envs: [],
      chip: 'ESP32', topText: 'antenna', bottomText: '',
      left: MOD_LEFT, bottom: ['GND', 'IO13:13', 'NC', 'NC', 'NC', 'NC', 'NC', 'NC', 'IO15:15', 'IO2:2'], right: MOD_RIGHT('IO16:16', 'IO17:17'),
      notes: { 0: 'strapping (boot mode)', 2: 'strapping (boot mode)' } },
    { id: 'mod-wroom-32', name: 'module ESP32-WROOM-32 (old, flash pins out)', envs: [],
      chip: 'ESP32', topText: 'antenna', bottomText: '',
      left: MOD_LEFT, bottom: ['GND', 'IO13:13', 'SD2:9', 'SD3:10', 'CMD:11', 'CLK:6', 'SD0:7', 'SD1:8', 'IO15:15', 'IO2:2'], right: MOD_RIGHT('IO16:16', 'IO17:17'),
      notes: { 6: 'flash (do not use)', 7: 'flash (do not use)', 8: 'flash (do not use)', 9: 'flash (do not use)', 10: 'flash (do not use)', 11: 'flash (do not use)' } },
    { id: 'mod-wrover-e', name: 'module ESP32-WROVER-E / IE', envs: ['esp32wroverIE_F8R8'],
      chip: 'ESP32', topText: 'antenna', bottomText: '',
      left: MOD_LEFT, bottom: ['GND', 'IO13:13', 'NC', 'NC', 'NC', 'NC', 'NC', 'NC', 'IO15:15', 'IO2:2'], right: MOD_RIGHT('NC', 'NC'),
      notes: { 0: 'strapping (boot mode)', 2: 'strapping (boot mode)' } },
    // the vendors' pictures (loaded from the internet)
    { id: 'esp32-devkitc', name: 'picture: ESP32-DevKitC V4 (Espressif)', envs: [],
      source: 'https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html',
      images: [{ label: 'pin layout', url: 'https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/_images/esp32_devkitC_v4_pinlayout.png' }] },
    { id: 'xiao-esp32c3', name: 'picture: Seeed XIAO ESP32C3 (Seeed)', envs: [],
      source: 'https://wiki.seeedstudio.com/XIAO_ESP32C3_Getting_Started/',
      images: [
        { label: 'front', url: 'https://files.seeedstudio.com/wiki/XIAO_WiFi/XIAO_ESP32-C3_front_pinout.png' },
        { label: 'back', url: 'https://files.seeedstudio.com/wiki/XIAO_WiFi/XIAO_ESP32-C3_back_pinout.png' },
      ] },
    { id: 'waveshare-c3-zero', name: 'picture: Waveshare ESP32-C3-Zero (Waveshare)', envs: [],
      source: 'https://docs.waveshare.com/ESP32-C3-Zero',
      images: [{ label: 'pinout', url: 'https://docs.waveshare.com/assets/images/ESP32-C3-Zero-Pinout-c3426b401a37b8255c56fe67d09708d6.webp' }] },
    { id: 'waveshare-c6-zero', name: 'picture: Waveshare ESP32-C6-Zero (Waveshare)', envs: [],
      source: 'https://docs.waveshare.com/ESP32-C6-Zero',
      images: [{ label: 'pinout', url: 'https://docs.waveshare.com/assets/images/ESP32-C6-Zero-Pinout-41ae7de71386ab087c63bd6775b38a81.webp' }] },
    { id: 'custom', name: 'other: picture URL …', envs: [], images: [] },
  ];

  // the functions shown as capabilities (the protocols are matrix capable on most pins, shown in the hover text)
  const CAPS = ['OUT', 'IN', 'AIN', 'AOUT', 'TOUCH'];
  const PROTOS = ['I2C', 'UART', 'SPI', 'PWM', 'PULSE'];

  let listWin = null;      // AppWindow: the GPIO list
  let boardWin = null;     // AppWindow: the drawn board / picture
  let gpio = null;          // hal/meta/gpio answer
  let state = load();       // { board, customUrl, image, onlyFree, listFuncs, boardFuncs }

  function load() {
    try { return Object.assign({ board: '', customUrl: '', image: 0, onlyFree: false, listFuncs: false, boardFuncs: false, funcBg: false, funcHide: [] }, JSON.parse(localStorage.getItem(STORE_KEY) || '{}')); }
    catch (e) { return { board: '', customUrl: '', image: 0, onlyFree: false, listFuncs: false, boardFuncs: false, funcBg: false, funcHide: [] }; }
  }
  function save() { try { localStorage.setItem(STORE_KEY, JSON.stringify(state)); } catch (e) { /* private mode */ } }

  const bits = () => {
    const m = {};
    if (gpio && gpio.PinModes) for (const [k, v] of Object.entries(gpio.PinModes)) m[k] = parseInt(v, 16);
    return m;
  };

  /** pin -> users: the file open in the Config/System tab when that tab has one loaded (also unsaved changes, with
      the field), else the cfg running on the device (hal/meta/gpio "used": the uid path of each pin) */
  function configUsers() {
    try {
      const ed = (window.ConfigTab && ConfigTab.pinUsage) ? ConfigTab.pinUsage() : null;
      if (ed) return { file: ed.file + ' (editor)', map: ed.map };
    } catch (e) { /* fall back to the device */ }
    if (gpio && gpio.used && Object.keys(gpio.used).length) {
      const map = new Map(Object.entries(gpio.used).map(([p, uid]) => [Number(p), [uid]]));
      return { file: '/hal/cfg.json (running)', map };
    }
    return null;
  }

  function renderTable() {
    const wrap = el('po-table');
    if (!wrap) return; // the list window is not built
    wrap.replaceChildren();
    if (!gpio) { wrap.append(newEl('div', { cls: 'po-note', text: 'no GPIO list (not connected?)' })); return; }
    const b = bits();
    const usage = configUsers();
    if (el('po-chip')) el('po-chip').textContent = `${gpio.variant || gpio.MCU || ''}` + (usage ? ` · used by: ${usage.file}` : '');
    const table = newEl('table');
    const cols = ['GPIO', 'can', 'hardware', 'notes', 'used by'];
    if (state.listFuncs) cols.push('all functions (IO MUX, analog, RTC/LP)');
    table.append(newEl('tr', {}, ...cols.map((t) => newEl('th', { text: t }))));
    const pins = Object.keys(gpio.list).map(Number).sort((x, y) => x - y);
    const listNames = []; // all functions of the listed pins (also the filtered out ones), for the legend/filter
    for (const p of pins) {
      const mask = parseInt(gpio.list[p], 16);
      const has = (n) => b[n] !== undefined && (mask & b[n]) !== 0;
      const bad = has('Reserved');
      const users = [];
      if (gpio.locked && gpio.locked[p]) users.push(`🔒 ${gpio.locked[p]} (sys)`);
      if (usage && usage.map.get(p)) users.push(...usage.map.get(p));
      if (state.onlyFree && (bad || users.length)) continue;

      const notes = [];
      if (bad) notes.push('reserved (flash/PSRAM/USB)');
      if (has('LOW2BOOT')) notes.push('boot: must be low');
      else if (has('HIGH2BOOT')) notes.push('boot: must be high');
      else if (has('SpecialAtBoot') && !bad) notes.push('strapping/boot');
      if (has('UARTFLASH')) notes.push('UART0 (flash/log)');
      if (has('JTAG')) notes.push('JTAG');
      if (has('UNDERSIDE')) notes.push('underside pad');

      const caps = CAPS.filter(has).join(' ');
      const protos = PROTOS.filter(has).join(' ');
      const tr = newEl('tr', { cls: bad ? 'po-bad' : (users.length ? 'po-used' : '') },
        newEl('td', { cls: 'po-pin', text: String(p) }),
        newEl('td', { text: bad ? '' : caps, title: protos ? `matrix: ${protos}` : '' }),
        newEl('td', { text: (gpio.hw && gpio.hw[p]) || '' }),
        newEl('td', { cls: notes.length ? 'po-warn' : '', text: notes.join(', ') }),
        newEl('td', { text: users.join(', ') }));
      if (state.listFuncs) {
        const td = newEl('td', { cls: 'po-funcs' });
        const all = pinFunctions(gpio.variant, p).slice(1);
        listNames.push(...all);
        all.filter(funcShown).forEach((f, k) => {
          if (k) td.append(FUNC_SEP_LIST);
          td.append(newEl('span', { styles: funcStyle(funcColor(f)), text: f }));
        });
        tr.append(td);
      }
      table.append(tr);
    }
    wrap.append(table);
    if (state.listFuncs) wrap.append(funcLegend(listNames));
  }

  function boardOf(id) { return BOARDS.find((x) => x.id === id) || null; }

  // ── drawn board: SVG from the header order + the live state of each GPIO ──
  const SVGNS = 'http://www.w3.org/2000/svg';
  function svg(tag, attrs = {}, text) {
    const e = document.createElementNS(SVGNS, tag);
    for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
    if (text !== undefined) e.textContent = text;
    return e;
  }

  /** the state of one GPIO for the drawing: { cls, label, title } */
  function pinState(gpioNum) {
    if (!gpio || !gpio.list || gpio.list[gpioNum] === undefined) return { cls: 'po-s-na', note: 'not in the GPIO list of this chip' };
    const b = bits();
    const mask = parseInt(gpio.list[gpioNum], 16);
    const has = (n) => b[n] !== undefined && (mask & b[n]) !== 0;
    const usage = configUsers();
    const users = [];
    if (gpio.locked && gpio.locked[gpioNum]) users.push(`🔒 ${gpio.locked[gpioNum]}`);
    if (usage && usage.map.get(gpioNum)) users.push(...usage.map.get(gpioNum));
    const notes = [];
    if (has('LOW2BOOT')) notes.push('boot: must be low');
    else if (has('HIGH2BOOT')) notes.push('boot: must be high');
    if (has('UARTFLASH')) notes.push('UART0');
    const caps = CAPS.filter(has).join(' ');
    let cls = 'po-s-free';
    if (has('Reserved')) cls = 'po-s-bad';
    else if (gpio.locked && gpio.locked[gpioNum]) cls = 'po-s-locked';
    else if (users.length) cls = 'po-s-used';
    else if (notes.length) cls = 'po-s-boot';
    return { cls, users, notes, caps: has('Reserved') ? 'reserved' : caps, hw: (gpio.hw && gpio.hw[gpioNum]) || '' };
  }

  function drawBoard(board) {
    const rows = Math.max(board.left.length, board.right.length);
    const bottom = board.bottom || [];
    const under = board.under || [];
    // "all functions": the functions of each pin (pinfuncs.js, by the chip of the board) beside it, the drawing widens for them
    const gpioOf = (e) => { const n = e.split(':')[1]; return n === undefined ? null : Number(n); };
    const funcKey = board.funcs || board.chip; // the pin function table (pinfuncs.js)
    const pinName = (n) => (board.pinPrefix || 'GPIO') + n; // GPIO2 (ESP), pin 2 (Teensy)
    const funcsOf = (n) => (state.boardFuncs && n !== null ? pinFunctions(funcKey, n).slice(1).filter(funcShown) : []);
    const CHAR_W = 5.4; // ~ the width of one character of .po-extra (9px)
    // in characters: the names + separators, with background also the padding of each block (2 * FUNC_BG_PAD_X)
    const funcsLen = (n) => { const f = funcsOf(n); return f.length ? f.join(FUNC_SEP_BOARD).length + (state.funcBg ? f.length * 2 * FUNC_BG_PAD_X / CHAR_W : 0) : 0; };
    // all functions of the pins of the board (also the filtered out ones), for the legend/filter
    const boardNames = [...board.left, ...board.right, ...bottom, ...under].map(gpioOf).filter((n) => n !== null)
      .flatMap((n) => pinFunctions(funcKey, n).slice(1));
    const userLen = (n) => (n === null || !state.boardFuncs ? 0 : ((pinState(n).users || []).join(', ').length + 2 + USER_SEP_BOARD.length));
    const longest = (list) => list.reduce((m, e) => Math.max(m, funcsLen(gpioOf(e)) + userLen(gpioOf(e))), 0);
    const sideFuncs = longest([...board.left, ...board.right]);
    const rowH = 24, top = 46, colW = 22;
    const margin = Math.max(215, sideFuncs ? 26 + 54 + sideFuncs * CHAR_W + 12 : 0);
    const bottomFuncs = longest(bottom) * CHAR_W;
    const bodyW = Math.max(under.length ? 200 : 120, (bottom.length + 1) * colW); // pads on the underside: a column in the middle
    const bodyL = margin, bodyR = margin + bodyW, W = bodyR + margin;
    const sideEnd = top + rows * rowH;                    // below the last side pin
    const bottomY = sideEnd + (bottom.length ? 40 : 0);    // the bottom row of a module (room for its rotated silk names)
    const H = bottomY + (bottom.length ? 74 + (bottomFuncs ? bottomFuncs + 8 : 0) : 40) + (under.length ? 16 : 0);
    const cx = (bodyL + bodyR) / 2;
    // scales with the window (viewBox, aspect kept)
    const root = svg('svg', { viewBox: `0 0 ${W} ${H}`, width: '100%', height: '100%', preserveAspectRatio: 'xMidYMid meet', class: 'po-svg', role: 'img', 'aria-label': board.name });
    const bodyBottom = bottom.length ? bottomY + 8 : H - 8;
    root.append(svg('rect', { x: bodyL - 14, y: 8, width: bodyW + 28, height: bodyBottom - 8, rx: 10, class: 'po-board' }));
    root.append(svg('rect', { x: bodyL + 8, y: 14, width: bodyW - 16, height: 24, rx: 3, class: 'po-ant' }));
    root.append(svg('text', { x: cx, y: 30, class: 'po-boardtxt', 'text-anchor': 'middle' }, board.topText || ''));
    if (board.bottomText) root.append(svg('text', { x: cx, y: bodyBottom - 10, class: 'po-boardtxt', 'text-anchor': 'middle' }, board.bottomText));
    root.append(svg('text', { x: cx, y: under.length ? sideEnd + 14 : top + rows * rowH / 2, class: 'po-chiptxt', 'text-anchor': 'middle' }, board.chip || ''));

    /** one pin: a group placed at the pin (translate), the circle at its origin and every text relative to it,
        vertically centered on the pin (dominant-baseline central): the texts can not drift from the pin whatever
        their font size. Outside: the GPIO, then the hardware signal / user; inside: the silk name. */
    const OUT_GAP = 26;   // from the pin center to the outside text (the board edge is 14 from the pin: ~12 px free)
    const IN_GAP = 11;    // from the pin center to the silk name inside
    const pin = (entry, px, py, dir) => {
      const [silk, num] = entry.split(':');
      const gpioNum = num === undefined ? null : Number(num);
      const st = gpioNum === null ? { cls: /GND/.test(silk) ? 'po-s-gnd' : (silk === 'NC' ? 'po-s-na' : 'po-s-pwr') } : pinState(gpioNum);
      const g = svg('g', { class: 'po-pin ' + st.cls, transform: `translate(${px} ${py})` });
      g.append(svg('circle', { cx: 0, cy: 0, r: dir === 'under' ? 5 : 6 }));
      const out = gpioNum === null ? '' : pinName(gpioNum);
      const funcs = funcsOf(gpioNum);
      const extra = gpioNum === null ? '' : [st.hw, (st.users || []).join(', ')].filter(Boolean).join('  ');
      // all functions: the user (if any), then the full list instead of the hardware signal (it is one of them)
      const users = gpioNum === null ? '' : (st.users || []).join(', ');
      const short = extra.length > 26 ? extra.slice(0, 25) + '…' : extra;
      const t = (attrs, text) => svg('text', Object.assign({ 'dominant-baseline': 'central' }, attrs), text);
      /** the functions as one text, each name its own tspan in its color (funcColor), [user] first */
      const funcText = (attrs) => {
        const e = t(attrs);
        if (users) { e.append(svg('tspan', {}, `[${users}]`)); e.append(svg('tspan', {}, USER_SEP_BOARD)); }
        funcs.forEach((f, k) => {
          if (k) e.append(svg('tspan', {}, FUNC_SEP_BOARD));
          // with background: moved by the padding of the block before it and its own (a rect takes no room in a text)
          const dx = k ? 2 * FUNC_BG_PAD_X : (users ? FUNC_BG_PAD_X : 0);
          e.append(svg('tspan', state.funcBg ? { fill: FUNC_BG_TEXT, class: 'po-fn', 'data-c': funcColor(f), dx } : { fill: funcColor(f) }, f));
        });
        return e;
      };
      if (dir === 'left' || dir === 'right') {
        const s = dir === 'left' ? -1 : 1; // the outside direction
        const anchorOut = dir === 'left' ? 'end' : 'start';
        const anchorIn = dir === 'left' ? 'start' : 'end';
        g.append(t({ x: -s * IN_GAP, y: 0, class: 'po-silk', 'text-anchor': anchorIn }, silk));
        if (out) g.append(t({ x: s * OUT_GAP, y: 0, class: 'po-gpio', 'text-anchor': anchorOut }, out));
        if (funcs.length) g.append(funcText({ x: s * (OUT_GAP + 54), y: 0, class: 'po-extra', 'text-anchor': anchorOut }));
        // all functions, none of the chosen kinds: only the user (the hardware signal may be a filtered out function)
        else if (state.boardFuncs) { if (users) g.append(t({ x: s * (OUT_GAP + 54), y: 0, class: 'po-extra', 'text-anchor': anchorOut }, `[${users}]`)); }
        else if (short) g.append(t({ x: s * (OUT_GAP + 54), y: 0, class: 'po-extra', 'text-anchor': anchorOut }, short));
      } else if (dir === 'bottom') {
        // rotated with the group: the silk name upwards into the module, the GPIO downwards out of it
        g.append(t({ x: IN_GAP, y: 0, class: 'po-silk', 'text-anchor': 'start', transform: 'rotate(-90)' }, silk));
        if (out) g.append(t({ x: OUT_GAP, y: 0, class: 'po-gpio', 'text-anchor': 'start', transform: 'rotate(90)' }, out));
        if (funcs.length) g.append(funcText({ x: OUT_GAP + 46, y: 0, class: 'po-extra', 'text-anchor': 'start', transform: 'rotate(90)' }));
      } else { // under: a pad on the underside, its GPIO to the left inside the board
        if (out) g.append(t({ x: -9, y: 0, class: 'po-silk', 'text-anchor': 'end' }, out));
      }
      const allF = gpioNum === null ? [] : pinFunctions(funcKey, gpioNum).slice(1);
      const tip = gpioNum === null ? silk : [`${silk} = ${pinName(gpioNum)}` + (dir === 'under' ? ' (pad on the underside)' : ''), st.caps, st.hw,
        allF.length ? 'functions: ' + allF.join(FUNC_SEP_TIP) : '',
        ...(st.notes || []), ...(st.users || []).map((u) => 'used: ' + u), board.notes && board.notes[gpioNum]].filter(Boolean).join('\n');
      g.append(svg('title', {}, tip));
      root.append(g);
    };
    board.left.forEach((e, i) => pin(e, bodyL, top + i * rowH + rowH / 2, 'left'));
    board.right.forEach((e, i) => pin(e, bodyR, top + i * rowH + rowH / 2, 'right'));
    bottom.forEach((e, i) => pin(e, bodyL + (i + 1) * colW, bottomY, 'bottom'));
    if (under.length) {
      const ux = cx + 24, uy0 = top + (rows - under.length * 0.8) * rowH / 2;
      root.append(svg('text', { x: ux, y: uy0 - 2, class: 'po-boardtxt', 'text-anchor': 'middle' }, 'underside'));
      under.forEach((e, i) => pin(e, ux, uy0 + i * rowH * 0.8 + 10, 'under'));
    }

    const legend = newEl('div', { cls: 'po-legend' },
      ...[['po-s-free', 'free'], ['po-s-used', 'used in the cfg'], ['po-s-locked', 'locked by /sys/cfg.json'], ['po-s-boot', 'boot/UART0 pin'],
        ['po-s-bad', 'reserved'], ['po-s-pwr', 'power'], ['po-s-gnd', 'GND'], ['po-s-na', 'not connected']]
        .map(([c, t]) => newEl('span', { cls: 'po-leg ' + c }, newEl('i'), t)));
    const notes = Object.entries(board.notes || {}).map(([p, t]) => `${pinName(p)}: ${t}`).join(' · ');
    return newEl('div', { cls: 'po-draw' }, newEl('div', { cls: 'po-svgbox' }, root), legend, state.boardFuncs ? funcLegend(boardNames) : null, notes ? newEl('div', { cls: 'po-note', text: notes }) : null,
      newEl('div', { cls: 'po-note', text: 'drawn from the pin order and the live GPIO state of this device (hover a pin for details)' }));
  }

  /** "colors as background" in the drawing: a tspan can not have a background, so a rounded rect of its color is put
      behind each function name (.po-fn), measured when the drawing is in the page, with the transform of its text
      (the rotated bottom row too). Hidden window (nothing measured): skipped, the next render does it. */
  function funcBackgrounds(box) {
    if (!state.funcBg) return;
    for (const ts of box.querySelectorAll('tspan.po-fn')) {
      let b;
      try { b = ts.getBBox(); } catch (e) { return; }
      if (!b.width) return;
      const text = ts.parentNode;
      const r = svg('rect', { x: b.x - FUNC_BG_PAD_X, y: b.y - FUNC_BG_PAD_Y, width: b.width + 2 * FUNC_BG_PAD_X,
        height: b.height + 2 * FUNC_BG_PAD_Y, rx: FUNC_BG_RADIUS, fill: ts.getAttribute('data-c') });
      if (text.getAttribute('transform')) r.setAttribute('transform', text.getAttribute('transform'));
      text.parentNode.insertBefore(r, text);
    }
  }

  function renderImage() {
    const board = boardOf(state.board);
    const box = el('po-img');
    if (!box) return; // the board window is not built
    box.replaceChildren();
    el('po-custom').hidden = !(board && board.id === 'custom');
    const tabs = el('po-imgtabs');
    tabs.replaceChildren();
    if (!board) { box.append(newEl('div', { cls: 'po-note', text: 'choose the board for its pinout picture' })); return; }
    if (board.left) { box.append(drawBoard(board)); funcBackgrounds(box); return; }

    let url = '';
    if (board.id === 'custom') {
      url = state.customUrl.trim();
      if (!url) { box.append(newEl('div', { cls: 'po-note', text: 'paste the URL of a pinout picture (also a file on the device, e.g. /fs?fs=littlefs&path=/pinout.png)' })); return; }
    } else {
      const i = Math.min(state.image || 0, board.images.length - 1);
      if (board.images.length > 1) {
        board.images.forEach((im, k) => tabs.append(newEl('button', { cls: 'cmd-btn' + (k === i ? ' active' : ''), text: im.label,
          onclick: () => { state.image = k; save(); renderImage(); } })));
      }
      url = board.images[i].url;
    }
    const img = newEl('img', { src: url, alt: 'pinout' });
    img.addEventListener('error', () => {
      box.replaceChildren(newEl('div', { cls: 'po-note err', text: 'the picture could not be loaded: no internet here, or the site does not allow showing it on other pages. ' }),
        newEl('a', { href: url, target: '_blank', rel: 'noopener', text: 'open it in a new tab' }));
    });
    box.append(newEl('a', { href: url, target: '_blank', rel: 'noopener', title: 'open the full size picture' }, img));
    if (board.source) box.append(newEl('div', { cls: 'po-src' }, 'source: ', newEl('a', { href: board.source, target: '_blank', rel: 'noopener', text: board.source })));
  }

  async function guessBoard() {
    if (state.board) return;
    try {
      const info = JSON.parse(await wsRequest('system/info', 'info', 5000));
      const env = info.build && info.build.env;
      const b = BOARDS.find((x) => x.envs.includes(env));
      if (b) { state.board = b.id; if (el('po-board')) el('po-board').value = b.id; renderImage(); } // not saved: a guess, not a choice
    } catch (e) { /* stays unselected */ }
  }

  async function refresh() {
    try { gpio = JSON.parse(await wsRequest('hal/meta/gpio', 'getAvailableGPIOs', 8000)); }
    catch (e) { /* keep the old list */ }
    renderTable();
    const b = boardOf(state.board);
    if (b && b.left) renderImage(); // the drawing shows the live state
  }

  /** "colors as background": one setting for both windows, the checkbox of the other window follows */
  function bgCheckbox(id) {
    const c = newEl('input', { type: 'checkbox', id });
    c.checked = !!state.funcBg;
    c.addEventListener('change', () => {
      state.funcBg = c.checked; save();
      for (const other of ['po-list-funcbg', 'po-board-funcbg']) if (el(other)) el(other).checked = c.checked;
      renderTable(); renderImage();
    });
    return c;
  }

  /** the GPIO list: what each pin of this chip can do and who uses it */
  function buildList() {
    listWin = new AppWindow({ id: 'po-list-win', title: 'GPIO list', resizable: true, width: 560, height: 560, x: 20, y: 80, persistKey: 'gpio-list' });
    const only = newEl('input', { type: 'checkbox', id: 'po-free' });
    only.checked = !!state.onlyFree;
    only.addEventListener('change', () => { state.onlyFree = only.checked; save(); renderTable(); });
    const funcs = newEl('input', { type: 'checkbox', id: 'po-list-funcs' });
    funcs.checked = !!state.listFuncs;
    funcs.addEventListener('change', () => { state.listFuncs = funcs.checked; save(); renderTable(); });
    const bg = bgCheckbox('po-list-funcbg');
    listWin.setBody(newEl('div', { cls: 'po-pane' },
      newEl('div', { cls: 'po-bar' },
        newEl('button', { cls: 'cmd-btn', text: '↻', title: 'read the GPIO list again (and the usage)', onclick: refresh }),
        newEl('label', {}, only, ' only free'),
        newEl('label', { title: 'every function of each pin: IO MUX, ADC/DAC/touch, RTC/LP (pinfuncs.js). Any signal can also go through the GPIO matrix.' }, funcs, ' all functions'),
        newEl('label', { title: 'the function colors as background instead of text color (both windows)' }, bg, ' colors as background'),
        newEl('span', { id: 'po-chip' })),
      newEl('div', { id: 'po-table' })));
  }

  /** the board: drawn with the live pin state, or a picture */
  function buildBoard() {
    boardWin = new AppWindow({ id: 'po-board-win', title: 'Pinout', resizable: true, width: 640, height: 680,
      x: Math.max(20, window.innerWidth - 680), y: 80, persistKey: 'gpio-pinout' });
    const sel = newEl('select', { id: 'po-board' }, newEl('option', { value: '', text: '— board —' }),
      ...BOARDS.map((b) => newEl('option', { value: b.id, text: b.name })));
    sel.value = state.board;
    sel.addEventListener('change', () => { state.board = sel.value; state.image = 0; save(); renderImage(); });
    const custom = newEl('input', { id: 'po-custom', type: 'url', placeholder: 'https://… or /fs?fs=littlefs&path=/pinout.png', value: state.customUrl });
    custom.addEventListener('change', () => { state.customUrl = custom.value; save(); renderImage(); });
    const funcs = newEl('input', { type: 'checkbox', id: 'po-board-funcs' });
    funcs.checked = !!state.boardFuncs;
    funcs.addEventListener('change', () => { state.boardFuncs = funcs.checked; save(); renderImage(); });
    const bg = bgCheckbox('po-board-funcbg');
    boardWin.setBody(newEl('div', { cls: 'po-pane' },
      newEl('div', { cls: 'po-bar' }, sel,
        newEl('label', { title: 'every function of each pin beside it (drawn boards), the drawing gets wider' }, funcs, ' all functions'),
        newEl('label', { title: 'the function colors as background instead of text color (both windows)' }, bg, ' colors as background'),
        newEl('span', { id: 'po-imgtabs' })),
      custom,
      newEl('div', { id: 'po-img' })));
    renderImage();
  }

  function openList() {
    if (!listWin) buildList();
    listWin.open();
    refresh();
  }

  function openBoard() {
    if (!boardWin) buildBoard();
    boardWin.open();
    refresh();
    guessBoard();
  }

  window.PinoutWindow = {
    /** both windows */
    open: () => { openList(); openBoard(); },
    toggleList: () => (listWin && listWin.isOpen() ? listWin.close() : openList()),
    toggleBoard: () => (boardWin && boardWin.isOpen() ? boardWin.close() : openBoard()),
    _boards: BOARDS,
  };
})();

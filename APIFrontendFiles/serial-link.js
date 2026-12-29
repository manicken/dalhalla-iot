// ── Web Serial: the whole API over a serial port, straight from the browser (no bridge, no network) ─────────────────
// Used when the page is opened from disk (file:///.../APIFrontendFiles/index.html) or with ?serial in the URL
// (e.g. on pc_sim at http://127.0.0.1:82/?serial). Chrome / Edge only (Web Serial). Does what
// tools/dalhal_serial_bridge.py does for its browser tabs (docs/API.md "Serial"):
//   - switches the device into the framed mode (system/serial/framed[/baud]) and pings it every few seconds,
//   - SerialSocket has the WebSocket interface main.js uses (send, close, readyState, onopen/onmessage/onclose):
//     a 'T' frame is a text message, a 'B' frame a binary one, so the rest of the GUI is the same,
//   - adds &chunk=4096 to fs/put (every upload part fits the receive buffer of the device),
//   - DTR and RTS are kept off (ESP32/ESP8266 boards with a USB-UART chip restart when they move).
// One page = one client (the device numbers the commands of its serial client itself, so no routing is needed).
// The extensions are read from the device (/api/ext over fs, ext-loader.js): a page from disk can not fetch files.

const SerialLink = (() => {
  const params = new URLSearchParams(location.search);
  const wanted = location.protocol === 'file:' || params.has('serial');
  const supported = 'serial' in navigator;

  const TEXT_BAUD = 115200;      // the text lines of the device
  const PING_MS = 3000;          // the device leaves the framed mode after 60 s without a frame
  const OFFLINE_MS = 30000;      // no frame for this long: the device is gone (long commands block it for seconds)
  const UPLOAD_CHUNK = 4096;     // fs/put parts: the receive buffer of the device ("max" 4200)
  const STORE = 'dalhal.serial'; // localStorage: { usbVendorId, usbProductId, baud }

  const settings = (() => { try { return JSON.parse(localStorage.getItem(STORE)) || {}; } catch (e) { return {}; } })();
  const save = () => { try { localStorage.setItem(STORE, JSON.stringify(settings)); } catch (e) { /* private mode */ } };
  let stopped = false;           // ⏏ pressed: no reconnect until a port is chosen again

  // ── frames: SLIP + CRC-16/CCITT-FALSE, the same as src/DALHAL/API/DALHAL_SerialFramed.cpp ──
  const END = 0xC0, ESC = 0xDB, ESC_END = 0xDC, ESC_ESC = 0xDD;
  const CRC_TABLE = (() => {
    const t = new Uint16Array(256);
    for (let i = 0; i < 256; i++) {
      let c = i << 8;
      for (let k = 0; k < 8; k++) c = c & 0x8000 ? ((c << 1) ^ 0x1021) & 0xFFFF : (c << 1) & 0xFFFF;
      t[i] = c;
    }
    return t;
  })();
  function crc16(bytes, len = bytes.length) {
    let crc = 0xFFFF;
    for (let i = 0; i < len; i++) crc = ((crc << 8) & 0xFFFF) ^ CRC_TABLE[((crc >> 8) ^ bytes[i]) & 0xFF];
    return crc;
  }
  /** one frame for the wire: END SLIP(type payload crc_hi crc_lo) END; type 'T' | 'B' | 'P' | 'X' */
  function encode(type, payload = new Uint8Array(0)) {
    const body = new Uint8Array(payload.length + 3);
    body[0] = type.charCodeAt(0);
    body.set(payload, 1);
    const crc = crc16(body, payload.length + 1);
    body[payload.length + 1] = crc >> 8;
    body[payload.length + 2] = crc & 0xFF;
    const out = [END];
    for (const b of body) {
      if (b === END) out.push(ESC, ESC_END);
      else if (b === ESC) out.push(ESC, ESC_ESC);
      else out.push(b);
    }
    out.push(END);
    return new Uint8Array(out);
  }
  /** cuts the received bytes at every END: onFrame(type, payload) for a valid frame, onText(bytes) for the rest */
  class Decoder {
    constructor(onFrame, onText) { this.buf = []; this.onFrame = onFrame; this.onText = onText; }
    feed(bytes) {
      for (const b of bytes) {
        if (b !== END) { this.buf.push(b); continue; }
        if (this.buf.length) this.finish(this.buf);
        this.buf = [];
      }
    }
    finish(raw) {
      const f = [];
      for (let i = 0; i < raw.length; i++) {
        if (raw[i] === ESC && i + 1 < raw.length && (raw[i + 1] === ESC_END || raw[i + 1] === ESC_ESC)) { f.push(raw[i + 1] === ESC_END ? END : ESC); i++; }
        else f.push(raw[i]);
      }
      const n = f.length;
      if (n >= 3 && crc16(f, n - 2) === ((f[n - 2] << 8) | f[n - 1])) this.onFrame(String.fromCharCode(f[0]), new Uint8Array(f.slice(1, n - 2)));
      else this.onText(new Uint8Array(raw));
    }
  }

  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const enc = new TextEncoder(), dec = new TextDecoder();

  /** the port to use: the one chosen last (same USB ids), else the only granted one; null = choose one (button) */
  async function grantedPort() {
    const ports = await navigator.serial.getPorts();
    const same = ports.find((p) => { const i = p.getInfo(); return i.usbVendorId === settings.usbVendorId && i.usbProductId === settings.usbProductId; });
    return same || (ports.length === 1 ? ports[0] : null);
  }
  /** the port chooser of the browser (needs a click) */
  async function choose() {
    const port = await navigator.serial.requestPort();
    const i = port.getInfo();
    settings.usbVendorId = i.usbVendorId; settings.usbProductId = i.usbProductId;
    save();
    stopped = false;
    return port;
  }
  const hex4 = (v) => (v === undefined ? '?' : v.toString(16).padStart(4, '0'));
  const portName = (port) => { const i = port.getInfo(); return i.usbVendorId !== undefined ? `USB ${hex4(i.usbVendorId)}:${hex4(i.usbProductId)}` : 'serial port'; };

  // ── the WebSocket look-alike ──
  class SerialSocket {
    constructor(port) {
      this.port = port;
      this.readyState = 0;            // CONNECTING, as WebSocket: 0 connecting, 1 open, 2 closing, 3 closed
      this.binaryType = 'arraybuffer';
      this.url = portName(port);
      this.error = '';                // why it closed (shown by main.js)
      this.onopen = this.onmessage = this.onclose = this.onerror = null;
      this.onDeviceText = null;       // text the firmware printed between frames (debug output)
      this.reader = null; this.writer = null; this.writeChain = Promise.resolve();
      this.mode = 'text';             // text: lines (the handshake), framed: frames
      this.lineBuf = '';
      this.lineWaiter = null;         // (line) => true when it was the one wanted
      this.pongWaiter = null;
      this.lastFrame = 0;
      this.pingTimer = null;
      this.decoder = new Decoder((t, p) => this.frame(t, p), (raw) => this.text(raw));
      this.start();
    }

    // ---- the port ----
    async open(baud) {
      if (this.readyState >= 2) throw new Error('closed'); // close() during the handshake: never open again
      await this.port.open({ baudRate: baud, bufferSize: 65536 });
      if (this.readyState >= 2) { await this.port.close().catch(() => {}); throw new Error('closed'); }
      // DTR/RTS off: RTS first, so the auto-reset transistors of ESP boards never see RTS on with DTR off
      try { await this.port.setSignals({ requestToSend: false }); await this.port.setSignals({ dataTerminalReady: false }); } catch (e) { /* not every port has them */ }
      this.writer = this.port.writable.getWriter();
      this.reader = this.port.readable.getReader();
      this.readLoop(this.reader);
    }
    async shut() {
      const r = this.reader, w = this.writer;
      this.reader = this.writer = null;
      try { if (r) { await r.cancel(); r.releaseLock(); } } catch (e) { /* gone */ }
      try { if (w) { await this.writeChain.catch(() => {}); w.releaseLock(); } } catch (e) { /* gone */ }
      try { await this.port.close(); } catch (e) { /* already closed */ }
    }
    async readLoop(reader) {
      try {
        for (;;) {
          const { value, done } = await reader.read();
          if (done) break;
          if (value && value.length) this.received(value);
        }
      } catch (e) {
        if (this.reader === reader) this.fail(`the serial port is gone (${e.message})`);
      }
    }
    write(bytes) {
      const w = this.writer;
      if (!w) return Promise.resolve();
      this.writeChain = this.writeChain.then(() => w.write(bytes)).catch((e) => this.fail(`write: ${e.message}`));
      return this.writeChain;
    }

    // ---- received bytes ----
    received(bytes) {
      if (this.mode === 'framed') { this.decoder.feed(bytes); return; }
      this.lineBuf += dec.decode(bytes, { stream: true });
      let i;
      while ((i = this.lineBuf.indexOf('\n')) >= 0) {
        const line = this.lineBuf.slice(0, i);
        this.lineBuf = this.lineBuf.slice(i + 1);
        if (this.lineWaiter && this.lineWaiter(line)) this.lineWaiter = null;
      }
      if (this.lineBuf.length > 8192) this.lineBuf = this.lineBuf.slice(-4096);
    }
    frame(type, payload) {
      this.lastFrame = Date.now();
      if (type === 'P') { if (this.pongWaiter) { this.pongWaiter(); this.pongWaiter = null; } return; }
      if (type === 'X') { this.fail('the device left the framed mode'); return; }
      if (this.readyState !== 1 || !this.onmessage) return;
      if (type === 'T') this.onmessage({ data: dec.decode(payload) });
      else if (type === 'B') this.onmessage({ data: payload.buffer.slice(payload.byteOffset, payload.byteOffset + payload.length) });
    }
    text(raw) {
      const t = dec.decode(raw).replace(/[\x00-\x08\x0e-\x1f]/g, '').trim();
      if (!t) return;
      console.log('device:', t);
      if (this.onDeviceText) this.onDeviceText(t);
    }

    // ---- the handshake: as the bridge (tools/dalhal_serial_bridge.py DeviceLink._handshake) ----
    waitLine(match, ms) {
      return new Promise((resolve) => {
        const timer = setTimeout(() => { this.lineWaiter = null; resolve(null); }, ms);
        this.lineWaiter = (line) => { const m = match(line); if (m) { clearTimeout(timer); resolve(m); return true; } return false; };
      });
    }
    waitPong(ms) {
      return new Promise((resolve) => {
        const timer = setTimeout(() => { this.pongWaiter = null; resolve(false); }, ms);
        this.pongWaiter = () => { clearTimeout(timer); resolve(true); };
      });
    }
    async start() {
      const baud = Number(settings.baud) || 0;
      try {
        await this.open(TEXT_BAUD);
        // still framed from before (a reload, the bridge)? An 'X' ends it, at the framed speed too
        if (baud) { await this.write(encode('X')); await sleep(300); await this.shut(); await this.open(baud); }
        await this.write(encode('X'));
        await sleep(300);
        if (baud) { await this.shut(); await this.open(TEXT_BAUD); }
        this.mode = 'text';
        this.lineBuf = '';
        const answerP = this.waitLine((line) => {
          const at = line.indexOf('{');
          if (line.indexOf('"framed":1') < 0 || at < 0) return null;
          try { return JSON.parse(line.slice(at).trim()); } catch (e) { return null; }
        }, 3000);
        await this.write(enc.encode('\r\nsystem/serial/framed' + (baud ? '/' + baud : '') + '\n'));
        const answer = await answerP;
        if (!answer) throw new Error('no answer (DALHAL not running? wrong port? another program has it?)');
        if (answer.baud) { await this.shut(); await this.open(answer.baud); } // the device switched after its answer line
        this.mode = 'framed';
        const pong = this.waitPong(2000);
        await this.write(encode('P', enc.encode('web')));
        if (!(await pong)) throw new Error('no answer in the framed mode');
        if (this.readyState !== 0) return; // closed meanwhile
        this.readyState = 1;
        this.url = `${portName(this.port)}${answer.baud ? ', ' + answer.baud + ' baud' : ''}`;
        this.lastFrame = Date.now();
        this.pingTimer = setInterval(() => {
          if (Date.now() - this.lastFrame > OFFLINE_MS) { this.fail('no answer for 30 s'); return; }
          this.write(encode('P'));
        }, PING_MS);
        if (this.onopen) this.onopen();
      } catch (e) {
        this.fail(e.message || String(e));
      }
    }

    // ---- the WebSocket interface ----
    send(data) {
      if (this.readyState !== 1) throw new Error('serial port not connected');
      if (typeof data === 'string') {
        if (data.startsWith('fs/put/') && data.indexOf('chunk=') < 0) data += `&chunk=${UPLOAD_CHUNK}`;
        this.write(encode('T', enc.encode(data)));
      } else {
        this.write(encode('B', data instanceof Uint8Array ? data : new Uint8Array(data)));
      }
    }
    /** leave: the device back to text lines ('X'), then the port is freed */
    close() {
      if (this.readyState >= 2) return;
      const wasOpen = this.readyState === 1;
      this.readyState = 2;
      (async () => {
        if (wasOpen) { await this.write(encode('X')); await sleep(100); }
        this.finishClose();
      })();
    }
    fail(why) {
      if (this.readyState >= 2) return;
      this.error = why;
      this.readyState = 2;
      this.finishClose();
    }
    async finishClose() {
      clearInterval(this.pingTimer);
      await this.shut();
      this.readyState = 3;
      if (this.onclose) this.onclose();
    }
  }

  /** a SerialSocket on the granted port, or null when a port has to be chosen first (the button) */
  async function connect() {
    if (stopped) return null;
    const port = await grantedPort();
    return port ? new SerialSocket(port) : null;
  }

  return {
    wanted, supported, connect, choose,
    stop: () => { stopped = true; },
    get stopped() { return stopped; },
    get baud() { return Number(settings.baud) || 0; },
    set baud(v) { settings.baud = Number(v) || 0; save(); },
    // for tests (tools): the frame functions
    _encode: encode, _Decoder: Decoder, _crc16: crc16,
  };
})();

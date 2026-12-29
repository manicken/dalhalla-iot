// ── Theme ─────────────────────────────────────────────────────────────────────
let isDark = false;
function toggleTheme() {
  isDark = !isDark;
  document.body.className = isDark ? 'dark' : 'light';
  el('theme-toggle').textContent = isDark ? '☀️ light' : '🌙 dark';
}

// ── WebSocket ─────────────────────────────────────────────────────────────────
let ws;
const RECONNECT_MS = 2000;
// request ids (docs/API.md): the device marks every answer with the id of its command, so answers that come later
// (asynchronous ones) never mix with others. {"type":"cmd","id":n} tells which id the oldest sent command got.
const chunksById = new Map(); // id -> [Uint8Array] of the open chunked answer
const sendFifo = [];          // sent commands still waiting for their {"type":"cmd"}: { cmd }
const reqById = new Map();    // id -> the sent command, until {"type":"done"}
const decoder = new TextDecoder('utf-8');
const customParsers = []; // (tag, text) => true when it took a chunked json answer (wifi-config.js, extensions)
// listeners of extensions (ext-loader.js): connect(), disconnect(), log(entry) of a device message
const wsHooks = { connect: [], disconnect: [], log: [] };
function wsRunHooks(name, arg) {
  for (const fn of [...wsHooks[name]]) { try { fn(arg); } catch (e) { console.error(e); } } // a copy: a hook may remove itself
}

// ── wsRequest: a command whose answer is wanted by code (e.g. a tab), not shown in the console log ──
// The device answers only the client that asked, every chunked answer has a tag (BlockStreamer),
// an unknown/failed command answers {"error":..,"cmd":..} as one text frame.
const wsWaiters = []; // { cmd, tag, rec, resolve, reject, timer }

/** every command goes out through here (the order is how the request ids are matched) */
function wsSendRaw(cmd, rec) {
  rec = rec || { cmd };
  sendFifo.push(rec);
  ws.send(cmd);
  return rec;
}

/** sends cmd, resolves with the text of the next chunked answer with the given tag.
    cmd can also be bytes (Uint8Array: a binary message, an upload part of devFetch).
    opts.raw: resolves with { dataType, bytes } (the answer as it came, e.g. the part of a file) */
function wsRequest(cmd, tag, timeoutMs = 15000, opts = {}) {
  return new Promise((resolve, reject) => {
    if (!ws || ws.readyState !== WebSocket.OPEN) { reject(new Error('WebSocket not connected')); return; }
    const label = typeof cmd === 'string' ? cmd : `(binary ${cmd.length} bytes)`;
    const w = { cmd: label, tag, rec: { cmd: label }, resolve, reject, raw: !!opts.raw };
    w.timer = setTimeout(() => {
      wsWaiters.splice(wsWaiters.indexOf(w), 1);
      reject(new Error(`no answer to ${cmd}`));
    }, timeoutMs);
    wsWaiters.push(w);
    wsSendRaw(cmd, w.rec);
  });
}

/** true when a waiter took this answer */
function wsDeliver(match, settle) {
  const i = wsWaiters.findIndex(match);
  if (i < 0) return false;
  const w = wsWaiters.splice(i, 1)[0];
  clearTimeout(w.timer);
  settle(w);
  return true;
}

// ── devFetch: the files of the device (/fs?op=...) over the WebSocket ──
// The same calls and answers as fetch('/fs?...') of the HTTP route (FS_Http), but through the fs/... commands
// (DALHAL_FsCommands.h): one channel for everything (the serial link later), and the HTTP route can be turned off.
// Everything that is not /fs goes to fetch. ?fshttp in the address: the files over HTTP as before (a test / fallback).
const FS_CHUNK = 8192;
function fsOverWs() { return SerialLink.wanted || !new URLSearchParams(location.search).has('fshttp'); }

/** the bytes of a fetch body: string, Blob, ArrayBuffer, a typed array */
async function bodyBytes(body) {
  if (body == null) return new Uint8Array(0);
  if (typeof body === 'string') return new TextEncoder().encode(body);
  if (body instanceof Blob) return new Uint8Array(await body.arrayBuffer());
  if (body instanceof ArrayBuffer) return new Uint8Array(body);
  if (ArrayBuffer.isView(body)) return new Uint8Array(body.buffer, body.byteOffset, body.byteLength);
  return new TextEncoder().encode(String(body));
}

/** a Response from the JSON answer of a fs/ command: {"status":..,"info"|"error":..} or the data itself */
function fsResponse(r) {
  const text = decoder.decode(r.bytes);
  if (r.dataType === 'json') {
    try {
      const j = JSON.parse(text);
      if (j && !Array.isArray(j) && typeof j.status === 'number')
        return new Response(j.error || j.info || '', { status: j.status, headers: { 'Content-Type': 'text/plain' } });
    } catch (e) { /* the data itself */ }
    return new Response(text, { status: 200, headers: { 'Content-Type': 'application/json' } });
  }
  return new Response(r.bytes, { status: 200 });
}

let fsPutChain = Promise.resolve(); // one upload at a time (the device has one upload)

/** resolves when the WebSocket is open (at once when it is), rejects after timeoutMs: the files of the page load
    (cfg, the extension list) are asked for before the WebSocket has connected */
function wsReady(timeoutMs = 10000) {
  if (ws && ws.readyState === WebSocket.OPEN) return Promise.resolve();
  return new Promise((resolve, reject) => {
    const once = () => { clearTimeout(timer); wsHooks.connect.splice(wsHooks.connect.indexOf(once), 1); resolve(); };
    const timer = setTimeout(() => { wsHooks.connect.splice(wsHooks.connect.indexOf(once), 1); reject(new Error('WebSocket not connected')); }, timeoutMs);
    wsHooks.connect.push(once);
  });
}

async function devFetch(url, opts = {}) {
  if (!fsOverWs() || typeof url !== 'string' || !url.startsWith('/fs?')) return fetch(url, opts);
  await wsReady();
  const params = new URLSearchParams(url.slice(4));
  const method = (opts.method || 'GET').toUpperCase();
  const op = params.get('op') || (method === 'PUT' || method === 'POST' ? 'put' : method === 'DELETE' ? 'delete' : 'get');
  if (op === 'raw' || op === 'format') return fetch(url, opts); // the partition itself (ESP-IDF): HTTP only
  params.delete('op');
  const query = () => [...params].map(([k, v]) => `${k}=${encodeURIComponent(v)}`).join('&');
  const req = (cmd, timeout) => wsRequest(cmd, 'fs', timeout || 15000, { raw: true });

  if (op === 'get') { // in parts: no command blocks the device long, also on a slow link
    const parts = [];
    for (let off = 0; ; ) {
      params.set('offset', off); params.set('len', FS_CHUNK);
      const r = await req(`fs/get/${query()}`);
      if (r.dataType !== 'binary') return fsResponse(r); // the error
      parts.push(r.bytes);
      off += r.bytes.length;
      if (r.bytes.length < FS_CHUNK) break;
    }
    return new Response(new Blob(parts), { status: 200 });
  }
  if (op === 'put') {
    const data = await bodyBytes(opts.body);
    const run = async () => {
      params.set('size', data.length);
      let r = await req(`fs/put/${query()}`);
      let res = fsResponse(r);
      if (!res.ok || data.length === 0) return res;
      let chunk = FS_CHUNK;
      try { chunk = JSON.parse(decoder.decode(r.bytes)).chunk || FS_CHUNK; } catch (e) { /* the default */ }
      for (let off = 0; off < data.length; off += chunk) {
        const part = data.subarray(off, off + chunk);
        const msg = new Uint8Array(part.length + 1);
        msg[0] = 1; // FS_BIN_PUT
        msg.set(part, 1);
        r = await req(msg, 30000);
        res = fsResponse(r);
        if (!res.ok) return res;
      }
      return res; // the answer to the last part: renamed, "OK"
    };
    const p = fsPutChain.then(run, run);
    fsPutChain = p.catch(() => {});
    return p;
  }
  return fsResponse(await req(`fs/${op}/${query()}`));
}

// same server as the page: port 80 on ESP-IDF, port 82 on the Arduino build (until it also moves to port 80)
const location_host = location.host;

function setWsStatus(connected, text) {
  const dot = el('ws-indicator');
  dot.className = connected ? 'connected' : 'disconnected';
  el('ws-status').textContent = text;
}

let reconnectTimer = null;
function connect() {
  clearTimeout(reconnectTimer);
  if (SerialLink.wanted) { connectSerial(); return; }
  ws = new WebSocket(`ws://${location_host}/ws`);
  attachHandlers(`ws://${location_host}/ws`);
}

// ── Web Serial (serial-link.js): the page from disk or ?serial; SerialSocket behaves like the WebSocket ──
async function connectSerial() {
  if (!SerialLink.supported) { setWsStatus(false, 'Web Serial needs Chrome or Edge'); return; }
  if (SerialLink.stopped) { setWsStatus(false, 'Disconnected (serial port freed) — choose the port to connect again'); return; }
  let s = null;
  try { s = await SerialLink.connect(); } catch (e) { setWsStatus(false, `Web Serial: ${e.message}`); }
  if (!s) { setWsStatus(false, 'Choose the serial port of the device (🔌)'); return; } // the button: a click is needed once
  ws = s;
  ws.onDeviceText = (t) => logText(`device: ${t}\n`);
  setWsStatus(false, `Connecting to ${ws.url} …`);
  attachHandlers(null);
}
function setupSerialBar() {
  if (!SerialLink.wanted) return;
  el('serial-bar').hidden = false;
  const baud = el('serial-baud');
  baud.value = String(SerialLink.baud);
  const restart = () => { if (ws && ws.readyState <= 1) ws.close(); else connect(); }; // onclose connects again
  baud.addEventListener('change', () => { SerialLink.baud = baud.value; restart(); });
  el('serial-choose').addEventListener('click', async () => {
    try { await SerialLink.choose(); } catch (e) { return; } // the chooser was closed
    restart();
  });
  el('serial-stop').addEventListener('click', () => {
    SerialLink.stop();
    if (ws && ws.readyState <= 1) ws.close(); else connect();
  });
}

function attachHandlers(wsUrl) {
  ws.binaryType = 'arraybuffer';

  ws.onopen = () => {
    setWsStatus(true, `Connected to ${wsUrl || ws.url}`);
    logText('Connected\n');
    wsSend('help');
    wsRunHooks('connect');
  };

  ws.onmessage = (evt) => {
    if (typeof evt.data === 'string') {
      let jsonData;
      try {
        jsonData = JSON.parse(evt.data);
        if (jsonData.type === 'cmd') { // the oldest sent command got this id (0 = refused)
          const rec = sendFifo.shift();
          if (rec && jsonData.id) reqById.set(jsonData.id, rec);
          if (jsonData.error) {
            if (!rec || !wsDeliver((w) => w.rec === rec, (w) => w.reject(new Error(`${jsonData.error}: ${rec.cmd}`))))
              logText(`device ${jsonData.error}: ${rec ? rec.cmd : '?'}\n`);
          }
          return;
        } else if (jsonData.type === 'done') { // the command and all its answers are finished
          const rec = reqById.get(jsonData.id);
          reqById.delete(jsonData.id);
          chunksById.delete(jsonData.id);
          if (rec) while (wsDeliver((w) => w.rec === rec, (w) => w.reject(new Error(`no ${w.tag} answer to ${w.cmd}`))));
          return;
        } else if (jsonData.type === 'start_chunked') {
          chunksById.set(jsonData.id, []);
        } else if (jsonData.type === 'end_chunked') {
          const chunks = chunksById.get(jsonData.id) || [];
          chunksById.delete(jsonData.id);
          const total = chunks.reduce((s, c) => s + c.length, 0);
          const merged = new Uint8Array(total);
          let offset = 0;
          for (const c of chunks) { merged.set(c, offset); offset += c.length; }
          const text = decoder.decode(merged);
          const rec = reqById.get(jsonData.id);
          if (wsDeliver((w) => w.tag === jsonData.tag && (!rec || w.rec === rec),
                        (w) => w.resolve(w.raw ? { dataType: jsonData.dataType, bytes: merged } : text))) return;
          if (jsonData.dataType === 'json') {
            try { 
              let parsedJson = JSON.parse(text);
              if (jsonData.tag == 'help') {
                helpTree = JSON.parse(text); // create copy
                updateWifiButton();

                renderAutoButtons(helpTree, el('btn-container'), wsSend);
              } else {
                for (let i=0;i<customParsers.length;i++) {
                   if (customParsers[i](jsonData.tag, text)) {
                    break;
                   }
                }
              }
              logCollapsible(parsedJson, jsonData.tag);
            } catch(e) { console.log(e); logText('(chunk parse error)\n' + text); }
          } else {
            logText(text);
          }
        } else if (jsonData.type === 'log') {
          logEvent(jsonData); // a device message (WebSocketEvent): level, source, msg
          wsRunHooks('log', jsonData);
        } else {
          if (jsonData.error && jsonData.cmd &&
              wsDeliver((w) => w.cmd === jsonData.cmd, (w) => w.reject(new Error(`${jsonData.error}: ${jsonData.cmd}`)))) return;
          logCollapsible(jsonData);
        }
      } catch(e) {
        logText(evt.data);
      }
    } else {
      const bytes = new Uint8Array(evt.data); // [request id, data...]
      const id = bytes[0];
      if (!chunksById.has(id)) chunksById.set(id, []);
      chunksById.get(id).push(bytes.subarray(1));
    }
  };

  ws.onclose = () => {
    for (const w of wsWaiters.splice(0)) { clearTimeout(w.timer); w.reject(new Error('WebSocket closed')); }
    sendFifo.length = 0; reqById.clear(); chunksById.clear();
    const why = ws.error ? ` (${ws.error})` : '';
    wsRunHooks('disconnect');
    if (SerialLink.wanted && SerialLink.stopped) { connect(); logText('Disconnected, the serial port is free\n'); return; }
    setWsStatus(false, `Disconnected${why} — reconnecting in ${RECONNECT_MS/1000}s…`);
    logText(`Disconnected${why}, reconnecting…\n`);
    reconnectTimer = setTimeout(connect, RECONNECT_MS);
  };

  ws.onerror = () => ws.close();
}

// ── the WiFi button: only for a device with WiFi (its help has the wifi commands: firmware with DALHAL_HAS_WIFI) ──
const WIFI_TITLE = 'WiFi settings: scan, choose a network, send and restart';
const NO_WIFI_TITLE = 'This device has no WiFi (e.g. Teensy, or a build without it): its network is Ethernet';
function deviceHasWifi() {
  const root = helpTree && helpTree.root;
  return !root || !Array.isArray(root.children) || root.children.some((c) => c.name === 'wifi'); // unknown (no help yet): allowed
}
function updateWifiButton() {
  const b = el('wifi-btn');
  if (!b) return;
  const has = deviceHasWifi();
  b.classList.toggle('tb-disabled', !has);
  b.title = has ? WIFI_TITLE : NO_WIFI_TITLE;
}
function openWifi() {
  if (!deviceHasWifi()) { notify(NO_WIFI_TITLE, 'info'); return; }
  WifiModal.open();
}

function wsSend(cmd) {
  const trimmed = cmd.trim().replace(/\/$/, '');
  if (!trimmed) return;
  if (ws && ws.readyState === WebSocket.OPEN) {
    wsSendRaw(trimmed);
    termPrintLine('> ' + trimmed, 'line-prompt');
  } else {
    termPrintLine('Not connected', 'line-err');
  }
}



function collectRows(node, pathParts) {
  const rows = [];
  const siblings = [];
  for (const child of (node.children || [])) {
    const childPath = pathParts.concat(child.name);
    if (child.autogenbutton) {
      siblings.push({
        path: childPath.join('/'),
        name: child.name,
        danger: child.autogendanger,
        parent: pathParts[pathParts.length - 1] || null
      });
    }
    rows.push(...collectRows(child, childPath));
  }
  if (siblings.length > 0) {
    rows.unshift({ groupParent: pathParts[pathParts.length - 1] || 'root', buttons: siblings });
  }
  return rows;
}

function renderAutoButtons(tree, container, wsSend) {
  container.innerHTML = '';
  const rows = collectRows(tree.root, []);
  for (const row of rows) {
    container.append(newEl('div', { cls: 'btn-row' }, ...row.buttons.map((btn) =>
      newEl('button', {
        cls: 'cmd-btn' + (btn.danger ? ' danger' : ''),
        text: btn.parent ? `${btn.parent}/${btn.name}` : btn.name,
        title: btn.path, // full path as tooltip
        onclick: () => wsSend(btn.path),
      }))));
  }
}

document.addEventListener("DOMContentLoaded", () => {
  setupSerialBar();
  connect();
});
// the device back to text lines when the page goes away (best effort; it leaves the framed mode by itself after 60 s)
window.addEventListener('pagehide', () => { if (SerialLink.wanted && ws && ws.readyState === 1) ws.close(); });


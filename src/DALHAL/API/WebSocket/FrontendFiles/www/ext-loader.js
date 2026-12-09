// ── Extensions: GUI add-ons that live in the FS of the device, not in the firmware ──────────────────────────────
// Every folder in LittleFS /api/ext/ is one extension (served at /ext/<folder>/, a /api/ file is served at /):
//   /api/ext/rego600/main.js          required, loaded at start, calls DalhalExt.register({...})
//   /api/ext/rego600/<anything else>  its own files (images, css, more js), reached with ctx.base + name
// A folder whose name starts with _ or . is skipped (an extension turned off without deleting it).
// Never loaded in /failsafe/ (a broken extension can never lock you out), ?noext turns them off for one visit.
// An extension that throws (loading or init) is reported and skipped, the GUI and the other extensions go on.
//
//   DalhalExt.register({
//     id: 'rego600',              // [a-z0-9_-], its tab is #ext-<id>
//     title: 'REGO600',           // the tab text
//     api: 1,                     // the version of this API it is written for (refused when newer than EXT_API)
//     requires: { deviceType: 'REGO600' }, // optional: init only when the running cfg has such a device,
//                                          // else its tab is greyed out and its page says why
//     init(ctx) { ... },
//   });
//
// ctx (the only thing an extension should use, the rest of the GUI may change):
//   id, base ('ext/<folder>/')
//   addTab({ tooltip, onShow(page) })   a tab after the built in ones, onShow every time it is shown
//   window(AppWindow options)           a movable window (remembers its place, persistKey ext-<id>)
//   modal(Modal options)                a modal dialog
//   send(cmd)                           a command, its answer goes to the console log (and onTag)
//   request(cmd, tag, timeoutMs)        Promise of the answer text (chunked answer with that tag), not logged
//   onTag(tag, fn(json, text))          every chunked json answer with that tag (that no request took)
//   onLog(fn(entry))                    every device message ({level, source, msg})
//   onConnect(fn), onDisconnect(fn)     the WebSocket (onConnect is also called at once when connected)
//                                       onTag/onLog/onConnect/onDisconnect return a function that removes the listener
//   devices(type)                       Promise of the running devices [{uid, type, ...}], of one type or all
//   loadCss(file), loadScript(file)     files of the extension (loadScript: Promise)
//   notify(msg, type)                   a pop-up message (info | success | warning | error)

const EXT_API = 1;

const DalhalExt = (() => {
  const exts = {};    // id -> { folder, def, error }
  const failed = [];  // { folder, error } of folders that did not register

  const disabled = () => location.pathname.startsWith('/failsafe') || new URLSearchParams(location.search).has('noext');

  async function folders() {
    const r = await fetch('/fs?op=list&fs=littlefs&path=/api/ext', { cache: 'no-store' });
    if (!r.ok) return []; // no /api/ext: no extensions
    const items = await r.json();
    return (Array.isArray(items) ? items : [])
      .filter((it) => it.dir && !/^[_.]/.test(it.name))
      .map((it) => it.name.split('/').pop())
      .sort();
  }

  async function devices(type) {
    const list = JSON.parse(await wsRequest('hal/config/list', 'printDevices', 8000));
    const all = list.devices || [];
    return type ? all.filter((d) => d.type === type) : all;
  }

  /** waits until the WebSocket is open (requires needs the device list) */
  function connected() {
    if (ws && ws.readyState === WebSocket.OPEN) return Promise.resolve();
    return new Promise((resolve) => wsHooks.connect.push(function once() {
      wsHooks.connect.splice(wsHooks.connect.indexOf(once), 1);
      resolve();
    }));
  }

  /** adds fn to list, returns the function that removes it again */
  function listen(list, fn) {
    list.push(fn);
    return () => { const i = list.indexOf(fn); if (i >= 0) list.splice(i, 1); };
  }

  function makeCtx(folder, def) {
    const base = `ext/${folder}/`;
    return {
      id: def.id,
      base,
      addTab: ({ tooltip, onShow } = {}) => addTab('ext-' + def.id, { title: def.title || def.id, tooltip, onShow }),
      window: (opts = {}) => new AppWindow({ persistKey: 'ext-' + def.id, ...opts }),
      modal: (opts = {}) => new Modal(opts),
      send: (cmd) => wsSend(cmd),
      request: (cmd, tag, timeoutMs) => wsRequest(cmd, tag, timeoutMs),
      onTag: (tag, fn) => listen(customParsers, (t, text) => {
        if (t !== tag) return false;
        let json;
        try { json = JSON.parse(text); } catch (e) { return false; }
        try { fn(json, text); } catch (e) { report(def.id, e); }
        return true;
      }),
      onLog: (fn) => listen(wsHooks.log, fn),
      onConnect: (fn) => {
        const off = listen(wsHooks.connect, fn);
        if (ws && ws.readyState === WebSocket.OPEN) fn();
        return off;
      },
      onDisconnect: (fn) => listen(wsHooks.disconnect, fn),
      devices,
      loadCss: (file) => document.head.append(newEl('link', { rel: 'stylesheet', href: base + file })),
      loadScript: (file) => loadScript(base + file),
      notify: (msg, type = 'info') => notify(`${def.title || def.id}: ${msg}`, type),
    };
  }

  /** an extension that was not started: its tab is greyed out, the page says why (instead of no tab at all) */
  function showSkipped(folder, def, why) {
    const page = makeCtx(folder, def).addTab({ tooltip: 'not started: ' + why });
    const link = document.querySelector(`#tabs a[data-tab="ext-${def.id}"]`);
    if (link) link.classList.add('ext-off');
    page.append(newEl('div', { cls: 'ext-off-msg', text: `${def.title || def.id} is not started: ${why}` }));
  }

  function report(id, e) {
    console.error(`extension ${id}:`, e);
    notify(`extension ${id}: ${e && e.message ? e.message : e}`, 'error');
  }

  /** called by the main.js of an extension while it is loaded */
  function register(def) {
    const script = document.currentScript;
    const folder = script && script.dataset.extFolder;
    if (!folder) { console.error('DalhalExt.register: only from an extension main.js'); return; }
    if (!def || !/^[a-z0-9_-]+$/.test(def.id || '')) { report(folder, new Error('register: id must be [a-z0-9_-]')); return; }
    if (exts[def.id]) { report(folder, new Error(`id ${def.id} is already used by ext/${exts[def.id].folder}`)); return; }
    exts[def.id] = { folder, def, error: null };
  }

  async function start(id) {
    const x = exts[id];
    const def = x.def;
    if ((def.api || 1) > EXT_API) {
      throw new Error(`needs extension API ${def.api}, this GUI has ${EXT_API} (update the firmware)`);
    }
    if (def.requires && def.requires.deviceType) {
      await connected();
      if ((await devices(def.requires.deviceType)).length === 0) {
        x.skipped = `no ${def.requires.deviceType} in the running cfg`;
        showSkipped(x.folder, def, `the running cfg has no ${def.requires.deviceType} device. `
          + `Add one in Config, then reload the page.`);
        return;
      }
    }
    if (typeof def.init === 'function') await def.init(makeCtx(x.folder, def));
  }

  function loadMain(folder) {
    return new Promise((resolve) => {
      const s = newEl('script', { src: `ext/${folder}/main.js`, 'data-ext-folder': folder });
      s.onload = resolve;
      s.onerror = () => { failed.push({ folder, error: 'main.js could not be loaded' }); report(folder, new Error('main.js could not be loaded')); resolve(); };
      document.head.append(s);
    });
  }

  async function loadAll() {
    if (disabled()) return;
    let names;
    try { names = await folders(); } catch (e) { console.warn('extensions: no list', e); return; }
    for (const folder of names) await loadMain(folder); // in order: the tabs come in folder order
    for (const id of Object.keys(exts)) {
      try { await start(id); } catch (e) { exts[id].error = String(e && e.message ? e.message : e); report(id, e); }
    }
  }

  /** what was found (for System Info / the console): [{ id, folder, title, state }] */
  function list() {
    return [
      ...Object.entries(exts).map(([id, x]) => ({
        id, folder: x.folder, title: x.def.title || id,
        state: x.error ? 'error: ' + x.error : (x.skipped ? 'skipped: ' + x.skipped : 'loaded'),
      })),
      ...failed.map((f) => ({ id: null, folder: f.folder, title: f.folder, state: 'error: ' + f.error })),
    ];
  }

  if (document.readyState === 'loading') document.addEventListener('DOMContentLoaded', loadAll);
  else loadAll(); // loaded later (a test, or the page was already parsed)
  return { register, list, API: EXT_API };
})();

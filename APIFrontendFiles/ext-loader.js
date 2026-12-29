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
//   fetch(file, opts) (API 3)           Promise of a Response with a file of the extension (GET; use it instead of
//                                       fetch(base + file): over Web Serial the page can not fetch, it is read from
//                                       the device then)
//   notify(msg, type)                   a pop-up message (info | success | warning | error)
//   config (API 2)                      the device config /hal/cfg.json:
//     read()                            Promise of the saved cfg (the array of root items)
//     apply(cfg)                        Promise of { ok, log }: written to cfg.new.json, checked and loaded by the
//                                       firmware (hal/config/reload), saved to cfg.json only when that worked,
//                                       else the running config stays; log = the new firmware log lines
//     format(cfg)                       the text as the Config tab writes it
//   fs (API 3)                          the files of the device (over the WebSocket: devFetch, main.js); path absolute,
//                                       opts.fs = 'littlefs' (default) or 'sd'; a failure throws Error('<status> <text>')
//     read(path, opts)                  Promise of the text
//     readBytes(path, opts)             Promise of a Uint8Array
//     write(path, data, opts)           data: string, Uint8Array, ArrayBuffer or Blob (written to .tmp, then renamed)
//     list(path, opts)                  Promise of [{ name, dir, size }]
//     mkdir(path, opts)                 Promise of true (made) or false (it was there)
//     remove(path, opts)                a file or an empty folder
//     rename(from, to, opts)            within one filesystem

const EXT_API = 3;

const DalhalExt = (() => {
  const exts = {};    // id -> { folder, def, error }
  const failed = [];  // { folder, error } of folders that did not register

  const disabled = () => location.pathname.startsWith('/failsafe') || new URLSearchParams(location.search).has('noext');

  // where the extensions come from (the Extensions tab shows it):
  //   bridge  null = the page is served by the device itself; else the mode of the serial bridge
  //           (tools/dalhal_serial_bridge.py): 'repo' = its repo sources (APIFrontendFiles/ext/) are used before the
  //           files of the device, 'device' = only the device (started with --device-ext); 'serial' = Web Serial
  //           (serial-link.js, the page from disk): only the device, its files read over fs
  //   repo    the folders of APIFrontendFiles/ext/ the bridge serves (empty in the 'device' mode and on a device)
  //   used    folder -> 'repo' | 'device': where the loaded main.js came from
  const sources = { bridge: null, repo: [], used: {} };

  async function folders() {
    const names = new Set();
    const r = await devFetch('/fs?op=list&fs=littlefs&path=/api/ext', { cache: 'no-store' });
    if (r.ok) { // no /api/ext: no extensions on the device
      const items = await r.json();
      (Array.isArray(items) ? items : [])
        .filter((it) => it.dir && !/^[_.]/.test(it.name))
        .forEach((it) => { const n = it.name.split('/').pop(); names.add(n); sources.used[n] = 'device'; });
    }
    if (SerialLink.wanted) { sources.bridge = 'serial'; return [...names].sort(); } // a page from disk can not fetch
    // the serial bridge answers /ext/index.json: { source: 'repo' | 'device', folders: [...] }. In the 'repo'
    // mode it serves /ext/<folder>/ from the repo when the folder is there, so the repo wins. A device answers 404.
    try {
      const l = await fetch('/ext/index.json', { cache: 'no-store' });
      if (l.ok) {
        const j = await l.json();
        sources.bridge = j.source === 'device' ? 'device' : 'repo';
        sources.repo = Array.isArray(j.folders) ? j.folders : [];
        sources.repo.forEach((n) => { names.add(n); sources.used[n] = 'repo'; });
      }
    } catch (e) { /* not the bridge */ }
    return [...names].sort();
  }

  // ── the device config, the same way as the Config tab applies it ──
  const cfgUrl = (name) => `/fs?fs=littlefs&path=${encodeURIComponent('/hal/' + name)}`;
  async function http(method, url, body) {
    const r = await devFetch(url, { method, body, cache: 'no-store' });
    const text = await r.text();
    if (!r.ok) throw new Error(`${r.status} ${text}`);
    return text;
  }
  const logLines = (t) => t.split(/\r?\n/).map((l) => l.trim()).filter(Boolean);
  /** log lines of the firmware that are new since before (the log is a ring buffer) */
  function newLogLines(before, after) {
    const seen = new Map();
    for (const l of before) seen.set(l, (seen.get(l) || 0) + 1);
    return after.filter((l) => { const n = seen.get(l) || 0; if (n) { seen.set(l, n - 1); return false; } return true; });
  }
  const config = {
    read: async () => {
      const cfg = JSON.parse(await http('GET', cfgUrl('cfg.json')));
      if (!Array.isArray(cfg)) throw new Error('/hal/cfg.json is not a JSON array');
      return cfg;
    },
    format: (cfg) => CfgSchema.format(cfg),
    apply: async (cfg) => {
      const text = CfgSchema.format(cfg);
      const put = (name) => http('PUT', cfgUrl(name), new Blob([text], { type: 'application/octet-stream' }));
      await put('cfg.new.json');
      const before = logLines(await wsRequest('printLog', 'logs').catch(() => ''));
      const answer = JSON.parse(await wsRequest('hal/config/reload/cfg.new.json', 'reloadJSON', 30000));
      const log = newLogLines(before, logLines(await wsRequest('printLog', 'logs').catch(() => '')));
      const ok = answer.info === 'OK';
      if (ok) await put('cfg.json');
      await http('DELETE', cfgUrl('cfg.new.json')).catch(() => {});
      if (ok) window.dispatchEvent(new CustomEvent('dalhal-cfg-applied', { detail: { file: '/hal/cfg.json' } }));
      return { ok, log };
    },
  };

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

  // ── ctx.fs: the /fs calls of the frontend, over the WebSocket ──
  const fsApi = (() => {
    const q = encodeURIComponent;
    const fsOf = (opts) => q((opts && opts.fs) || 'littlefs');
    async function call(method, query, body) {
      const r = await devFetch(`/fs?${query}`, { method, body, cache: 'no-store' });
      if (!r.ok) throw new Error(`${r.status} ${await r.text()}`);
      return r;
    }
    return {
      read: async (path, opts) => (await call('GET', `fs=${fsOf(opts)}&path=${q(path)}`)).text(),
      readBytes: async (path, opts) => new Uint8Array(await (await call('GET', `fs=${fsOf(opts)}&path=${q(path)}`)).arrayBuffer()),
      write: async (path, data, opts) => { await call('PUT', `fs=${fsOf(opts)}&path=${q(path)}`, data); },
      list: async (path, opts) => (await call('GET', `op=list&fs=${fsOf(opts)}&path=${q(path)}`)).json(),
      mkdir: async (path, opts) => {
        try { await call('POST', `op=mkdir&fs=${fsOf(opts)}&path=${q(path)}`); return true; }
        catch (e) { if (e.message.startsWith('409')) return false; throw e; }
      },
      remove: async (path, opts) => { await call('DELETE', `op=delete&fs=${fsOf(opts)}&path=${q(path)}`); },
      rename: async (from, to, opts) => { await call('POST', `op=rename&fs=${fsOf(opts)}&from=${q(from)}&to=${q(to)}`); },
    };
  })();

  // ── Web Serial: the files of an extension from the device (/api/ext/<folder>/), as blob URLs for script / css ──
  const devPath = (folder, file) => `/api/ext/${folder}/${file}`;
  const MIME = { js: 'text/javascript', css: 'text/css', json: 'application/json', svg: 'image/svg+xml', png: 'image/png', html: 'text/html' };
  async function blobUrl(folder, file) {
    const bytes = await fsApi.readBytes(devPath(folder, file));
    return URL.createObjectURL(new Blob([bytes], { type: MIME[file.split('.').pop().toLowerCase()] || 'application/octet-stream' }));
  }
  function extFetch(folder, file, opts) {
    if (!SerialLink.wanted) return fetch(`ext/${folder}/${file}`, Object.assign({ cache: 'no-store' }, opts));
    return devFetch(`/fs?fs=littlefs&path=${encodeURIComponent(devPath(folder, file))}`, { cache: 'no-store' });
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
      loadCss: (file) => {
        if (!SerialLink.wanted) { document.head.append(newEl('link', { rel: 'stylesheet', href: base + file })); return; }
        blobUrl(folder, file).then((href) => document.head.append(newEl('link', { rel: 'stylesheet', href })), (e) => report(def.id, e));
      },
      loadScript: async (file) => loadScript(SerialLink.wanted ? await blobUrl(folder, file) : base + file),
      fetch: (file, opts) => extFetch(folder, file, opts),
      notify: (msg, type = 'info') => notify(`${def.title || def.id}: ${msg}`, type),
      config,
      fs: fsApi,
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

  async function loadMain(folder) {
    let src = `ext/${folder}/main.js`;
    if (SerialLink.wanted) {
      try { src = await blobUrl(folder, 'main.js'); }
      catch (e) { failed.push({ folder, error: 'main.js could not be read from the device' }); report(folder, e); return; }
    }
    return new Promise((resolve) => {
      const s = newEl('script', { src, 'data-ext-folder': folder });
      s.onload = resolve;
      s.onerror = () => { failed.push({ folder, error: 'main.js could not be loaded' }); report(folder, new Error('main.js could not be loaded')); resolve(); };
      document.head.append(s);
    });
  }

  async function loadAll() {
    if (disabled()) return;
    if (SerialLink.wanted) await connected(); // Web Serial: the port may have to be chosen first (a click)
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
  return { register, list, sources: () => sources, API: EXT_API };
})();

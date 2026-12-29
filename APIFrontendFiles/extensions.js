// ── Extensions tab: install, turn on/off, download and remove GUI extensions (ext-loader.js, docs/EXTENSIONS.md) ──
// An extension is a folder in LittleFS /api/ext/<name>/ with a main.js. A folder whose name starts with _ is off.
// Install takes a .zip in any of these layouts (unpacked in the browser with zip.js, the files sent with PUT):
//   <name>/main.js ...             the folder itself (as APIextensions/<name>.zip in the repo); several folders = several
//   main.js ...                    the files at the top: the name comes from the zip file name
//   api/ext/<name>/main.js ...     the full path on the file system
// An installed extension is replaced as a whole (its old files are removed first, also an _<name> that is off).
// The extensions start when the page is loaded, so after a change the page has to be reloaded.

(() => {
  const q = encodeURIComponent;
  const BASE = '/api/ext';
  const NAME_RE = /^[A-Za-z0-9_-]+$/;
  const fsUrl = (path) => `/fs?fs=littlefs&path=${q(path)}`;
  const page = el('tab-extensions');
  let pending = null;   // [{ name, files: [{ rel, entry }] }] of the chosen zip
  let pendingBuf = null, pendingLabel = '';

  async function api(method, url, body) {
    const r = await devFetch(url, { method, body, cache: 'no-store' });
    const text = await r.text();
    if (!r.ok) throw new Error(`${r.status} ${text}`);
    return text;
  }
  const list = async (path) => JSON.parse(await api('GET', `/fs?op=list&fs=littlefs&path=${q(path)}`));
  const mkdir = (path) => api('POST', `/fs?op=mkdir&fs=littlefs&path=${q(path)}`).catch((e) => { if (!e.message.startsWith('409')) throw e; });
  const fmtSize = (n) => (n < 1024 ? `${n} B` : `${(n / 1024).toFixed(1)} KB`);

  /** every file below path: [{ path, rel, size }] */
  async function walk(path, rel = '') {
    const out = [];
    for (const it of await list(path)) {
      const name = it.name.split('/').pop();
      if (it.dir) out.push(...await walk(`${path}/${name}`, rel + name + '/'));
      else out.push({ path: `${path}/${name}`, rel: rel + name, size: it.size || 0 });
    }
    return out;
  }

  /** removes a folder with everything in it, file by file (works on every backend, no recursive delete needed) */
  async function removeTree(path) {
    for (const it of await list(path)) {
      const p = `${path}/${it.name.split('/').pop()}`;
      if (it.dir) await removeTree(p); else await api('DELETE', fsUrl(p));
    }
    await api('DELETE', fsUrl(path));   // now empty
  }

  // ── the page ──
  const msgEl = newEl('div', { id: 'ex-msg' });
  const listEl = newEl('div', { id: 'ex-list' });
  const bridgeNote = newEl('div', { cls: 'xp-note', hidden: true });   // via the serial bridge: where they come from
  const previewEl = newEl('div', { id: 'ex-preview' });
  const fileIn = newEl('input', { type: 'file', accept: '.zip,application/zip', hidden: true });
  const installBtn = newEl('button', { cls: 'cmd-btn', text: '⬆ install', disabled: true, onclick: () => install() });
  const reloadBtn = newEl('button', { cls: 'cmd-btn', text: '↻ reload the page to start the changes', hidden: true, onclick: () => location.reload() });
  const drop = newEl('div', { id: 'ex-drop' }, 'drop a .zip here, or ',
    newEl('button', { cls: 'cmd-btn', text: 'choose zip…', onclick: () => fileIn.click() }), fileIn);

  function msg(text, err = false) { msgEl.textContent = text; msgEl.className = err ? 'err' : 'ok'; }
  function changed() { reloadBtn.hidden = false; }

  page.append(newEl('div', { id: 'ex-main' },
    newEl('div', { cls: 'xp-panel' }, newEl('h3', { text: 'Installed' }),
      newEl('div', { cls: 'xp-note', text: `The folders in ${BASE} of LittleFS. An extension that is off is kept `
        + '(its folder gets a leading _). Extensions never run in /failsafe/, and ?noext turns them off for one visit.' }),
      bridgeNote, listEl, newEl('div', { cls: 'btn-row' }, newEl('button', { cls: 'cmd-btn', text: '↻ refresh', onclick: () => refresh() }), reloadBtn)),
    newEl('div', { cls: 'xp-panel' }, newEl('h3', { text: 'Install' }),
      newEl('div', { cls: 'xp-note', text: 'A .zip with the folder of an extension (<name>/main.js …), or its files '
        + '(main.js … at the top, the name comes from the zip name), or the full path (api/ext/<name>/…). '
        + 'An extension with the same name is replaced.' }),
      drop, previewEl, newEl('div', { cls: 'btn-row' }, installBtn))),
    msgEl);

  // ── installed ──
  async function refresh() {
    listEl.replaceChildren(newEl('div', { cls: 'xp-note', text: 'reading…' }));
    let items;
    try { items = (await list(BASE)).filter((it) => it.dir); } catch (e) { items = []; }   // no /api/ext yet
    // a top level const (ext-loader.js) is not a property of window: typeof, not window.DalhalExt
    const loader = typeof DalhalExt !== 'undefined';
    const states = loader ? DalhalExt.list() : [];
    // where they come from: on the device only, or via the serial bridge also from the repo (ext-loader.js)
    const src = loader ? DalhalExt.sources() : { bridge: null, repo: [], used: {} };
    bridgeNote.textContent = src.bridge === 'repo'
      ? 'Over the serial bridge: the extensions of the repo (APIFrontendFiles/ext/) are used before the ones '
        + 'installed on the device. The buttons act on the device copy.'
      : src.bridge === 'device' ? 'Over the serial bridge, only the extensions installed on the device (--device-ext).'
      : src.bridge === 'serial' ? 'Over Web Serial (the page from disk): the extensions installed on the device, read over the serial port.' : '';
    bridgeNote.hidden = !src.bridge;

    // one row per name: the device folder (<name>, or _<name> when off) and / or the repo folder
    const rows = new Map();
    for (const it of items) {
      const folder = it.name.split('/').pop();
      const on = !/^[_.]/.test(folder);
      rows.set(on ? folder : folder.slice(1), { folder, on });
    }
    for (const name of src.repo) if (!rows.has(name)) rows.set(name, null);
    listEl.replaceChildren();
    if (!rows.size) { listEl.append(newEl('div', { cls: 'xp-note', text: 'no extensions installed' })); return; }

    for (const name of [...rows.keys()].sort((a, b) => a.localeCompare(b))) {
      const dev = rows.get(name);                       // null: only in the repo
      const inRepo = src.repo.includes(name);
      let files = [];
      if (dev) try { files = await walk(`${BASE}/${dev.folder}`); } catch (e) { /* listed below as 0 files */ }
      const used = src.used[name];                      // where the running main.js came from (undefined: not loaded)
      const st = states.find((s) => s.folder === name);
      const state = used ? (st ? st.state : 'not loaded') : (dev && !dev.on ? 'off' : 'not loaded (reload the page)');
      const hasMain = !dev || used === 'repo' || files.some((f) => f.rel === 'main.js');
      // "found in: repo + device (off) · used: repo"
      const found = [inRepo && 'repo', dev && (dev.on ? 'device' : 'device (off)')].filter(Boolean).join(' + ');
      const usedText = used === 'repo' ? 'repo' + (dev ? ' (the device copy is not used)' : '')
        : used === 'device' ? 'device' : 'none';
      const info = dev ? ` ${files.length} files, ${fmtSize(files.reduce((n, f) => n + f.size, 0))} on the device`
        : ' only in APIFrontendFiles/ext/ (not installed on the device)';
      listEl.append(newEl('div', { cls: 'ex-row' + (used || (dev && dev.on) ? '' : ' off') },
        newEl('div', { cls: 'ex-name' }, newEl('b', { text: name }), newEl('span', { cls: 'ex-info', text: info }),
          newEl('div', { cls: 'ex-info', text: `found in: ${found} · used: ${usedText}` })),
        newEl('div', { cls: 'ex-state' + (/^error/.test(state) || !hasMain ? ' err' : ''), text: hasMain ? state : 'no main.js' }),
        dev ? newEl('div', { cls: 'ex-btns' },
          newEl('button', { cls: 'cmd-btn', text: dev.on ? 'turn off' : 'turn on', onclick: () => toggle(dev.folder, name, dev.on) }),
          newEl('button', { cls: 'cmd-btn', text: '⬇ zip', title: `download the device copy as ${name}.zip (the folder, as in the repo)`, onclick: () => download(dev.folder, name, files) }),
          newEl('button', { cls: 'cmd-btn danger', text: 'remove', onclick: () => remove(dev.folder, name) }))
          : newEl('div', { cls: 'ex-btns' })));
    }
  }

  async function toggle(folder, name, on) {
    const to = on ? `_${name}` : name;
    try {
      await api('POST', `/fs?op=rename&fs=littlefs&from=${q(`${BASE}/${folder}`)}&to=${q(`${BASE}/${to}`)}`);
      msg(`${name} is ${on ? 'off' : 'on'}`);
      changed();
    } catch (e) { msg(`${name}: ${e.message}`, true); }
    refresh();
  }

  async function remove(folder, name) {
    if (!confirm(`Remove the extension ${name} (${BASE}/${folder} with all its files)?`)) return;
    try { await removeTree(`${BASE}/${folder}`); msg(`${name} removed`); changed(); } catch (e) { msg(`${name}: ${e.message}`, true); }
    refresh();
  }

  // the long tasks in a busyDialog (modal.js), its steps also in the message line of the tab
  const dialog = (title, opts) => busyDialog(title, Object.assign({ onMsg: (t, err) => msg(t, err) }, opts));

  async function download(folder, name, files) {
    const dlg = dialog(`Download ${name}.zip`, { cancel: 'cancel' }); // nothing is written: cancel at once
    try {
      if (!window.Zip) await loadScript('zip.js');
      const entries = [{ name: `${name}/` }];
      for (const [i, f] of files.entries()) {
        if (dlg.cancelled) { dlg.done(`download of ${name}.zip cancelled, nothing was saved`); return; }
        dlg.step(`reading ${i + 1} of ${files.length} from the device`, f.rel, i, files.length);
        entries.push({ name: `${name}/${f.rel}`, data: new Uint8Array(await (await devFetch(fsUrl(f.path), { cache: 'no-store' })).arrayBuffer()) });
      }
      const a = newEl('a', { href: URL.createObjectURL(await Zip.create(entries)), download: `${name}.zip` });
      a.click();
      setTimeout(() => URL.revokeObjectURL(a.href), 10000);
      dlg.done(`${name}.zip: ${files.length} files, the download has started`);
    } catch (e) { dlg.done(`${name}: ${e.message}`, true); }
  }

  // ── install ──
  /** the extensions in a zip: [{ name, files: [{ rel, entry }] }], and what was left out */
  function parseZip(entries, zipName) {
    const files = [];
    for (const e of entries) {
      if (e.dir) continue;
      const rel = e.name.replace(/\\/g, '/').replace(/^\/+/, '');
      if (!rel || rel.split('/').includes('..') || rel.startsWith('__MACOSX/') || /(^|\/)\.DS_Store$/.test(rel)) continue;
      files.push({ rel, entry: e });
    }
    const groups = new Map();
    const add = (name, rel, entry) => { if (!groups.has(name)) groups.set(name, []); groups.get(name).push({ rel, entry }); };
    let ignored = 0;
    if (files.some((f) => f.rel.startsWith('api/ext/'))) {           // the full path
      for (const f of files) {
        const m = /^api\/ext\/([^/]+)\/(.+)$/.exec(f.rel);
        if (m) add(m[1], m[2], f.entry); else ignored++;
      }
    } else if (files.some((f) => f.rel === 'main.js')) {             // the files at the top
      const name = zipName.replace(/\.zip$/i, '').replace(/[^A-Za-z0-9_-]/g, '_');
      for (const f of files) add(name, f.rel, f.entry);
    } else {                                                          // one or more folders
      for (const f of files) {
        const i = f.rel.indexOf('/');
        if (i > 0) add(f.rel.slice(0, i), f.rel.slice(i + 1), f.entry); else ignored++;
      }
    }
    const exts = [];
    for (const [name, fs] of groups) {
      if (!NAME_RE.test(name) || /^[_.]/.test(name) || !fs.some((f) => f.rel === 'main.js')) { ignored += fs.length; continue; }
      exts.push({ name, files: fs });
    }
    return { exts, ignored };
  }

  async function choose(file) {
    pending = null; installBtn.disabled = true; previewEl.replaceChildren();
    try {
      if (!window.Zip) await loadScript('zip.js');
      const buf = await file.arrayBuffer();
      const { exts, ignored } = parseZip(Zip.list(buf), file.name);
      if (!exts.length) { msg(`${file.name}: no extension in it (no main.js in a folder, at the top or in api/ext/<name>/)`, true); return; }
      let installed = [];
      try { installed = (await list(BASE)).filter((it) => it.dir).map((it) => it.name.split('/').pop()); } catch (e) { /* none */ }
      for (const x of exts) {
        const size = x.files.reduce((n, f) => n + f.entry.size, 0);
        const old = installed.filter((f) => f === x.name || f === '_' + x.name);
        previewEl.append(newEl('div', { cls: 'xp-row' + (old.length ? ' warn' : '') },
          newEl('span', { cls: 'xp-label', text: x.name }),
          newEl('span', { text: `${x.files.length} files, ${fmtSize(size)} → ${BASE}/${x.name}/` + (old.length ? ` (replaces the installed ${old.join(', ')})` : '') })));
      }
      if (ignored) previewEl.append(newEl('div', { cls: 'xp-row warn', text: `${ignored} files are not part of an extension and are left out` }));
      pending = exts; pendingBuf = buf; pendingLabel = file.name;
      installBtn.disabled = false;
      msg('');
    } catch (e) { msg(`${file.name}: ${e.message}`, true); }
  }

  async function install() {
    if (!pending) return;
    installBtn.disabled = true;
    let done = 0;
    const total = pending.reduce((n, x) => n + x.files.length, 0);
    // cancel: the file being written is finished, the rest is skipped (asked first: the extension is left incomplete)
    const dlg = dialog(`Install from ${pendingLabel}`, {
      cancel: 'cancel',
      confirmCancel: 'Cancel the install?\n\nThe file being written now is finished, the rest is skipped: the extension is left incomplete (install it again, or remove it).',
    });
    let stoppedIn = null; // the extension that was left incomplete
    try {
      await mkdir('/api'); await mkdir(BASE);
      let installed = [];
      try { installed = (await list(BASE)).filter((it) => it.dir).map((it) => it.name.split('/').pop()); } catch (e) { /* none */ }
      for (const x of pending) {
        if (dlg.cancelled) break; // between two extensions: nothing of this one is touched
        for (const old of installed.filter((f) => f === x.name || f === '_' + x.name)) {
          dlg.step(`${x.name}: removing the old files…`);
          await removeTree(`${BASE}/${old}`);
        }
        const root = `${BASE}/${x.name}`;
        const dirs = new Set([root]);
        for (const f of x.files) { const p = f.rel.split('/'); for (let k = 1; k < p.length; k++) dirs.add(`${root}/${p.slice(0, k).join('/')}`); }
        for (const d of [...dirs].sort((a, b) => a.split('/').length - b.split('/').length)) await mkdir(d);
        for (const f of x.files) {
          if (dlg.cancelled) { stoppedIn = x.name; break; } // between two files: the one before is complete
          dlg.step(`${x.name}: writing ${done + 1} of ${total}`, f.rel, done, total);
          await api('PUT', fsUrl(`${root}/${f.rel}`), new Blob([await Zip.extract(pendingBuf, f.entry)], { type: 'application/octet-stream' }));
          done++;
        }
        if (stoppedIn) break;
      }
      if (dlg.cancelled) {
        dlg.done(`install cancelled after ${done} of ${total} files` + (stoppedIn ? `: ${stoppedIn} is incomplete (install it again, or remove it)` : ''), true);
      } else {
        dlg.done(`installed from ${pendingLabel}: ${pending.map((x) => x.name).join(', ')} (${done} files)`);
      }
      changed();
    } catch (e) { dlg.done(`install failed: ${e.message}`, true); }
    pending = null; previewEl.replaceChildren();
    refresh();
  }

  fileIn.onchange = () => { if (fileIn.files[0]) choose(fileIn.files[0]); fileIn.value = ''; };
  drop.addEventListener('dragover', (e) => { e.preventDefault(); drop.classList.add('over'); });
  drop.addEventListener('dragleave', () => drop.classList.remove('over'));
  drop.addEventListener('drop', (e) => { e.preventDefault(); drop.classList.remove('over'); if (e.dataTransfer.files[0]) choose(e.dataTransfer.files[0]); });

  document.head.append(newEl('link', { rel: 'stylesheet', href: 'css/extensions.css' }));
  window.ExtensionsTab = { onShow: () => refresh(), _parse: parseZip };
  refresh();
})();

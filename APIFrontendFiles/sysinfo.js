// ── System Info tab: what runs on the device (system/info) ───────────────────────────────────────
// Build (version, date/time of the build, env, git commit), chip, the partition the firmware runs from and the
// recovery updater, runtime (uptime, heap, reset reason), system time and LittleFS. ↻ refresh reads everything
// (system/info). Auto refresh (off by default) reads only what changes (system/runtime) every 5 s while the tab is
// shown, and everything again when the uptime went back (the device restarted, e.g. after an update). The browser
// remembers the last build it saw and marks a new one ("new build").

(() => {
  const STORE_KEY = 'dalhal.sysinfo.lastBuild';
  const REFRESH_MS = 5000;
  let timer = null;
  let busy = false;
  let info = null;          // the last system/info answer, runtime answers merged into it
  const live = {};          // title -> table of the panels a runtime answer updates

  /** [label, value] rows of the panels that change while running; take marks the keys as shown */
  function runtimeRows(j, take) {
    const rt = [];
    if ('uptime_ms' in j) rt.push(['uptime', fmtUptime(take('uptime_ms'))]);
    rt.push(['reset reason', take('reset_reason')]);
    if ('heap' in j) rt.push(['free heap', fmtBytes(take('heap'))]);
    if ('max_block' in j) rt.push(['largest block', fmtBytes(take('max_block'))]);
    return rt;
  }
  function timeRows(j, take) {
    const t = take('time');
    if (!t) return null;
    if (!t.valid) return [['local time', 'not set (waiting for NTP)']];
    return [['local time', t.local], ['started', t.boot], ['epoch (UTC)', t.epoch]];
  }

  const fmtBytes = (n) => n >= 1048576 ? `${(n / 1048576).toFixed(2)} MB` : n >= 1024 ? `${(n / 1024).toFixed(1)} kB` : `${n} B`;
  const hex = (n) => '0x' + Number(n).toString(16).toUpperCase().padStart(6, '0');
  function fmtUptime(ms) {
    let s = Math.floor(ms / 1000);
    const d = Math.floor(s / 86400); s %= 86400;
    const h = Math.floor(s / 3600); s %= 3600;
    const m = Math.floor(s / 60); s %= 60;
    return (d ? `${d} d ` : '') + `${String(h).padStart(2, '0')}:${String(m).padStart(2, '0')}:${String(s).padStart(2, '0')}`;
  }

  function stored() { try { return localStorage.getItem(STORE_KEY); } catch (e) { return null; } }
  function store(v) { try { localStorage.setItem(STORE_KEY, v); } catch (e) { /* private mode */ } }

  /** [label, value] rows per section, from the system/info answer; unknown keys go to "Other" */
  function sections(j) {
    const used = new Set();
    const take = (k) => { used.add(k); return j[k]; };
    const b = take('build') || {};
    take('build_version');
    const out = [];

    const build = [];
    build.push(['version', b.version]);
    if (b.date) build.push(['built', `${b.date} ${b.time || ''}`]);
    build.push(['env', b.env]);
    if (b.git) build.push(['git', b.git + (b.git_dirty ? ' (with uncommitted changes)' : '')]);
    build.push(['framework', take('framework')]);
    build.push(['sdk', take('sdk')]);
    out.push(['Build', build]);

    const chip = [];
    chip.push(['mcu', take('mcu')]);
    if ('chip_revision' in j) chip.push(['revision', take('chip_revision')]);
    if ('cores' in j) chip.push(['cores', take('cores')]);
    if ('cpu_mhz' in j) chip.push(['cpu', `${take('cpu_mhz')} MHz`]);
    if ('mac' in j) chip.push(['mac', take('mac')]);
    // flash_size: the chip (JEDEC id), flash_size_header: the size the firmware is built for (its image header)
    if ('flash_size' in j) chip.push(['flash (chip)', fmtBytes(take('flash_size'))]);
    if ('flash_size_header' in j) chip.push(['flash (header)', fmtBytes(take('flash_size_header'))]);
    out.push(['Chip', chip]);

    const fw = [];
    const p = take('partition');
    if (p) {
      fw.push(['partition', `${p.label} @ ${hex(p.offset)}`]);
      fw.push(['partition size', fmtBytes(p.size)]);
      fw.push(['layout', p.layout || (p.recovery_layout ? 'recovery updater + one app' : 'two app partitions (ota_0/ota_1)')]);
    }
    const rec = take('recovery'); // the recovery updater (ESP32: factory partition, Teensy: its flash area)
    if (rec) {
      if (rec.available === false) fw.push(['recovery', 'none (a USB upload of firmware_full.hex installs it)']);
      else if (!rec.version) fw.push(['recovery', 'installed (an older updater without a version text)']);
      else fw.push(['recovery', `${rec.version} (built ${rec.date} ${rec.time}${rec.idf ? `, ESP-IDF ${rec.idf}` : ''})`]);
    }
    if ('sketch_size' in j) fw.push(['sketch', fmtBytes(take('sketch_size'))]);
    if ('free_sketch_space' in j) fw.push(['free sketch space', fmtBytes(take('free_sketch_space'))]);
    if (fw.length) out.push(['Firmware', fw]);

    out.push(['Runtime', runtimeRows(j, take)]);
    const tr = timeRows(j, take);
    if (tr) out.push(['System time', tr]);

    const fs = take('littlefs');
    if (fs) {
      out.push(['LittleFS', fs.mounted
        ? [['used', `${fmtBytes(fs.used_bytes)} of ${fmtBytes(fs.total_bytes)} (${Math.round(fs.used_bytes * 100 / Math.max(1, fs.total_bytes))} %)`]]
        : [['state', 'not mounted']]]);
    }

    const sd = take('sd');
    if (sd) {
      out.push(['SD card', sd.mounted
        ? [['bus', sd.bus], ['used', `${fmtBytes(sd.used_kb * 1024)} of ${fmtBytes(sd.total_kb * 1024)} (${Math.round(sd.used_kb * 100 / Math.max(1, sd.total_kb))} %)`]]
        : [['state', 'not mounted (no card, or unmounted)']]]);
    }

    const other = Object.keys(j).filter((k) => !used.has(k)).map((k) => [k, typeof j[k] === 'object' ? JSON.stringify(j[k]) : j[k]]);
    if (other.length) out.push(['Other', other]);
    return out;
  }

  function fillTable(table, rows) {
    table.replaceChildren();
    for (const [k, v] of rows) {
      if (v === undefined || v === null || v === '') continue;
      table.append(newEl('tr', {}, newEl('th', { text: k }), newEl('td', { text: String(v) })));
    }
  }

  /** a runtime answer: only the Runtime and System time panels */
  function renderRuntime(j) {
    const take = (k) => j[k];
    if (live['Runtime']) fillTable(live['Runtime'], runtimeRows(j, take));
    const tr = timeRows(j, take);
    if (live['System time'] && tr) fillTable(live['System time'], tr);
  }

  function render(j) {
    const body = el('si-body');
    body.replaceChildren();
    const b = j.build || {};
    const stamp = `${b.date} ${b.time} ${b.git}`;
    const last = stored();
    const isNew = last !== null && last !== stamp;
    if (last !== stamp) store(stamp);

    for (const [title, rows] of sections(j)) {
      const panel = newEl('div', { cls: 'si-panel' });
      const h = newEl('h3', { text: title });
      if (title === 'Build' && isNew) h.append(newEl('span', { cls: 'si-new', text: 'new build', title: `before: ${last}` }));
      panel.append(h);
      const table = newEl('table');
      fillTable(table, rows);
      live[title] = table;
      panel.append(table);
      if (title === 'Firmware' && j.partition && j.partition.recovery_layout && j.recovery && j.recovery.available !== false) panel.append(updaterButton());
      if (title === 'LittleFS' && j.framework === 'esp-idf') panel.append(fsActions(j)); // /fs?op=raw|format: ESP-IDF only
      if (title === 'SD card') panel.append(sdActions(j.sd));
      body.append(panel);
    }
  }

  /** restarts the device into the recovery updater (system/update) */
  function updaterButton() {
    const b = newEl('button', { cls: 'cmd-btn', text: '⬆ start the updater', title: 'restart into the recovery updater: upload a firmware at http://<device>/, or with pio upload (espota on ESP32, tools/teensy_http_upload.py on Teensy)' });
    b.addEventListener('click', async () => {
      if (!confirm('Restart the device into the recovery updater?\n\nDALHAL stops until a firmware is uploaded, or for at most 10 minutes.')) return;
      const url = `http://${location.host}/`;
      wsRequest('system/update', 'update', 3000).catch(() => {}); // no answer when it restarts at once
      const note = el('si-note');
      note.replaceChildren('restarting into the updater, in a few seconds: ', newEl('a', { href: url, target: '_blank', text: url }),
        ' (this page comes back by itself when DALHAL runs again)');
      note.hidden = false;
    });
    return newEl('div', { cls: 'si-actions' }, b);
  }

  // ── LittleFS: raw backup and format (/fs?op=raw, POST /fs?op=format&confirm=<MAC suffix>) ──
  // Never formatted automatically: a filesystem that does not mount can still be saved raw and taken apart on
  // a PC (mklittlefs -u). The format button always downloads the raw backup first.

  function note(text) {
    const n = el('si-note');
    n.textContent = text;
    n.hidden = !text;
  }

  /** downloads the whole partition and saves it, resolves when the file is complete, throws on an error */
  async function rawBackup() {
    const r = await fetch('/fs?op=raw', { cache: 'no-store' });
    if (!r.ok) throw new Error(`${r.status} ${await r.text()}`);
    const total = Number(r.headers.get('X-Partition-Size')) || 0;
    const name = (/filename="([^"]+)"/.exec(r.headers.get('Content-Disposition') || '') || [])[1] || 'littlefs.bin';
    const reader = r.body.getReader();
    const parts = [];
    let got = 0;
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      parts.push(value);
      got += value.length;
      note(`raw backup: ${fmtBytes(got)}${total ? ` of ${fmtBytes(total)} (${Math.round(got * 100 / total)} %)` : ''}`);
    }
    if (total && got !== total) throw new Error(`only ${fmtBytes(got)} of ${fmtBytes(total)} received`);
    const url = URL.createObjectURL(new Blob(parts, { type: 'application/octet-stream' }));
    const a = newEl('a', { href: url });
    a.download = name;
    document.body.append(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 10000);
    note(`raw backup saved as ${name} (${fmtBytes(got)})`);
    return name;
  }

  async function format(j) {
    const mac = String(j.mac || '');
    const suffix = mac.replace(/:/g, '').slice(-6).toUpperCase();
    const mounted = j.littlefs && j.littlefs.mounted;
    const typed = prompt(
      (mounted ? 'The filesystem is mounted and in use: formatting erases ALL files (cfg, scripts, the web files).\n\n'
               : 'The filesystem is not mounted. Formatting erases what is left of it.\n\n') +
      'A raw backup of the whole partition is downloaded first.\n\n' +
      `To confirm, type the last 6 hex digits of the MAC of this device (${mac}):`);
    if (typed === null) return;
    if (typed.trim().toUpperCase() !== suffix) { note('format cancelled: the MAC digits do not match'); return; }
    try {
      await rawBackup();
    } catch (e) {
      if (!confirm(`The raw backup failed (${e.message}).\n\nFormat anyway, WITHOUT a backup?`)) { note(`format cancelled, the backup failed: ${e.message}`); return; }
    }
    note('formatting...');
    try {
      const r = await fetch(`/fs?op=format&confirm=${encodeURIComponent(typed.trim())}`, { method: 'POST' });
      note(`format: ${r.status} ${await r.text()}`);
    } catch (e) {
      note(`format failed: ${e.message}`);
    }
    refresh();
  }

  function fsActions(j) {
    const backup = newEl('button', { cls: 'cmd-btn', text: '⬇ raw backup', title: 'download the whole LittleFS partition as it is on flash (also when it does not mount); unpack it on a PC with mklittlefs -u, write it back with the recovery (filesystem image) or esptool' });
    backup.addEventListener('click', () => rawBackup().catch((e) => note(`raw backup failed: ${e.message}`)));
    const fmt = newEl('button', { cls: 'cmd-btn', text: '⚠ format', title: 'erase the filesystem; downloads the raw backup first, asks for the last 6 hex digits of the MAC' });
    fmt.addEventListener('click', () => format(j));
    return newEl('div', { cls: 'si-actions' }, backup, fmt);
  }

  // ── SD card: system/sd/mount, unmount, format/<id> ──
  // The format is confirmed with the id of the card (manufacturer + serial number of its CID), asked for first and
  // sent with the command: the device formats only the card with that id, not one put in meanwhile.

  async function sdCommand(cmd, timeoutMs) {
    try {
      const r = JSON.parse(await wsRequest(cmd, 'sd', timeoutMs || 15000));
      note(r.error ? `${cmd}: ${r.error}` : `${cmd}: ${r.info || 'ok'}`);
    } catch (e) {
      note(`${cmd} failed: ${e.message}`);
    }
    refresh();
  }

  async function sdFormat() {
    let card;
    try {
      card = JSON.parse(await wsRequest('system/sd/info', 'sd', 5000));
    } catch (e) { note(`system/sd/info failed: ${e.message}`); return; }
    if (!card.id) { note('format: no card answers (put one in and mount it)'); return; }
    const size = card.total_kb ? ` (${fmtBytes(card.total_kb * 1024)})` : '';
    if (!confirm(`Format the SD card ${card.id}${size}?\n\nEVERYTHING on the card is lost. FAT32, exFAT above 32 GB.`)) return;
    note(`formatting the card ${card.id}...`);
    await sdCommand(`system/sd/format/${card.id}`, 120000); // a large card takes a while
  }

  function sdActions(sd) {
    const btns = [];
    if (sd.mounted) {
      const un = newEl('button', { cls: 'cmd-btn', text: '⏏ unmount', title: 'unmount the card (system/sd/unmount), it can be taken out' });
      un.addEventListener('click', () => sdCommand('system/sd/unmount'));
      btns.push(un);
    } else {
      const m = newEl('button', { cls: 'cmd-btn', text: '⤓ mount', title: 'mount the card at /sd (system/sd/mount), with the settings of the boot' });
      m.addEventListener('click', () => sdCommand('system/sd/mount'));
      btns.push(m);
    }
    if (sd.can_format) {
      const f = newEl('button', { cls: 'cmd-btn', text: '⚠ format', title: 'format the card (system/sd/format/<id>): asks for its id first and shows it' });
      f.addEventListener('click', sdFormat);
      btns.push(f);
    }
    return newEl('div', { cls: 'si-actions' }, ...btns);
  }

  function status(text, kind) {
    const s = el('si-status');
    s.textContent = text;
    s.className = kind || '';
  }

  async function refresh() {
    if (busy) return;
    busy = true;
    try {
      const j = JSON.parse(await wsRequest('system/info', 'info', 5000));
      info = j;
      render(j);
      status(`updated ${new Date().toLocaleTimeString()}`);
    } catch (e) {
      status(`no answer (${e.message}), retrying`, 'err');
    } finally {
      busy = false;
    }
  }

  /** the auto refresh: system/runtime only, everything when the device restarted (uptime went back) */
  async function refreshRuntime() {
    if (!info) { refresh(); return; }
    if (busy) return;
    busy = true;
    let restarted = false;
    try {
      const j = JSON.parse(await wsRequest('system/runtime', 'runtime', 5000));
      restarted = typeof j.uptime_ms === 'number' && j.uptime_ms < (info.uptime_ms || 0);
      Object.assign(info, j);
      if (!restarted) renderRuntime(info);
      status(`runtime updated ${new Date().toLocaleTimeString()}`);
    } catch (e) {
      status(`no answer (${e.message}), retrying`, 'err');
    } finally {
      busy = false;
    }
    if (restarted) refresh();
  }

  /** runs while the tab is shown, stops by itself when another tab is chosen */
  function tick() {
    if (el('tab-info').hidden) { clearInterval(timer); timer = null; return; }
    if (el('si-auto').checked) refreshRuntime();
  }

  function onShow() {
    refresh();
    if (!timer) timer = setInterval(tick, REFRESH_MS);
  }

  el('si-refresh').addEventListener('click', refresh);

  window.SysInfoTab = { onShow, _sections: sections };
  onShow();
})();

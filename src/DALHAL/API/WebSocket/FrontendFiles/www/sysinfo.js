// ── System Info tab: what runs on the device (system/info) ───────────────────────────────────────
// Build (version, date/time of the build, env, git commit), chip, the partition the firmware runs from, runtime
// (uptime, heap, reset reason) and LittleFS. Refreshed every 5 s while the tab is shown, so after an update the
// new build date shows up by itself once the device is back. The browser remembers the last build it saw and
// marks a new one ("new build").

(() => {
  const STORE_KEY = 'dalhal.sysinfo.lastBuild';
  const REFRESH_MS = 5000;
  let timer = null;
  let busy = false;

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
    if ('flash_size' in j) chip.push(['flash', fmtBytes(take('flash_size'))]);
    out.push(['Chip', chip]);

    const fw = [];
    const p = take('partition');
    if (p) {
      fw.push(['partition', `${p.label} @ ${hex(p.offset)}`]);
      fw.push(['partition size', fmtBytes(p.size)]);
      fw.push(['layout', p.recovery_layout ? 'recovery updater + one app' : 'two app partitions (ota_0/ota_1)']);
    }
    if ('sketch_size' in j) fw.push(['sketch', fmtBytes(take('sketch_size'))]);
    if ('free_sketch_space' in j) fw.push(['free sketch space', fmtBytes(take('free_sketch_space'))]);
    if (fw.length) out.push(['Firmware', fw]);

    const rt = [];
    if ('uptime_ms' in j) rt.push(['uptime', fmtUptime(take('uptime_ms'))]);
    rt.push(['reset reason', take('reset_reason')]);
    if ('heap' in j) rt.push(['free heap', fmtBytes(take('heap'))]);
    if ('max_block' in j) rt.push(['largest block', fmtBytes(take('max_block'))]);
    out.push(['Runtime', rt]);

    const fs = take('littlefs');
    if (fs) {
      out.push(['LittleFS', fs.mounted
        ? [['used', `${fmtBytes(fs.used_bytes)} of ${fmtBytes(fs.total_bytes)} (${Math.round(fs.used_bytes * 100 / Math.max(1, fs.total_bytes))} %)`]]
        : [['state', 'not mounted']]]);
    }

    const other = Object.keys(j).filter((k) => !used.has(k)).map((k) => [k, typeof j[k] === 'object' ? JSON.stringify(j[k]) : j[k]]);
    if (other.length) out.push(['Other', other]);
    return out;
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
      for (const [k, v] of rows) {
        if (v === undefined || v === null || v === '') continue;
        table.append(newEl('tr', {}, newEl('th', { text: k }), newEl('td', { text: String(v) })));
      }
      panel.append(table);
      if (title === 'Firmware' && j.partition && j.partition.recovery_layout) panel.append(updaterButton());
      body.append(panel);
    }
  }

  /** restarts the device into the recovery updater (system/update) */
  function updaterButton() {
    const b = newEl('button', { cls: 'cmd-btn', text: '⬆ start the updater', title: 'restart into the recovery updater: upload a firmware at http://<device>/ or with espota (pio upload)' });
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
      render(j);
      status(`updated ${new Date().toLocaleTimeString()}`);
    } catch (e) {
      status(`no answer (${e.message}), retrying`, 'err');
    } finally {
      busy = false;
    }
  }

  /** runs while the tab is shown, stops by itself when another tab is chosen */
  function tick() {
    if (el('tab-info').hidden) { clearInterval(timer); timer = null; return; }
    if (el('si-auto').checked) refresh();
  }

  function onShow() {
    refresh();
    if (!timer) timer = setInterval(tick, REFRESH_MS);
  }

  el('si-refresh').addEventListener('click', refresh);

  window.SysInfoTab = { onShow, _sections: sections };
  onShow();
})();

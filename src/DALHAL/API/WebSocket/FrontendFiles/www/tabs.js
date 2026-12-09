// ── Tabs ──────────────────────────────────────────────────────────────────────
// One page per tab (<div id="tab-NAME" class="tab-page">), selected by the url hash (#console, #files),
// so a tab can be bookmarked and the back button works. The WebSocket (main.js) is shared by all tabs.
// A tab with a script gets it loaded the first time it is shown, later it gets onShow() called.
// #NAME=ARG passes ARG to the tab, e.g. #files=/cfg.json opens that file.

const TABS = {
  console: { script: null },
  files:   { script: 'files.js', api: () => window.FilesTab },
  config:  { script: 'config.js', api: () => window.ConfigTab },
  // the same editor page for /sys/cfg.json (config.js keeps the state of both files)
  system:  { page: 'config', script: 'config.js', api: () => window.ConfigTab },
  scripts: { script: 'scripts.js', api: () => window.ScriptsTab },
  transfer: { script: 'transfer.js', api: () => window.TransferTab },
  info:    { script: 'sysinfo.js', api: () => window.SysInfoTab },
};
const tabLoaded = {};

function showTab(hash) {
  let name = hash.split('=')[0];
  if (!(name in TABS)) name = 'console';
  const page = TABS[name].page || name;
  document.querySelectorAll('.tab-page').forEach(p => { p.hidden = p.id !== 'tab-' + page; });
  document.querySelectorAll('#tabs a').forEach(a => a.classList.toggle('active', a.dataset.tab === name));

  const tab = TABS[name];
  if (tab.script && !tabLoaded[tab.script]) { // one script can serve two tabs (config, system)
    tabLoaded[tab.script] = true;
    document.body.append(newEl('script', { src: tab.script })); // calls its own onShow when loaded
  } else if (tab.api && tab.api()) {
    tab.api().onShow(name);
  }
}

/**
 * adds a tab after the built in ones (extensions, ext-loader.js): name is the hash (#name), page is an empty
 * <div id="tab-NAME" class="tab-page">, onShow(page) is called every time the tab is shown (the first time too).
 * When the page was opened with #name, the tab is shown right away.
 */
function addTab(name, { title, tooltip, onShow }) {
  if (name in TABS) throw new Error(`tab ${name} already exists`);
  const page = newEl('div', { id: 'tab-' + name, cls: 'tab-page' });
  page.hidden = true;
  document.body.append(page);
  const api = { onShow: () => { if (onShow) onShow(page); } };
  TABS[name] = { script: null, api: () => api };
  el('tabs').append(newEl('a', { href: '#' + name, text: title || name, title: tooltip || null, 'data-tab': name }));
  if (location.hash.slice(1).split('=')[0] === name) showTab(name);
  return page;
}

window.addEventListener('hashchange', () => showTab(location.hash.slice(1)));
showTab(location.hash.slice(1));

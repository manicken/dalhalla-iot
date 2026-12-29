// ── notify: small pop-up messages, as RED.notify of Node-RED ──────────────────────
//   notify(msg, type = 'info', { fixed, sticky, timeout, onClose })   type: info | success | warning | error
// The message is plain text (never html), a new line in it breaks the line. Every message is also written to the
// log of the Console tab (logText), so it can be read and copied later.
//   info/success/warning   close themselves after timeout (warning a bit longer)
//   error                  sticky: stays until it is clicked or the next click anywhere on the page
//   fixed                  stays until it is clicked (or close() is called)
// A click on a message closes it, at most MAX are shown (the oldest not fixed one goes first).
// Returns the element, its close() closes it.
window.notify = (() => {
  const MAX = 5;
  const open = [];
  let box = null;
  const container = () => box || (box = document.body.appendChild(newEl('div', { id: 'notifications' })));
  const time = () => new Date().toTimeString().slice(0, 8);

  return function notify(msg, type = 'info', opts = {}) {
    const text = String(msg);
    if (typeof logText === 'function') logText(`[${time()} ${type}] ${text}`);

    const fixed = !!opts.fixed;
    const sticky = opts.sticky !== undefined ? !!opts.sticky : type === 'error';
    const timeout = opts.timeout || (type === 'warning' ? 5000 : 3000);
    for (let shown = open.filter((x) => !x.fixed); shown.length >= MAX; shown = open.filter((x) => !x.fixed)) shown[0].close();

    const n = newEl('div', { cls: `notify notify-${type}`, text, title: 'click to close' });
    n.fixed = fixed;
    let timer = null;
    // sticky: the next click anywhere closes it (registered after the click that caused it)
    const outside = (e) => { if (!n.contains(e.target)) n.close(); };
    n.close = () => {
      const i = open.indexOf(n);
      if (i < 0) return;
      open.splice(i, 1);
      clearTimeout(timer);
      document.removeEventListener('pointerdown', outside, true);
      n.classList.remove('show');
      setTimeout(() => n.remove(), 200);
      if (opts.onClose) opts.onClose();
    };
    n.addEventListener('click', n.close);
    container().append(n);
    requestAnimationFrame(() => n.classList.add('show'));
    if (sticky && !fixed) setTimeout(() => { if (open.includes(n)) document.addEventListener('pointerdown', outside, true); }, 0);
    else if (!fixed) timer = setTimeout(n.close, timeout);
    open.push(n);
    return n;
  };
})();

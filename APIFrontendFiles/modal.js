/**
 * modal.js — the Modal API on top of AppWindow (appwindow.js), so its users stay as they are.
 *
 * Two styles, both from the same class:
 *   - Free floating tool window (default): draggable and resizable, no backdrop, stays open beside the other UI.
 *   - Blocking dialog: `backdrop: true` adds a dimmed overlay, click-outside and Escape close it, typically with
 *     `draggable: false` (the WiFi setup form, the choice dialogs of the Config tab). Not resizable by default.
 *
 * Usage (as before):
 *   const modal = new Modal({ title: "REGO600 Control Panel" });
 *   modal.setBody(someElement);
 *   modal.setFooter(someButtonRow);  // optional
 *   modal.mount();                   // nothing to do any more: AppWindow mounts itself
 *   modal.open();
 */
class Modal extends AppWindow {
	constructor({
		id,
		title = "",
		width,
		height,
		x,
		y,
		persistKey,
		closable = true,
		draggable = true,
		backdrop = false,
		resizable = !backdrop,
		closeOnBackdropClick = true,
		closeOnEscape = backdrop,
		onClose,
		onOpen,
		onResize,
	} = {}) {
		super({ id, title, width, height, x, y, persistKey, closable, draggable, backdrop, resizable, closeOnBackdropClick, closeOnEscape, onClose, onOpen, onResize });
		// the old member names
		this.bodyEl = this.body_el;
		this.footerEl = this.footer_el;
		this.titleEl = this.title_el;
		this.backdropEl = this.backdrop_el;
	}

	/** AppWindow mounts itself in its constructor */
	mount() { return this; }
}

/**
 * A dialog for a long task (unzip, zip download, raw backup, ...): a text, a progress bar, the current file, a list
 * of notes, and at the end the result with an OK button. It can not be closed while the task runs, and leaving the
 * page asks first.
 *
 * opts.cancel         the text of a cancel button (none: the task can not be cancelled)
 * opts.confirmCancel  asked before it cancels (a task that leaves half a result, e.g. an unzip)
 * opts.onMsg(t, err)  every step and the result also go here (the status line of a tab)
 *
 * Cancel only sets dlg.cancelled: the task checks it between its steps (between two files: the current file is
 * always finished, the rest is skipped) and ends with dlg.done(...) as usual.
 */
function busyDialog(title, opts = {}) {
	const text = newEl('div', { cls: 'busy-text' });
	const bar = newEl('progress', { cls: 'busy-bar' });
	const file = newEl('div', { cls: 'busy-file' });
	const list = newEl('div', { cls: 'busy-list' });
	const onMsg = opts.onMsg || (() => {});
	const m = new Modal({ title, backdrop: true, draggable: false, closable: false, closeOnBackdropClick: false, closeOnEscape: false, width: 480 });
	m.setBody(newEl('div', { cls: 'busy' }, text, bar, file, list));
	const leave = (e) => { e.preventDefault(); e.returnValue = ''; }; // reload / leave the page: ask first
	window.addEventListener('beforeunload', leave);
	let finished = false;
	const dlg = {
		cancelled: false,
		/** what is done now; done/total for the bar (no total: a moving bar) */
		step(t, f = '', done, total) {
			text.textContent = t;
			file.textContent = f;
			if (total) { bar.max = total; bar.value = done; } else bar.removeAttribute('value');
			onMsg(f ? `${t} ${f}` : t, false);
		},
		/** a line in the list below (a failed or skipped file) */
		note(line, isErr = true) { list.append(newEl('div', { cls: isErr ? 'err' : '', text: line })); },
		/** the end: the result text and an OK button that closes the dialog */
		done(t, isErr = false) {
			if (finished) return;
			finished = true;
			window.removeEventListener('beforeunload', leave);
			bar.hidden = true;
			file.textContent = '';
			text.textContent = t;
			text.classList.toggle('err', isErr);
			onMsg(t, isErr);
			const ok = newEl('button', { cls: 'cmd-btn', text: 'OK', onclick: () => m.destroy() });
			m.setFooter(newEl('div', { cls: 'busy-foot' }, ok));
			ok.focus();
		},
		/** closes at once (cancelled before anything was done) */
		close() { finished = true; window.removeEventListener('beforeunload', leave); m.destroy(); },
		/** removes the cancel button: from now on the task can not be stopped (e.g. the format itself) */
		noCancel() { if (!finished) m.setFooter(newEl('div', { cls: 'busy-foot' })); },
	};
	if (opts.cancel) {
		const btn = newEl('button', { cls: 'cmd-btn', text: opts.cancel });
		btn.onclick = () => {
			if (finished || dlg.cancelled) return;
			if (opts.confirmCancel && !confirm(opts.confirmCancel)) return;
			dlg.cancelled = true;
			btn.disabled = true;
			btn.textContent = 'cancelling…';
		};
		m.setFooter(newEl('div', { cls: 'busy-foot' }, btn));
	}
	m.open();
	return dlg;
}

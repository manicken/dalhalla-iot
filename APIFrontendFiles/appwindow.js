/**
 * appwindow.js — movable, resizable windows (AppWindow), from the author's WebScope project
 * (WebScope/frontend/js/libs/internal/AppWindows), trimmed for DALHAL:
 *   - AppWindows: z-order (the clicked window comes to the front), events, the active window. WebScope's taskbar,
 *     window factories and setting storage are left out.
 *   - new: the options id, width, height, x, y (the first size and place) and persistKey: the window remembers
 *     its size and place in the browser (localStorage "dalhal.win.<persistKey>") after it was moved or resized.
 *
 * Usage:
 *   const w = new AppWindow({ title: "GPIO list", resizable: true, width: 520, height: 600, persistKey: "gpio-list" });
 *   w.setBody(someElement);   // the body fills the window: give the content height: 100% to follow resizes
 *   w.open();
 * The window is mounted (document.body) by the constructor; close() hides it, destroy() removes it.
 */

class AppWindows {
	static events = new EventTarget();
	static #zOffset = 2000;
	static #windows = [];

	static emit(type, win) {
		AppWindows.events.dispatchEvent(new CustomEvent(type, { detail: { window: win } }));
	}
	static addToList(win) { AppWindows.#windows.push(win); }
	static removeFromList(win) {
		const i = AppWindows.#windows.indexOf(win);
		if (i !== -1) AppWindows.#windows.splice(i, 1);
	}
	static #updateZIndexes() {
		for (let i = 0; i < AppWindows.#windows.length; i++) AppWindows.#windows[i].setZIndex(i * 2 + AppWindows.#zOffset);
	}
	/** bring to the front of the z-stack (also for a new window) */
	static bringToFront(win) {
		AppWindows.removeFromList(win);
		AppWindows.addToList(win);
		AppWindows.#updateZIndexes();
	}
	/** the open window on top */
	static getActiveWindow() {
		for (let i = AppWindows.#windows.length - 1; i >= 0; i--) {
			if (AppWindows.#windows[i].isOpen()) return AppWindows.#windows[i];
		}
		return null;
	}
}

// the size and place of windows with a persistKey, kept by the browser
AppWindows.events.addEventListener('moved', (e) => e.detail.window.saveGeometry());
AppWindows.events.addEventListener('resized', (e) => e.detail.window.saveGeometry());

class AppWindow extends EventTarget {

	static Modes = Object.freeze({ Open: 0, Minimized: 1, Closed: 3 });

	#mode = AppWindow.Modes.Closed;
	get mode() { return this.#mode; }
	set mode(newMode) {
		if (newMode == undefined) newMode = AppWindow.Modes.Closed;
		const oldMode = this.#mode;
		if (oldMode == newMode) return;
		this.#mode = newMode;
		if (this.isOpen(newMode)) {
			if (this.isClosed(oldMode)) {
				AppWindows.emit("open", this);
				requestAnimationFrame(() => { this.onOpen?.(this); });
			} else if (this.isMinimized(oldMode)) {
				AppWindows.emit("show", this);
				requestAnimationFrame(() => { this.onShow?.(this); });
			}
		} else if (this.isClosed(newMode)) {
			AppWindows.emit("close", this);
			this.onClose?.(this);
		} else if (this.isMinimized(newMode)) {
			AppWindows.emit("minimize", this);
			this.onMinimize?.(this);
		}
	}
	/** mode is optional, the window's own when left out */
	isOpen(mode = undefined) { return (mode ?? this.mode) == AppWindow.Modes.Open; }
	isClosed(mode = undefined) { return (mode ?? this.mode) == AppWindow.Modes.Closed; }
	isMinimized(mode = undefined) { return (mode ?? this.mode) == AppWindow.Modes.Minimized; }

	constructor({
		id,
		title = "",
		width,
		height,
		x,
		y,
		persistKey,
		closable = true,
		minimizable = false,
		draggable = true,
		backdrop = false,
		resizable = false,
		minWidth = 250,
		minHeight = 150,
		closeOnBackdropClick = true,
		closeOnEscape = backdrop,
		canBeDestroyed = true,
		onClose,
		onOpen,
		onShow,
		onMinimize,
		onResize,
	} = {}) {
		super();
		this.title = title;
		this.onClose = onClose;
		this.onOpen = onOpen;
		this.onShow = onShow;
		this.onMinimize = onMinimize;
		this.onResize = onResize;
		this.hasBackdrop = backdrop;
		this.canBeDestroyed = canBeDestroyed;
		this.persistKey = persistKey;
		this.minWidth = minWidth;
		this.minHeight = minHeight;

		this.el = document.createElement("div");
		this.el.className = "AppWindow";
		if (id) this.el.id = id;

		this.header_el = document.createElement("div");
		this.header_el.className = "AppWindow-header";

		this.title_el = document.createElement("div");
		this.title_el.className = "AppWindow-title";
		this.title_el.id = `${id || "appwin-" + Math.random().toString(36).slice(2, 9)}-title`;
		this.title_el.textContent = title;
		this.header_el.appendChild(this.title_el);

		if (backdrop) {
			this.el.setAttribute("role", "dialog");
			this.el.setAttribute("aria-modal", "true");
			this.el.setAttribute("aria-labelledby", this.title_el.id);
		}
		const controls_el = document.createElement("div");
		controls_el.className = "AppWindow-controls";
		this.header_el.appendChild(controls_el);
		if (minimizable) {
			this.minimizeBtn_el = document.createElement("button");
			this.minimizeBtn_el.className = "AppWindow-control AppWindow-minimize";
			this.minimizeBtn_el.type = "button";
			this.minimizeBtn_el.setAttribute("aria-label", "Minimize");
			this.minimizeBtn_el.textContent = "_";
			this.minimizeBtn_el.addEventListener("pointerdown", (e) => { e.stopPropagation(); });
			this.minimizeBtn_el.addEventListener("click", () => this.#minimize());
			controls_el.appendChild(this.minimizeBtn_el);
		}
		if (closable) {
			this.closeBtn_el = document.createElement("button");
			this.closeBtn_el.className = "AppWindow-control AppWindow-close";
			this.closeBtn_el.type = "button";
			this.closeBtn_el.setAttribute("aria-label", "Close");
			this.closeBtn_el.textContent = "×";
			this.closeBtn_el.addEventListener("pointerdown", (e) => { e.stopPropagation(); });
			this.closeBtn_el.addEventListener("click", () => this.close());
			controls_el.appendChild(this.closeBtn_el);
		}

		this.body_el = document.createElement("div");
		this.body_el.className = "AppWindow-body";

		this.footer_el = document.createElement("div");
		this.footer_el.className = "AppWindow-footer";
		this.footer_el.style.display = "none"; // hidden until setFooter() is used

		this.el.appendChild(this.header_el);
		this.el.appendChild(this.body_el);
		this.el.appendChild(this.footer_el);

		this.el.addEventListener("pointerdown", () => { this.#show(); });

		if (backdrop) {
			this.backdrop_el = document.createElement("div");
			this.backdrop_el.className = "AppWindow-backdrop";
			this.backdrop_el.appendChild(this.el);
			if (closeOnBackdropClick) {
				this.backdrop_el.addEventListener("click", (e) => { if (e.target === this.backdrop_el) this.close(); });
			}
		}
		if (closeOnEscape) {
			this._onEscape = (e) => { if (e.key === "Escape" && this.isOpen()) this.close(); };
		}
		if (draggable) this.#makeDraggable(this.header_el);
		if (resizable) this.#makeResizable();

		// the first size and place: the remembered ones (persistKey), else the options, else centered
		const saved = this.#loadGeometry();
		const w = saved.width ?? width, h = saved.height ?? height;
		if (w) this.el.style.width = `${w}px`;
		if (h) this.el.style.height = `${h}px`;
		this.#setInitialPosition(saved.x ?? x, saved.y ?? y);

		this.#mount();
		AppWindows.addToList(this);
		AppWindows.emit("added", this);
	}

	#setInitialPosition(x, y) {
		// default: roughly centered; kept inside the browser window
		const width = parseInt(this.el.style.width) || 400;
		let left = x ?? Math.max(20, (window.innerWidth - width) / 2);
		let top = y ?? Math.max(20, window.innerHeight * 0.1);
		left = Math.max(0, Math.min(left, window.innerWidth - 80));
		top = Math.max(0, Math.min(top, window.innerHeight - 40));
		this.el.style.left = `${left}px`;
		this.el.style.top = `${top}px`;
	}

	#storageKey() { return this.persistKey ? `dalhal.win.${this.persistKey}` : null; }
	#loadGeometry() {
		const k = this.#storageKey();
		if (!k) return {};
		try { return JSON.parse(localStorage.getItem(k) || "{}"); } catch (e) { return {}; }
	}
	/** remembers size and place (persistKey), called after a move or resize */
	saveGeometry() {
		const k = this.#storageKey();
		if (!k) return;
		const px = (v) => (v && v.endsWith("px") ? parseInt(v) : undefined);
		const g = { x: px(this.el.style.left), y: px(this.el.style.top), width: px(this.el.style.width), height: px(this.el.style.height) };
		try { localStorage.setItem(k, JSON.stringify(g)); } catch (e) { /* private mode */ }
	}

	#makeDraggable(handle) {
		let dragging = false;
		let startX, startY, startLeft, startTop;
		handle.addEventListener("pointerdown", (e) => {
			if (e.target.closest(".AppWindow-control")) return; // not on the buttons
			dragging = true;
			const rect = this.el.getBoundingClientRect();
			startX = e.clientX; startY = e.clientY;
			startLeft = rect.left; startTop = rect.top;
			this.el.classList.add("AppWindow--dragging");
			handle.setPointerCapture(e.pointerId);
		});
		handle.addEventListener("pointermove", (e) => {
			if (!dragging) return;
			const maxLeft = window.innerWidth - this.el.offsetWidth;
			const maxTop = window.innerHeight - this.el.offsetHeight;
			this.el.style.left = `${Math.min(Math.max(0, startLeft + e.clientX - startX), Math.max(0, maxLeft))}px`;
			this.el.style.top = `${Math.min(Math.max(0, startTop + e.clientY - startY), Math.max(0, maxTop))}px`;
		});
		const end = (e) => {
			if (!dragging) return;
			dragging = false;
			this.el.classList.remove("AppWindow--dragging");
			try { handle.releasePointerCapture(e.pointerId); } catch (_) {}
			AppWindows.emit("moved", this);
		};
		handle.addEventListener("pointerup", end);
		handle.addEventListener("pointercancel", end);
	}

	#addResizeHandle(className, resizeFn) {
		const handle = document.createElement("div");
		handle.className = `AppWindow-resize-handle ${className}`;
		this.el.appendChild(handle);
		let resizing = false;
		let startW, startH, startPX, startPY, startL, startT;
		handle.addEventListener("pointerdown", (e) => {
			resizing = true;
			this.#show();
			const rect = this.el.getBoundingClientRect();
			startPX = e.clientX; startPY = e.clientY;
			startL = rect.left; startT = rect.top;
			startW = rect.width; startH = rect.height;
			this.el.classList.add("AppWindow--resizing");
			handle.setPointerCapture(e.pointerId);
			e.preventDefault();
			e.stopPropagation();
		});
		handle.addEventListener("pointermove", (e) => {
			if (!resizing) return;
			const s = resizeFn(startL, startT, startW, startH, e.clientX - startPX, e.clientY - startPY, this.minWidth, this.minHeight);
			this.el.style.left = `${s.x}px`;
			this.el.style.top = `${s.y}px`;
			this.el.style.width = `${s.width}px`;
			this.el.style.height = `${s.height}px`;
			this.onResize?.(this);
		});
		const end = (e) => {
			if (!resizing) return;
			resizing = false;
			this.el.classList.remove("AppWindow--resizing");
			try { handle.releasePointerCapture(e.pointerId); } catch (_) {}
			AppWindows.emit("resized", this);
		};
		handle.addEventListener("pointerup", end);
		handle.addEventListener("pointercancel", end);
		return handle;
	}

	#makeResizable() {
		this.#addResizeHandle("top-left", (x, y, w, h, dx, dy, minW, minH) => {
			const width = Math.max(minW, w - dx), height = Math.max(minH, h - dy);
			return { x: x + (w - width), y: y + (h - height), width, height };
		});
		this.#addResizeHandle("top-right", (x, y, w, h, dx, dy, minW, minH) => {
			const width = Math.max(minW, w + dx), height = Math.max(minH, h - dy);
			return { x, y: y + (h - height), width, height };
		});
		this.#addResizeHandle("bottom-left", (x, y, w, h, dx, dy, minW, minH) => {
			const width = Math.max(minW, w - dx);
			return { x: x + (w - width), y, width, height: Math.max(minH, h + dy) };
		});
		this.#addResizeHandle("bottom-right", (x, y, w, h, dx, dy, minW, minH) => ({ x, y, width: Math.max(minW, w + dx), height: Math.max(minH, h + dy) }));
		this.#addResizeHandle("bottom", (x, y, w, h, dx, dy, minW, minH) => ({ x, y, width: w, height: Math.max(minH, h + dy) }));
		this.#addResizeHandle("right", (x, y, w, h, dx, dy, minW, minH) => ({ x, y, width: Math.max(minW, w + dx), height: h }));
		this.#addResizeHandle("top", (x, y, w, h, dx, dy, minW, minH) => {
			const height = Math.max(minH, h - dy);
			return { x, y: y + (h - height), width: w, height };
		});
		this.#addResizeHandle("left", (x, y, w, h, dx, dy, minW, minH) => {
			const width = Math.max(minW, w - dx);
			return { x: x + (w - width), y, width, height: h };
		});
	}

	/** replace the body with the given node */
	setBody(node) { this.body_el.replaceChildren(node); return this; }
	/** replace the footer with the given node (e.g. a button row) */
	setFooter(node) { this.footer_el.replaceChildren(node); this.footer_el.style.display = ""; return this; }
	setTitle(title) { this.title_el.textContent = title; return this; }
	getTitle() { return this.title_el.textContent; }

	#mount(parent = document.body) {
		parent.appendChild(this.hasBackdrop ? this.backdrop_el : this.el);
		return this;
	}

	setZIndex(zIndex) {
		this.el.style.zIndex = zIndex;
		this.zIndex = zIndex;
		if (this.hasBackdrop) this.backdrop_el.style.zIndex = zIndex - 1;
	}

	#setVisible(visible) {
		this.el.classList.toggle("AppWindow--open", visible);
		if (this.hasBackdrop) this.backdrop_el.classList.toggle("AppWindow-backdrop--open", visible);
	}
	#setEscapeListener() {
		if (this._onEscape) {
			document.removeEventListener("keydown", this._onEscape);
			document.addEventListener("keydown", this._onEscape);
		}
	}
	#removeEscapeListener() {
		if (this._onEscape) document.removeEventListener("keydown", this._onEscape);
	}

	open() { return this.#show(); }

	#show() {
		this.#setVisible(true);
		this.#setEscapeListener();
		AppWindows.bringToFront(this);
		if (this.mode == AppWindow.Modes.Open) AppWindows.emit("show", this);
		else this.mode = AppWindow.Modes.Open;
		return this;
	}

	#minimize() {
		this.#setVisible(false);
		this.#removeEscapeListener();
		this.mode = AppWindow.Modes.Minimized;
		return this;
	}

	/** open when closed, close when open */
	toggle() { return this.isOpen() ? this.close() : this.open(); }

	close() {
		this.#setVisible(false);
		this.#removeEscapeListener();
		this.mode = AppWindow.Modes.Closed;
		return this;
	}

	destroy() {
		if (!this.canBeDestroyed) return false;
		this.#removeEscapeListener();
		(this.hasBackdrop ? this.backdrop_el : this.el).remove();
		AppWindows.removeFromList(this);
		AppWindows.emit("destroy", this);
		return true;
	}
}

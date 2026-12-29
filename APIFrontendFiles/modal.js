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

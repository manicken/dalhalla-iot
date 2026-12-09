/**
 * Script: runtime JavaScript in the GUI, to try things on the device without an own tool (e.g. the WebSocket of
 * a UART_BRIDGE). Install: the files of this folder to LittleFS /api/ext/script/ (docs/EXTENSIONS.md).
 *
 * The scripts are files in /api/ext/script/scripts/ on the device. A script is the body of an async function:
 * await works at the top. Stop (or Run again) ends it: its WebSockets, timers and listeners are closed, a waiting
 * sleep() throws, so nothing of a stopped script keeps running. What a script gets:
 *
 *   log(...values)            to the output (objects as JSON, bytes as hex)
 *   hex(bytes), text(bytes), bytes(text | array)   conversions (bytes = Uint8Array)
 *   sleep(ms)                 Promise, throws when the script is stopped
 *   setTimeout/setInterval/clearTimeout/clearInterval   as usual, cleared by Stop
 *   api.send(cmd)             a DALHAL command, the answer goes to the console log
 *   api.request(cmd, tag)     Promise of the answer (text) of the chunked answer with that tag
 *   api.cmd(cmd)              api.request with the tag the firmware uses for cmd, the answer parsed as JSON
 *   api.read(path), api.write(path, value)   hal/read/value, hal/write/value of a device (uid or uid#func)
 *   api.devices(type)         the running devices
 *   api.onTag(tag, fn), api.onLog(fn)        listeners
 *   api.ws(path)              an own WebSocket (path on this device, e.g. '/uart/ser', or a full ws:// url):
 *                               .ready (Promise), .send(bytes | text as bytes), .sendText(text), .command(text)
 *                               (sendText + the next text frame), .onText(fn), .onBinary(fn), .onClose(fn), .close()
 *   api.fs.read(path), .readBytes(path), .write(path, data), .list(path)   LittleFS (fs=littlefs)
 */
(() => {
	const AsyncFunction = Object.getPrototypeOf(async function () {}).constructor;
	const MAX_LINES = 2000;
	const NEW_SCRIPT = "// a new script: the body of an async function (await works here)\nlog('hello', await api.cmd('system/info'));\n";

	/** thrown into a waiting sleep() when the script is stopped */
	class Stopped extends Error { constructor() { super("stopped"); this.name = "Stopped"; } }

	const toBytes = (d) => {
		if (d instanceof Uint8Array) return d;
		if (d instanceof ArrayBuffer) return new Uint8Array(d);
		if (Array.isArray(d)) return Uint8Array.from(d);
		if (typeof d === "string") return new TextEncoder().encode(d);
		throw new Error("bytes: a Uint8Array, ArrayBuffer, array of numbers or a string");
	};
	const hex = (d) => [...toBytes(d)].map((b) => b.toString(16).padStart(2, "0")).join(" ");
	const text = (d) => new TextDecoder("utf-8").decode(toBytes(d));

	/** the tag the firmware gives the answer of cmd (BlockStreamer), null when it is not known */
	function tagOf(cmd) {
		const p = cmd.split(/[/#]/);
		if (p[0] === "hal" && ["read", "rd", "write", "wr"].includes(p[1])) {
			const dir = (p[1] === "rd" || p[1] === "read") ? "read" : "write";
			return `hal/${dir}/${p[2] === "str" ? "string" : p[2] === "val" ? "value" : p[2]}`;
		}
		const known = { "hal/exec": "hal/exec", "hal/config/list": "printDevices", "hal/meta/gpio": "getAvailableGPIOs",
			"hal/config/reload": "reloadJSON", "system/info": "info", "system/heap": "heap", "system/ver": "ver",
			"help": "help", "wifi/scan": "wifi/scan" };
		for (const [k, v] of Object.entries(known)) if (cmd === k || cmd.startsWith(k + "/")) return v;
		return null;
	}

	DalhalExt.register({
		id: "script",
		title: "Script",
		api: 1,

		init(ctx) {
			ctx.loadCss("style.css");
			const SCRIPTS = "/api/" + ctx.base + "scripts"; // the folder on LittleFS
			let editor = null, out = null, select = null, status = null, nameLabel = null;
			let current = null;   // the name of the open script, null = not saved yet
			let dirty = false;
			let run = null;       // the running script

			// ── LittleFS ──
			async function fsCall(method, query, body) {
				const r = await fetch(`/fs?${query}`, { method, body, cache: "no-store" });
				if (!r.ok) throw new Error(`${r.status} ${await r.text()}`);
				return r;
			}
			const fsPath = (p) => `fs=littlefs&path=${encodeURIComponent(p)}`;
			const fsApi = {
				read: async (p) => (await fsCall("GET", fsPath(p))).text(),
				readBytes: async (p) => new Uint8Array(await (await fsCall("GET", fsPath(p))).arrayBuffer()),
				write: async (p, data) => { await fsCall("PUT", fsPath(p), new Blob([typeof data === "string" ? data : toBytes(data)], { type: "application/octet-stream" })); },
				list: async (p) => (await fsCall("GET", "op=list&" + fsPath(p))).json(),
			};

			// ── output ──
			function print(cls, parts) {
				const line = parts.map((v) => {
					if (typeof v === "string") return v;
					if (v instanceof Uint8Array || v instanceof ArrayBuffer) return "[" + hex(v) + "]";
					if (v instanceof Error) return v.message;
					try { return JSON.stringify(v); } catch (e) { return String(v); }
				}).join(" ");
				out.append(newEl("div", { cls: "sc-line " + cls, text: `${new Date().toTimeString().slice(0, 8)}  ${line}` }));
				while (out.childElementCount > MAX_LINES) out.firstChild.remove();
				out.scrollTop = out.scrollHeight;
			}

			// ── running ──
			function stop(reason) {
				if (!run) return;
				const r = run;
				run = null;
				r.active = false;
				r.timers.forEach((t) => { clearTimeout(t); clearInterval(t); });
				r.sockets.forEach((s) => { try { s.close(); } catch (e) { /* closed */ } });
				r.offs.forEach((off) => { if (typeof off === "function") off(); });
				r.sleeps.forEach((reject) => reject(new Stopped()));
				if (reason) print("sc-info", [reason]);
				setStatus();
			}

			function openWs(r, path) {
				const url = /^wss?:\/\//.test(path) ? path : `ws://${location.host}${path.startsWith("/") ? "" : "/"}${path}`;
				const s = new WebSocket(url);
				s.binaryType = "arraybuffer";
				r.sockets.push(s);
				const on = { text: [], binary: [], close: [] };
				const waitingText = [];
				const call = (fn, arg) => { if (!r.active) return; try { fn(arg); } catch (e) { print("sc-err", ["callback:", e]); } };
				const ready = new Promise((resolve, reject) => {
					s.onopen = () => resolve();
					s.onerror = () => reject(new Error(`WebSocket ${path} could not be opened`));
				});
				ready.catch(() => {}); // not awaited by every script
				s.onmessage = (e) => {
					if (typeof e.data === "string") {
						if (waitingText.length) waitingText.shift()(e.data);
						else on.text.forEach((fn) => call(fn, e.data));
					} else {
						const b = new Uint8Array(e.data);
						on.binary.forEach((fn) => call(fn, b));
					}
				};
				s.onclose = (e) => { on.close.forEach((fn) => call(fn, e)); while (waitingText.length) waitingText.shift()(null); };
				const whenOpen = (fn) => (s.readyState === WebSocket.OPEN ? fn() : ready.then(fn));
				return {
					ready,
					send: (d) => whenOpen(() => s.send(toBytes(d))),
					sendText: (t) => whenOpen(() => s.send(String(t))),
					/** sendText, resolves with the next text frame (null when the socket closes first) */
					command: (t) => new Promise((resolve) => { waitingText.push(resolve); whenOpen(() => s.send(String(t))); }),
					onText: (fn) => on.text.push(fn),
					onBinary: (fn) => on.binary.push(fn),
					onClose: (fn) => on.close.push(fn),
					close: () => s.close(),
					get open() { return s.readyState === WebSocket.OPEN; },
				};
			}

			async function runScript() {
				stop("stopped (run again)");
				const code = editor.get();
				const r = { active: true, timers: new Set(), sockets: [], offs: [], sleeps: new Set() };
				run = r;
				setStatus();
				const check = () => { if (!r.active) throw new Stopped(); };
				const api = {
					send: (cmd) => { check(); ctx.send(cmd); },
					request: (cmd, tag, ms = 15000) => { check(); return ctx.request(cmd, tag, ms); },
					cmd: async (cmd, ms = 15000) => {
						check();
						const tag = tagOf(cmd);
						if (!tag) throw new Error(`api.cmd: the answer tag of "${cmd}" is not known, use api.request(cmd, tag)`);
						const t = await ctx.request(cmd, tag, ms);
						try { return JSON.parse(t); } catch (e) { return t; }
					},
					read: async (path) => { const j = await api.cmd("hal/read/value/" + path); return j && "value" in j ? j.value : j; },
					write: (path, value) => api.cmd(`hal/write/value/${path}/${value}`),
					devices: (type) => ctx.devices(type),
					onTag: (tag, fn) => { r.offs.push(ctx.onTag(tag, (j, t) => { if (r.active) fn(j, t); })); },
					onLog: (fn) => { r.offs.push(ctx.onLog((e) => { if (r.active) fn(e); })); },
					ws: (path) => { check(); return openWs(r, path); },
					fs: fsApi,
				};
				const log = (...v) => { if (r.active) print("", v); };
				const sleep = (ms) => new Promise((resolve, reject) => {
					if (!r.active) { reject(new Stopped()); return; }
					const t = setTimeout(() => { r.timers.delete(t); r.sleeps.delete(reject); resolve(); }, ms);
					r.timers.add(t);
					r.sleeps.add(reject);
				});
				const timers = {
					setTimeout: (fn, ms, ...a) => { const t = setTimeout(() => { r.timers.delete(t); if (r.active) fn(...a); }, ms); r.timers.add(t); return t; },
					setInterval: (fn, ms, ...a) => { const t = setInterval(() => { if (r.active) fn(...a); }, ms); r.timers.add(t); return t; },
					clearTimeout: (t) => { clearTimeout(t); r.timers.delete(t); },
					clearInterval: (t) => { clearInterval(t); r.timers.delete(t); },
				};
				let fn;
				try {
					fn = new AsyncFunction("api", "log", "hex", "text", "bytes", "sleep", "setTimeout", "setInterval", "clearTimeout", "clearInterval", code);
				} catch (e) {
					print("sc-err", ["syntax error:", e]);
					stop();
					return;
				}
				print("sc-info", [`▶ ${current || "(not saved)"}`]);
				try {
					await fn(api, log, hex, text, toBytes, sleep, timers.setTimeout, timers.setInterval, timers.clearTimeout, timers.clearInterval);
					if (run === r) {
						// still listening (sockets, intervals, listeners): it keeps running until Stop
						const open = r.sockets.some((s) => s.readyState <= WebSocket.OPEN) || r.timers.size > 0 || r.offs.length > 0;
						if (open) { print("sc-info", ["script body done, its listeners/sockets/timers keep running until Stop"]); }
						else { print("sc-info", ["✔ done"]); stop(); }
					}
				} catch (e) {
					if (e instanceof Stopped) return;
					print("sc-err", ["✖", e]);
					if (e && e.stack) console.error(e);
					if (run === r) stop();
				}
			}

			// ── files ──
			async function refreshList(selectName) {
				let items = [];
				try { items = await fsApi.list(SCRIPTS); } catch (e) { /* no folder yet */ }
				select.innerHTML = "";
				select.append(newEl("option", { value: "", text: "— scripts —" }));
				for (const it of items.filter((x) => !x.dir && x.name.endsWith(".js")).sort((a, b) => a.name.localeCompare(b.name))) {
					select.append(newEl("option", { value: it.name, text: it.name }));
				}
				select.value = selectName || "";
			}
			const unsavedOk = () => !dirty || confirm(`${current || "The new script"} has unsaved changes, discard them?`);
			async function openScript(name) {
				if (!unsavedOk()) { select.value = current || ""; return; }
				try {
					editor.set(await fsApi.read(`${SCRIPTS}/${name}`), "javascript");
					current = name;
					dirty = false;
					setStatus();
				} catch (e) { print("sc-err", [`could not read ${name}:`, e]); }
			}
			async function save(asNew = false) {
				let name = current;
				if (!name || asNew) {
					name = prompt("Script name (.js is added):", current ? current.replace(/\.js$/, "") : "");
					if (!name) return;
					name = name.replace(/[^A-Za-z0-9_.-]/g, "_");
					if (!name.endsWith(".js")) name += ".js";
				}
				try {
					try { await fsCall("POST", "op=mkdir&" + fsPath(SCRIPTS)); } catch (e) { /* exists */ }
					await fsApi.write(`${SCRIPTS}/${name}`, editor.get());
					current = name;
					dirty = false;
					await refreshList(name);
					setStatus();
					print("sc-info", [`saved ${SCRIPTS}/${name}`]);
				} catch (e) { print("sc-err", ["save failed:", e]); }
			}
			function newScript() {
				if (!unsavedOk()) return;
				editor.set(NEW_SCRIPT, "javascript");
				current = null;
				dirty = false;
				select.value = "";
				setStatus();
			}

			function setStatus() {
				if (!status) return;
				nameLabel.textContent = (current || "(not saved)") + (dirty ? " *" : "");
				status.textContent = run ? "● running" : "";
				status.className = "sc-status" + (run ? " on" : "");
			}

			// ── page ──
			async function build(page) {
				select = newEl("select", { title: `the scripts in ${SCRIPTS}`, onchange: () => select.value && openScript(select.value) });
				nameLabel = newEl("span", { cls: "sc-name" });
				status = newEl("span", { cls: "sc-status" });
				const btn = (text, title, onclick, cls = "") => newEl("button", { cls: "cmd-btn " + cls, text, title, onclick });
				const bar = newEl("div", { cls: "sc-bar" },
					select,
					btn("+ new", "a new script", newScript),
					btn("💾 save", "save (Ctrl+S)", () => save(false)),
					btn("save as…", "save under a new name", () => save(true)),
					btn("▶ run", "run (Ctrl+Enter)", runScript, "sc-run"),
					btn("■ stop", "stop: closes its WebSockets, timers and listeners", () => stop("■ stopped")),
					btn("clear", "clear the output", () => { out.innerHTML = ""; }),
					nameLabel, status);
				const host = newEl("div", { cls: "sc-editor" });
				out = newEl("div", { cls: "sc-out" });
				page.append(newEl("div", { cls: "sc-page" }, bar, host, out));

				editor = await CodeEditor.create(host, { onChange: () => { if (!dirty) { dirty = true; setStatus(); } }, onSave: () => save(false) });
				if (editor.ace) {
					// the JSHint worker marks top-level await as an error (the script is the body of an async function);
					// syntax errors are reported by Run instead
					editor.ace.session.setOption("useWorker", false);
					editor.ace.commands.addCommand({ name: "run", bindKey: { win: "Ctrl-Enter", mac: "Command-Enter" }, exec: runScript });
				}
				else host.addEventListener("keydown", (e) => { if (e.ctrlKey && e.key === "Enter") { e.preventDefault(); runScript(); } });
				editor.set(NEW_SCRIPT, "javascript");
				await refreshList();
				setStatus();
				print("sc-info", [`Script: the files are in ${SCRIPTS}, see the top of main.js for what a script gets`]);
			}

			ctx.addTab({
				tooltip: "run JavaScript against the device (commands, WebSockets such as a UART_BRIDGE, files)",
				onShow: (page) => { if (!out) build(page); else if (editor) editor.resize(); },
			});
		},
	});
})();

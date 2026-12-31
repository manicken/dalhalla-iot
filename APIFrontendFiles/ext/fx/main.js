/**
 * FX: write LED effects (.fxs), see them live in the browser and run them on an FX_RP2040 (docs/FX_EFFECTS.md).
 * The compiler (fxc.js) turns the source into FXB, the JS VM (fxvm.js) checks it the way the firmware does and
 * renders the preview with the same bits as the RP2040. Install: the extension zip in the Extensions tab.
 *
 * Files: the sources are /fx/<name>.fxs on LittleFS; "send" writes /fx/<name>.fxb next to it and loads it on the
 * chosen device (hal/write/string/<uid>#fx/...). "Keep in cfg" sets the device's fx field, so it starts with it.
 */
(() => {
	const DIR = '/fx';
	const EXAMPLES = ['rainbow', 'sparkle', 'fire', 'spiral', 'twinkle', 'fireworks', 'colortest', 'rgbtest'];
	const FPS = 50;   // the preview when neither the effect (fps) nor a device gives one
	const TEMPLATE = (name) => `// ${name}: a new effect (the language: docs/FX_EFFECTS.md)
fx ${name}
param speed = 2000 [0..65535]   // hue steps per second
param spread = 600 [0..8000]    // hue step from LED to LED

frame {
    base = beat16(t, speed)
}
pixel {
    r, g, b = hsv16(base + i * spread + c * 65536 / nc, 255, 255)
}
`;
	const q = encodeURIComponent;
	const hex = (v) => '0x' + (v >>> 0).toString(16).toUpperCase().padStart(8, '0');

	DalhalExt.register({
		id: 'fx',
		title: 'FX',
		api: 3, // ctx.fs
		async init(ctx) {
			await ctx.loadScript('fxvm.js');
			await ctx.loadScript('fxc.js');
			ctx.loadCss('style.css');

			let built = false, editor = null, ta = null;
			let fileName = '';            // the current file (without .fxs), '' = not saved yet
			let savedText = '';
			let compiled = null;          // the last good compile result
			let prog = null;              // the preview program (FXVM)
			let progCrc = 0;
			let t0 = 0, lastT = 0, rgb = null, prevRgb = null, frameAcc = 0, lastNow = 0;
			let N = 100, NC = 16, view = '3d';
			let devices = [], devUid = '', devStatus = null, statusTimer = null;
			const paramVals = new Map();  // param name -> value (kept over recompiles)
			// the LED order (colorOrder) of every strand: the byte order the LEDs take, set on the device live (#order,
			// the RP2040 orders the bytes in fx_bitplanes16), "keep in cfg" stores it; the example colortest shows
			// white-red-green-blue-white..., so a wrong order shows at once
			const ORDERS = ['GRB', 'RGB', 'RBG', 'GBR', 'BRG', 'BGR'];
			const STRANDS = 16;           // the RP2040 has 16 outputs
			const els = {};

			// ---- files: the device (/fx) through ctx.fs, the examples of the extension with fetch ----
			async function api(method, url, body) {
				const r = await fetch(url, { method, body, cache: 'no-store' });
				const text = await r.text();
				if (!r.ok) throw new Error(`${r.status} ${text}`);
				return text;
			}
			async function listFiles() {
				try {
					const items = await ctx.fs.list(DIR);
					return items.filter((it) => !it.dir && /\.fxs$/i.test(it.name)).map((it) => it.name.split('/').pop().replace(/\.fxs$/i, '')).sort();
				} catch (e) { return []; }
			}
			async function writeFile(path, data) {
				await ctx.fs.mkdir(DIR);
				await ctx.fs.write(path, data);
			}
			async function refreshFiles(select) {
				const names = await listFiles();
				els.file.replaceChildren(newEl('option', { value: '', text: names.length ? '— file —' : '(no /fx/*.fxs yet)' }),
					...names.map((n) => newEl('option', { value: n, text: n + '.fxs' })));
				els.file.value = select !== undefined ? select : fileName;
			}
			const dirty = () => getText() !== savedText;
			function setTitle() {
				els.name.textContent = (fileName ? `${DIR}/${fileName}.fxs` : 'not saved') + (dirty() ? ' *' : '');
			}
			async function openFile(name) {
				if (dirty() && !confirm('Discard the unsaved changes?')) { els.file.value = fileName; return; }
				try {
					const text = await ctx.fs.read(`${DIR}/${name}.fxs`);
					fileName = name; savedText = text; setText(text); setTitle();
				} catch (e) { ctx.notify(`${name}.fxs: ${e.message}`, 'error'); }
			}
			async function openExample(name) {
				if (dirty() && !confirm('Discard the unsaved changes?')) return;
				try {
					// ctx.fetch: also over Web Serial (read from the device); older GUIs: fetch
					const text = ctx.fetch ? await (async () => { const r = await ctx.fetch(`examples/${name}.fxs`); if (!r.ok) throw new Error(`${r.status} ${await r.text()}`); return r.text(); })()
						: await api('GET', `${ctx.base}examples/${name}.fxs`);
					fileName = ''; savedText = ''; setText(text); setTitle();
					els.file.value = '';
					ctx.notify(`example ${name}: save it to keep it in ${DIR}`, 'info');
				} catch (e) { ctx.notify(`example ${name}: ${e.message}`, 'error'); }
			}
			function newFile() {
				if (dirty() && !confirm('Discard the unsaved changes?')) return;
				const name = prompt('Name of the new effect (A-Z a-z 0-9 _):', 'myeffect');
				if (!name) return;
				if (!/^[A-Za-z0-9_]{1,31}$/.test(name)) { ctx.notify('a name is 1..31 of A-Z a-z 0-9 _', 'error'); return; }
				fileName = ''; savedText = ''; setText(TEMPLATE(name)); setTitle();
				els.file.value = '';
			}
			/** saves the source (and the FXB when it compiles); returns the base name */
			async function save(asNew = false) {
				const r = compileNow();
				let name = fileName;
				if (!name || asNew) {
					name = prompt('Save as (in /fx, without .fxs):', (r.ok && r.info.name) || fileName || 'myeffect');
					if (!name) return null;
					if (!/^[A-Za-z0-9_-]{1,40}$/.test(name)) { ctx.notify('a file name is A-Z a-z 0-9 _ -', 'error'); return null; }
				}
				try {
					const text = getText();
					await writeFile(`${DIR}/${name}.fxs`, text);
					if (r.ok) await writeFile(`${DIR}/${name}.fxb`, r.bytes);
					fileName = name; savedText = text; setTitle();
					await refreshFiles(name);
					ctx.notify(`saved ${DIR}/${name}.fxs` + (r.ok ? ' and .fxb' : ' (it does not compile: no .fxb)'), r.ok ? 'success' : 'warning');
					return name;
				} catch (e) { ctx.notify(`save: ${e.message}`, 'error'); return null; }
			}
			async function removeFile() {
				if (!fileName || !confirm(`Delete ${DIR}/${fileName}.fxs and .fxb?`)) return;
				for (const ext of ['fxs', 'fxb']) await ctx.fs.remove(`${DIR}/${fileName}.${ext}`).catch(() => {});
				fileName = ''; savedText = ''; setTitle();
				await refreshFiles('');
			}

			// ---- editor ----
			const getText = () => (editor ? editor.get() : ta ? ta.value : '');
			function setText(text) {
				if (editor) editor.set(text, 'c_cpp'); else ta.value = text;
				onEdit();
			}
			let editTimer = null;
			function onEdit() {
				setTitle();
				clearTimeout(editTimer);
				editTimer = setTimeout(compileNow, 250);
			}
			function gotoLine(line, col) {
				if (editor && editor.ace) { editor.ace.gotoLine(line, col - 1, true); editor.focus(); }
				else if (ta) {
					const lines = ta.value.split('\n');
					let pos = 0;
					for (let k = 0; k < line - 1 && k < lines.length; k++) pos += lines[k].length + 1;
					ta.focus(); ta.setSelectionRange(pos + col - 1, pos + col - 1);
				}
			}

			// ---- compile + preview ----
			function compileNow() {
				const r = FXC.compile(getText());
				const ann = [];
				if (!r.ok) {
					const e = r.errors[0];
					els.msg.className = 'fx-msg err';
					els.msg.replaceChildren(newEl('a', { href: '#', text: `line ${e.line}:${e.col}`, onclick: (ev) => { ev.preventDefault(); gotoLine(e.line, e.col); } }), ` ${e.msg}`);
					ann.push({ row: e.line - 1, column: e.col - 1, text: e.msg, type: 'error' });
				} else {
					const L = FXVM.load(r.bytes, N, NC);   // the checks of the firmware, with the RP2040 memory limit
					const i = r.info;
					if (!L.ok) {
						els.msg.className = 'fx-msg err';
						els.msg.textContent = L.err === 5 && L.allocSize
							? `too large for the RP2040: ${L.allocSize} bytes of ${L.maxAlloc} (arrays per LED take N × NC entries)`
							: `the firmware would reject it: ${L.msg}`;
					} else {
						// the RP2040 at 125 MHz takes about 0.35 µs per step and LED (measured: rainbow, sparkle); the run
						// guard stops an effect that takes more than half the frame time (FX_VM_SPEC.md 5.7)
						const fps = previewFps();
						const est = (i.pixelInstr * N * NC * 0.35 + i.frameInstr) / 1000, limit = 500 / fps;
						const slow = est > limit * 0.9;
						els.msg.className = 'fx-msg ' + (slow ? 'warn' : 'ok');
						els.msg.textContent = `${i.name}: ${i.size} B, ${i.pixelInstr} steps per LED, ${i.frameInstr} per frame, `
							+ `${L.prog.allocSize} B RAM; ≈ ${est.toFixed(1)} ms per frame on the RP2040 (limit ${limit.toFixed(0)} ms at ${fps} fps${i.fps ? ' of the effect' : ''})`
							+ (slow ? ` — too slow: a lower fps (fps in the effect), or fewer steps` : '')
							+ (r.warnings.length ? ` — ${r.warnings.join('; ')}` : '');
						compiled = r;
						if (r.info.crc !== progCrc) startProgram(L.prog, r);
					}
				}
				if (editor && editor.ace) editor.ace.session.setAnnotations(ann);
				return r;
			}
			function startProgram(p, r) {
				prog = p; progCrc = r.info.crc;
				t0 = performance.now(); lastT = 0;
				const nb = N * NC * 3;
				rgb = new Uint8Array(nb); prevRgb = new Uint8Array(nb);
				// params: keep the values of the same names
				const keep = new Map(paramVals);
				paramVals.clear();
				r.info.params.forEach((d, k) => {
					const v = keep.has(d.name) ? Math.max(d.min, Math.min(d.max, keep.get(d.name))) : d.def;
					paramVals.set(d.name, v);
					FXVM.paramSet(prog, k, v);
				});
				buildParams(r.info.params);
			}
			function restart() {   // N or NC changed: the arrays depend on them
				progCrc = 0;
				compileNow();
			}

			function buildParams(defs) {
				els.params.replaceChildren();
				if (!defs.length) { els.params.append(newEl('div', { cls: 'fx-note', text: 'no params' })); return; }
				defs.forEach((d, k) => {
					const num = newEl('input', { type: 'number', min: d.min, max: d.max, value: paramVals.get(d.name), cls: 'fx-pnum' });
					const range = newEl('input', { type: 'range', min: d.min, max: d.max, value: paramVals.get(d.name), cls: 'fx-prange' });
					const set = (v, from) => {
						v = Math.max(d.min, Math.min(d.max, Math.round(Number(v) || 0)));
						paramVals.set(d.name, v);
						if (prog) FXVM.paramSet(prog, k, v);
						if (from !== num) num.value = v;
						if (from !== range) range.value = v;
						sendParam(d.name, v);
					};
					range.addEventListener('input', () => set(range.value, range));
					num.addEventListener('change', () => set(num.value, num));
					els.params.append(newEl('div', { cls: 'fx-prow' },
						newEl('span', { cls: 'fx-pname', text: d.name, title: `${d.min}..${d.max}, default ${d.def}` }), range, num,
						newEl('button', { cls: 'fx-btn small', text: '↺', title: `default ${d.def}`, onclick: () => set(d.def) })));
				});
			}

			/** the fps of the effect when it has one (it is set on the device when it is loaded), else the device's */
			function previewFps() {
				return (compiled && compiled.info.fps) || (devStatus && devStatus.fps) || FPS;
			}
			function frame(now) {
				requestAnimationFrame(frame);
				if (!els.canvas || !els.canvas.isConnected || els.page.offsetParent === null) { lastNow = now; return; }
				frameAcc += Math.min(200, now - (lastNow || now));
				lastNow = now;
				const period = 1000 / previewFps();
				if (!prog || frameAcc < period) return;
				frameAcc %= period;
				const T = Math.floor(now - t0);
				const tStart = performance.now();
				[rgb, prevRgb] = [prevRgb, rgb];
				FXVM.render(prog, N, NC, T, lastT ? T - lastT : 0, prevRgb, rgb);
				lastT = T;
				els.perf.textContent = `${(performance.now() - tStart).toFixed(1)} ms in the browser`;
				draw();
			}

			function draw() {
				const cv = els.canvas, g = cv.getContext('2d');
				const w = cv.clientWidth, h = cv.clientHeight, dpr = window.devicePixelRatio || 1;
				if (cv.width !== Math.round(w * dpr) || cv.height !== Math.round(h * dpr)) { cv.width = Math.round(w * dpr); cv.height = Math.round(h * dpr); }
				g.setTransform(dpr, 0, 0, dpr, 0, 0);
				g.fillStyle = '#000'; g.fillRect(0, 0, w, h);
				const col = (c, i) => { const o = (c * N + i) * 3; return `rgb(${rgb[o]},${rgb[o + 1]},${rgb[o + 2]})`; };
				cv.style.touchAction = view === '3d' ? 'none' : '';
				if (view === '3d') { draw3d(g, w, h); return; }
				if (view === 'tree') {   // seen from above: the pole in the middle, every strand a spoke, i outwards
					const cx = w / 2, cy = h / 2, R = Math.min(w, h) / 2 - 6, r0 = R * 0.06;
					const dot = Math.max(1.5, Math.min(R / N * 0.5, (2 * Math.PI * R / NC) * 0.3));
					for (let c = 0; c < NC; c++) {
						const a = (c / NC) * 2 * Math.PI - Math.PI / 2;
						const ca = Math.cos(a), sa = Math.sin(a);
						for (let i = 0; i < N; i++) {
							const rr = r0 + (R - r0) * (i / Math.max(1, N - 1));
							g.fillStyle = col(c, i);
							g.beginPath(); g.arc(cx + ca * rr, cy + sa * rr, dot, 0, 2 * Math.PI); g.fill();
						}
					}
				} else {   // the strands side by side, i downwards (as they hang)
					const cw = w / NC, ch = h / N, d = Math.max(1, Math.min(cw, ch) * 0.8);
					for (let c = 0; c < NC; c++) for (let i = 0; i < N; i++) {
						g.fillStyle = col(c, i);
						g.fillRect(c * cw + (cw - d) / 2, i * ch + (ch - d) / 2, d, Math.max(1, ch * 0.8));
					}
				}
			}

			// ---- 3D view: the flagpole tree, every strand from the pole top (i = 0) straight down to the ground ----
			const cam = { yaw: 0, pitch: 0.25, zoom: 1, drag: null, lastMove: 0 };
			// the shape, kept in the browser: width = radius at the ground, top = radius at the pole top (% of the height),
			// spacing = cm between LEDs (0 = spread over the whole strand), height = the pole in m (used with spacing)
			const tree = Object.assign({ width: 42, top: 2, spacing: 0, height: 6, rotate: false },
				(() => { try { return JSON.parse(localStorage.getItem('fx.tree3d')) || {}; } catch (e) { return {}; } })());
			const saveTree = () => { try { localStorage.setItem('fx.tree3d', JSON.stringify(tree)); } catch (e) { /* private mode */ } };
			function draw3d(g, w, h) {
				const TREE_H = 1, TREE_R = tree.width / 100, TOP_R = tree.top / 100;
				if (tree.rotate && !cam.drag && performance.now() - cam.lastMove > 3000) cam.yaw += 0.004;
				const cy0 = Math.cos(cam.yaw), sy0 = Math.sin(cam.yaw), cp = Math.cos(cam.pitch), sp = Math.sin(cam.pitch);
				const D = 2.6, scale = Math.min(w, h * 0.85) * 0.95 * cam.zoom, cx = w / 2, cy = h / 2;
				// world: y up, the tree from y = -H/2 (ground) to +H/2 (top)
				const proj = (x, y, z) => {
					const x1 = x * cy0 - z * sy0, z1 = x * sy0 + z * cy0;
					const y2 = y * cp - z1 * sp, z2 = y * sp + z1 * cp;
					const f = D / (D + z2);
					return [cx + x1 * f * scale, cy - y2 * f * scale, f];
				};
				g.globalCompositeOperation = 'source-over';
				// the pole and the ground circle
				const [px0, py0] = proj(0, -TREE_H / 2, 0), [px1, py1] = proj(0, TREE_H / 2 + 0.03, 0);
				g.strokeStyle = '#333'; g.lineWidth = 2;
				g.beginPath(); g.moveTo(px0, py0); g.lineTo(px1, py1); g.stroke();
				g.strokeStyle = '#1a1a1a'; g.lineWidth = 1; g.beginPath();
				for (let k = 0; k <= 48; k++) {
					const a = (k / 48) * 2 * Math.PI, [x, y] = proj(Math.cos(a) * TREE_R * 1.05, -TREE_H / 2, Math.sin(a) * TREE_R * 1.05);
					if (k) g.lineTo(x, y); else g.moveTo(x, y);
				}
				g.stroke();
				// the LEDs, added up like light (no depth sort needed)
				g.globalCompositeOperation = 'lighter';
				// LED spacing: the strand is (N-1) * spacing long, the slope is slant * height (both in the height unit)
				const slant = Math.hypot(1, TREE_R - TOP_R);
				const step = (tree.spacing > 0 && tree.height > 0) ? (tree.spacing / 100) / (tree.height * slant) : 1 / Math.max(1, N - 1);
				const base = Math.max(0.8, Math.min(scale * 0.006, (2 * Math.PI * TREE_R * scale / NC) * 0.12, scale * step * 0.35));
				for (let c = 0; c < NC; c++) {
					const a = (c / NC) * 2 * Math.PI;
					const ca = Math.cos(a), sa = Math.sin(a);
					for (let i = 0; i < N; i++) {
						// s = 0..1 from the top to the ground; a strand longer than the slope goes on along the ground
						const s = i * step, sc = Math.min(1, s), r = TOP_R + (TREE_R - TOP_R) * sc + (s - sc) * slant;
						const [x, y, f] = proj(ca * r, TREE_H / 2 - TREE_H * sc, sa * r);
						const o = (c * N + i) * 3, R = rgb[o], G = rgb[o + 1], B = rgb[o + 2];
						const d = base * f;
						if (R + G + B < 24) {   // off: a faint dot, so the shape of the tree shows
							g.fillStyle = '#151515'; g.fillRect(x - d * 0.5, y - d * 0.5, d, d);
							continue;
						}
						g.fillStyle = `rgba(${R},${G},${B},0.22)`;   // glow
						g.beginPath(); g.arc(x, y, d * 2.6, 0, 2 * Math.PI); g.fill();
						g.fillStyle = `rgb(${R},${G},${B})`;
						g.beginPath(); g.arc(x, y, d, 0, 2 * Math.PI); g.fill();
					}
				}
				g.globalCompositeOperation = 'source-over';
			}
			function hook3d(cv) {
				cv.addEventListener('pointerdown', (e) => {
					if (view !== '3d') return;
					cam.drag = { x: e.clientX, y: e.clientY };
					cv.setPointerCapture(e.pointerId);
				});
				cv.addEventListener('pointermove', (e) => {
					if (!cam.drag) return;
					cam.yaw -= (e.clientX - cam.drag.x) * 0.01;
					cam.pitch = Math.max(-0.6, Math.min(1.45, cam.pitch + (e.clientY - cam.drag.y) * 0.01));
					cam.drag = { x: e.clientX, y: e.clientY };
					cam.lastMove = performance.now();
				});
				const end = () => { cam.drag = null; cam.lastMove = performance.now(); };
				cv.addEventListener('pointerup', end);
				cv.addEventListener('pointercancel', end);
				cv.addEventListener('wheel', (e) => {
					if (view !== '3d') return;
					e.preventDefault();
					cam.zoom = Math.max(0.4, Math.min(4, cam.zoom * (e.deltaY < 0 ? 1.1 : 1 / 1.1)));
				}, { passive: false });
				cv.addEventListener('dblclick', () => {   // back to the start view
					if (view !== '3d') return;
					cam.yaw = 0; cam.pitch = 0.25; cam.zoom = 1;
				});
			}

			// ---- device ----
			async function refreshDevices() {
				try { devices = (await ctx.devices('FX_RP2040')) || []; } catch (e) { devices = []; }
				els.dev.replaceChildren(newEl('option', { value: '', text: devices.length ? '— preview only —' : '(no FX_RP2040 device)' }),
					...devices.map((d) => newEl('option', { value: d.uid, text: d.uid })));
				if (!devUid && devices.length === 1) devUid = devices[0].uid;
				els.dev.value = devUid;
				onDevice();
			}
			function onDevice() {
				devUid = els.dev.value;
				devStatus = null;
				clearInterval(statusTimer);
				els.devInfo.textContent = devUid ? 'reading…' : 'Choose a device to run the effect on the LEDs.';
				for (const b of [els.send, els.def, els.keep]) b.disabled = !devUid;
				if (devUid) { readStatus(true); statusTimer = setInterval(() => { if (els.page.offsetParent !== null) readStatus(false); }, 3000); }
			}
			async function readStatus(adopt) {
				if (!devUid) return;
				try {
					const st = JSON.parse(await ctx.request(`hal/read/string/${devUid}`, 'hal/read/string', 5000));
					devStatus = st;
					showStatus(adopt);
				} catch (e) { els.devInfo.textContent = `${devUid}: ${e.message}`; }
			}
			// another op table on the RP2040: #ops streams it (asynchronous answer, block fx/ops), the difference is shown
			const opsDiff = { key: '', text: '' };
			async function readOpsDiff(uid, hash) {
				opsDiff.key = uid + hash;
				opsDiff.text = 'reading the op table of the RP2040 …';
				try {
					const t = JSON.parse(await ctx.request(`hal/read/string/${uid}#ops`, 'fx/ops', 15000));
					if (t.error) throw new Error(t.error);
					const dev = new Map(t.ops.map((o) => [o.index, o]));
					const lacks = [], differs = [], unknown = [];
					for (const o of FXVM.OPS) {
						if (!o) continue;
						const d = dev.get(o.index);
						if (!d) lacks.push(o.name);
						else if (d.name !== o.name || d.sig !== o.sig || d.fp !== o.fp) differs.push(`${o.name} (${d.name} ${d.sig})`);
					}
					for (const d of t.ops) if (!FXVM.OPS[d.index]) unknown.push(d.name);
					const p = [];
					if (lacks.length) p.push(`the RP2040 lacks ${lacks.join(', ')}`);
					if (differs.length) p.push(`differ: ${differs.join(', ')}`);
					if (unknown.length) p.push(`new on the RP2040 (unknown here): ${unknown.join(', ')}`);
					opsDiff.text = p.length ? p.join('; ') : 'the same ops, but the hash differs';
				} catch (e) { opsDiff.text = `the op table could not be read: ${e.message}`; }
				if (devUid === uid) showStatus(false);
			}
			function showStatus(adopt) {
				const st = devStatus;
				if (!st) return;
				const parts = [];
				if (!st.link) parts.push(newEl('div', { cls: 'fx-warn', text: 'the link to the RP2040 is down' }));
				const fx = st.fx || {};
				const running = st.effectLoaded ? `${fx.name || '?'} (${fx.path || 'not from a file'})` : 'the built-in rainbow';
				parts.push(newEl('div', { text: `runs: ${running}` }));
				if (fx.state && fx.state !== 'loaded' && fx.state !== 'none') parts.push(newEl('div', { text: `transfer: ${fx.state}` + (fx.size ? ` ${fx.sent || 0}/${fx.size}` : '') }));
				if (fx.error) parts.push(newEl('div', { cls: 'fx-warn', text: fx.error }));
				parts.push(newEl('div', { cls: 'fx-note', text: `${st.channels || '?'} × ${st.ledsPerChannel || '?'} LEDs${st.skip ? ` (${st.skip} skipped, the effect gets ${st.leds})` : ''}${st.reverse ? ', reversed' : ''}, ${st.realFps || 0} fps, ${st.frameUsAvg || 0} µs per frame` }));
				// the output of the RP2040: frames where the PIO ran out of data mid-frame (LEDs may latch there: a glitch)
				if (st.pioStalls !== undefined) parts.push(newEl('div', { cls: st.pioStalls ? 'fx-warn' : 'fx-note', text: `output: ${st.pioStalls} PIO stalls in ${st.framesOut} frames${st.pioStalls ? ' (the output stopped mid-frame: glitches from the RP2040)' : ''}` }));
				if (st.opHash && st.opHash !== hex(FXVM.opHash())) {
					parts.push(newEl('div', { cls: 'fx-warn', text: `the op table of the RP2040 (${st.opHash}) is not the one of this compiler (${hex(FXVM.opHash())}): update the extension or the RP2040 firmware` }));
					if (opsDiff.key !== devUid + st.opHash) readOpsDiff(devUid, st.opHash);
					parts.push(newEl('div', { cls: 'fx-note', text: opsDiff.text }));
				}
				const asked = orderList(), applied = orderList(true);
				if (st.link && st.applied && st.applied.set && st.timing && st.applied.timing !== st.timing) parts.push(newEl('div', { cls: 'fx-warn', text: `timing: the RP2040 uses ${st.applied.timing}, not ${st.timing} (RP2040 firmware without APA106 timing?)` }));
				if (st.link && st.applied && st.applied.set && applied !== asked) parts.push(newEl('div', { cls: 'fx-warn', text: `LED order: the RP2040 uses ${applied}, not ${asked} (RP2040 firmware without colour orders?)` }));
				els.devInfo.replaceChildren(...parts);
				buildOrders();
				// the preview uses the size of the device: the LEDs the effect gets (leds = per strand minus skip)
				const devN = st.leds || st.ledsPerChannel;
				if (st.channels && devN && (st.channels !== NC || devN !== N)) {
					NC = st.channels; N = devN; els.nc.value = NC; els.n.value = N; restart();
				}
				// the device runs this effect: take its param values
				if (adopt && compiled && st.effectLoaded && fx.name === compiled.info.name && Array.isArray(st.params)) {
					for (const p of st.params) if (paramVals.has(p.name)) paramVals.set(p.name, p.value);
					progCrc = 0; compileNow();
				}
			}
			const runsThis = () => devStatus && devStatus.effectLoaded && compiled && devStatus.fx && devStatus.fx.name === compiled.info.name;
			let paramTimers = {};
			function sendParam(name, v) {
				if (!devUid || !els.live.checked || !runsThis()) return;
				clearTimeout(paramTimers[name]);
				paramTimers[name] = setTimeout(() => ctx.request(`hal/write/string/${devUid}#param/${name}/${v}`, 'hal/write/string', 5000).catch(() => {}), 120);
			}
			async function send() {
				const r = compileNow();
				if (!r.ok || !compiled || compiled !== r) { ctx.notify('fix the errors first', 'error'); return; }
				const name = await save(false);
				if (!name) return;
				const path = `${DIR}/${name}.fxb`;
				try {
					const a = JSON.parse(await ctx.request(`hal/write/string/${devUid}#fx${path}`, 'hal/write/string', 8000));
					if (a.error) throw new Error(a.error + (a.info ? ': ' + a.info : ''));
					ctx.notify(`${devUid}: sending ${path} (${r.info.size} B)`, 'info');
				} catch (e) { ctx.notify(`${devUid}: ${e.message}`, 'error'); return; }
				// wait for the RP2040: loaded or rejected
				for (let k = 0; k < 20; k++) {
					await new Promise((res) => setTimeout(res, 500));
					await readStatus(false);
					const fx = (devStatus && devStatus.fx) || {};
					if (fx.state === 'loaded' && fx.path === path) {
						ctx.notify(`${devUid} runs ${r.info.name}`, 'success');
						for (const [n, v] of paramVals) { const d = r.info.params.find((x) => x.name === n); if (d && v !== d.def) await ctx.request(`hal/write/string/${devUid}#param/${n}/${v}`, 'hal/write/string', 5000).catch(() => {}); }
						return;
					}
					if (fx.state === 'failed') { ctx.notify(`${devUid}: ${fx.error}`, 'error'); return; }
				}
				ctx.notify(`${devUid}: no answer yet, see the status`, 'warning');
			}
			async function builtIn() {
				try { await ctx.request(`hal/exec/${devUid}#fxdefault`, 'hal/exec', 5000); ctx.notify(`${devUid}: the built-in effect`, 'info'); } catch (e) { ctx.notify(e.message, 'error'); }
				readStatus(false);
			}
			async function keepInCfg() {
				if (!ctx.config) { ctx.notify('needs a newer GUI (extension API 2)', 'error'); return; }
				if (!fileName) { ctx.notify('save the effect first', 'error'); return; }
				const path = `${DIR}/${fileName}.fxb`;
				try {
					const cfg = await ctx.config.read();
					const item = findUid(cfg, devUid);
					if (!item) { ctx.notify(`${devUid} is not in /hal/cfg.json`, 'error'); return; }
					if (!confirm(`Set "fx": "${path}" for ${devUid} in /hal/cfg.json? The device then starts with this effect.`)) return;
					item.fx = path;
					const r = await ctx.config.apply(cfg);
					ctx.notify(r.ok ? `${devUid} starts with ${path} now` : `cfg not saved: ${(r.log || []).slice(-1)[0] || 'see the log'}`, r.ok ? 'success' : 'error');
				} catch (e) { ctx.notify(`cfg: ${e.message}`, 'error'); }
			}
			/** the LED order of strand c on the device: asked (the cfg or #order), or applied (what the RP2040 confirmed) */
			function orderOf(c, applied) {
				const st = devStatus, src = applied ? st && st.applied : st;
				const names = (src && Array.isArray(src.colorOrder) && src.colorOrder) || [];
				return ORDERS.includes(names[c]) ? names[c] : 'GRB';
			}
			/** the orders as colorOrder text: one name when all are the same, else a list without the GRB at the end */
			function orderText(list) {
				if (list.every((o) => o === list[0])) return list[0];
				const a = list.slice();
				while (a.length > 1 && a[a.length - 1] === 'GRB') a.pop();
				return a.join(',');
			}
			const orderList = (applied) => orderText(Array.from({ length: STRANDS }, (_, c) => orderOf(c, applied)));
			let orderKey = null;
			function buildOrders() {
				if (!els.orderEach) return;
				const on = !!(devUid && devStatus);
				const list = Array.from({ length: STRANDS }, (_, c) => orderOf(c));
				const timing = (devStatus && devStatus.timing) || 'ws2812';
				const key = devUid + '|' + on + '|' + list.join(',') + '|' + timing;
				if (key === orderKey) return;   // not rebuilt at every status read: an open select stays open
				orderKey = key;
				const opts = () => ORDERS.map((n) => newEl('option', { value: n, text: n }));
				const same = list.every((o) => o === list[0]);
				els.orderAll.replaceChildren(...opts(), newEl('option', { value: '', text: 'mixed', disabled: true }));
				els.orderAll.value = same ? list[0] : '';
				els.orderAll.disabled = els.orderKeep.disabled = els.timing.disabled = !on;
				els.timing.value = timing;
				els.orderEach.replaceChildren(...list.map((o, c) => {
					const sel = newEl('select', { title: `strand ${c}`, onchange: () => { const l = list.slice(); l[c] = sel.value; setOrders(l); } }, ...opts());
					sel.value = o;
					sel.disabled = !on;
					return newEl('label', {}, `${c} `, sel);
				}));
			}
			async function setOrders(list) {
				const text = orderText(list);
				try {
					const a = JSON.parse(await ctx.request(`hal/write/string/${devUid}#order/${text}`, 'hal/write/string', 5000));
					if (a.error) throw new Error(a.error);
				} catch (e) { ctx.notify(`${devUid}: LED order: ${e.message}`, 'error'); }
				await settled();
			}
			/** the status after SETTINGS went to the RP2040 and it answered (the device sends it from its loop) */
			async function settled() {
				await new Promise((res) => setTimeout(res, 400));
				await readStatus(false);
			}
			async function setTiming(t) {
				try {
					const a = JSON.parse(await ctx.request(`hal/write/string/${devUid}#timing/${t}`, 'hal/write/string', 5000));
					if (a.error) throw new Error(a.error);
				} catch (e) { ctx.notify(`${devUid}: timing: ${e.message}`, 'error'); }
				await settled();
			}
			async function keepOrderInCfg() {
				if (!ctx.config) { ctx.notify('needs a newer GUI (extension API 2)', 'error'); return; }
				const text = orderList(), timing = (devStatus && devStatus.timing) || 'ws2812';
				try {
					const cfg = await ctx.config.read();
					const item = findUid(cfg, devUid);
					if (!item) { ctx.notify(`${devUid} is not in /hal/cfg.json`, 'error'); return; }
					if (!confirm(`Set "colorOrder": "${text}" and "timing": "${timing}" for ${devUid} in /hal/cfg.json? The device then starts with them.`)) return;
					if (text === 'GRB') delete item.colorOrder; else item.colorOrder = text;
					if (timing === 'ws2812') delete item.timing; else item.timing = timing;
					const r = await ctx.config.apply(cfg);
					ctx.notify(r.ok ? `${devUid}: colorOrder ${text}, timing ${timing} kept in the cfg` : `cfg not saved: ${(r.log || []).slice(-1)[0] || 'see the log'}`, r.ok ? 'success' : 'error');
				} catch (e) { ctx.notify(`cfg: ${e.message}`, 'error'); }
			}
			function findUid(list, uid) {
				for (const it of list || []) {
					if (it && it.uid === uid) return it;
					const sub = it && Array.isArray(it.items) ? findUid(it.items, uid) : null;
					if (sub) return sub;
				}
				return null;
			}

			// ---- the page ----
			async function build(page) {
				built = true;
				els.page = page;
				page.classList.add('fx-page');
				const btn = (text, onclick, title) => newEl('button', { cls: 'fx-btn', text, onclick, title });
				els.file = newEl('select', { onchange: () => { if (els.file.value) openFile(els.file.value); } });
				const ex = newEl('select', { onchange: () => { if (ex.value) openExample(ex.value); ex.value = ''; } },
					newEl('option', { value: '', text: 'examples…' }), ...EXAMPLES.map((n) => newEl('option', { value: n, text: n })));
				els.name = newEl('span', { cls: 'fx-name' });
				const bar = newEl('div', { cls: 'fx-bar' }, els.file, ex, btn('new', newFile), btn('save', () => save(false), 'Ctrl+S'),
					btn('save as', () => save(true)), btn('delete', removeFile), els.name);
				const host = newEl('div', { cls: 'fx-editor' });
				els.msg = newEl('div', { cls: 'fx-msg' });

				els.canvas = newEl('canvas', { cls: 'fx-canvas' });
				els.perf = newEl('span', { cls: 'fx-note' });
				els.n = newEl('input', { type: 'number', min: 1, max: 1000, value: N, cls: 'fx-small', title: 'LEDs per strand (N)' });
				els.nc = newEl('input', { type: 'number', min: 1, max: 64, value: NC, cls: 'fx-small', title: 'strands (NC)' });
				const size = () => { N = Math.max(1, Math.min(1000, +els.n.value || 1)); NC = Math.max(1, Math.min(64, +els.nc.value || 1)); restart(); };
				els.n.addEventListener('change', size); els.nc.addEventListener('change', size);
				hook3d(els.canvas);
				// the 3D settings, shown with the 3D view
				const num3d = (key, min, max, title) => {
					const el = newEl('input', { type: 'number', min, max, value: tree[key], cls: 'fx-small', title });
					el.addEventListener('change', () => { tree[key] = Math.max(min, Math.min(max, Math.round(+el.value || 0))); el.value = tree[key]; saveTree(); });
					return el;
				};
				const rot = newEl('input', { type: 'checkbox', checked: tree.rotate });
				rot.addEventListener('change', () => { tree.rotate = rot.checked; saveTree(); });
				const bar3d = newEl('div', { cls: 'fx-bar fx-note' },
					newEl('span', { text: 'width' }), num3d('width', 5, 150, 'radius at the ground, % of the height'), newEl('span', { text: '%' }),
					newEl('span', { text: 'top' }), num3d('top', 0, 100, 'radius at the pole top, % of the height'), newEl('span', { text: '%' }),
					newEl('span', { text: 'spacing' }), num3d('spacing', 0, 100, 'cm between the LEDs, 0 = spread over the whole strand'), newEl('span', { text: 'cm' }),
					newEl('span', { text: 'height' }), num3d('height', 1, 50, 'pole height in m (used with spacing)'), newEl('span', { text: 'm' }),
					newEl('label', {}, rot, ' rotate'),
					newEl('span', { text: 'drag = turn, wheel = zoom, double click = start view' }));
				const showBar3d = () => { bar3d.style.display = view === '3d' ? '' : 'none'; };
				const viewSel = newEl('select', { onchange: () => { view = viewSel.value; showBar3d(); } },
					newEl('option', { value: '3d', text: 'tree 3D' }),
					newEl('option', { value: 'tree', text: 'tree from above' }), newEl('option', { value: 'strands', text: 'strands side by side' }));
				const prevBar = newEl('div', { cls: 'fx-bar' }, viewSel, els.nc, newEl('span', { text: '×' }), els.n,
					btn('⟲ restart', () => restart(), 'T from 0, state cleared'), els.perf);
				els.params = newEl('div', { cls: 'fx-params' });
				els.orderAll = newEl('select', { onchange: () => { if (els.orderAll.value) setOrders(Array(STRANDS).fill(els.orderAll.value)); } });
				els.orderEach = newEl('div', { cls: 'fx-ledtypes' });
				els.orderKeep = btn('keep in cfg', keepOrderInCfg, 'store the LED order and the timing (colorOrder, timing) of the device in /hal/cfg.json');
				els.timing = newEl('select', { title: 'the bit timing of all 16 strands (one PIO program on the RP2040)', onchange: () => setTiming(els.timing.value) },
					newEl('option', { value: 'ws2812', text: 'WS2812 (800 kHz)' }), newEl('option', { value: 'apa106', text: 'APA106 / PT9823' }));
				const orderBox = newEl('details', { cls: 'fx-note' }, newEl('summary', { text: 'LED type (timing, colour byte order)' }),
					newEl('div', { cls: 'fx-bar' }, newEl('span', { text: 'timing' }), els.timing, newEl('span', { text: 'order, all strands' }), els.orderAll, els.orderKeep,
						newEl('a', { href: '#', text: 'colortest', title: 'the example colortest: white, red, green, blue, white …', onclick: (e) => { e.preventDefault(); openExample('colortest'); } })),
					newEl('div', { text: 'Set on the device at once (until a reload). The timing is for all strands: APA106 / PT9823 (5/8 mm LEDs) need longer 1-bits than WS2812, with the wrong one they flicker and show wrong colours. With colortest every LED shows white → red → green → blue → white; another sequence = another order. GRB = WS2812.' }),
					els.orderEach);

				els.dev = newEl('select', { onchange: onDevice });
				els.live = newEl('input', { type: 'checkbox', checked: true });
				els.send = btn('▶ send to device', send, 'save, then load it on the RP2040');
				els.def = btn('built-in', builtIn, 'back to the built-in rainbow');
				els.keep = btn('keep in cfg', keepInCfg, 'the device starts with this effect');
				els.devInfo = newEl('div', { cls: 'fx-devinfo' });
				const devBox = newEl('div', { cls: 'fx-box' }, newEl('h3', { text: 'Device' }),
					newEl('div', { cls: 'fx-bar' }, els.dev, btn('↻', refreshDevices, 'read the devices again')),
					newEl('div', { cls: 'fx-bar' }, els.send, els.def, els.keep),
					newEl('label', { cls: 'fx-note' }, els.live, ' params change on the device too (when it runs this effect)'),
					els.devInfo, orderBox);

				page.append(newEl('div', { cls: 'fx-wrap' },
					newEl('div', { cls: 'fx-left' }, bar, host, els.msg),
					newEl('div', { cls: 'fx-right' }, newEl('div', { cls: 'fx-box' }, prevBar, bar3d, els.canvas),
						newEl('div', { cls: 'fx-box' }, newEl('h3', { text: 'Params' }), els.params), devBox)));

				if (typeof CodeEditor !== 'undefined') {
					try { editor = await CodeEditor.create(host, { onChange: onEdit, onSave: () => save(false) }); } catch (e) { editor = null; }
				}
				if (!editor) {
					ta = newEl('textarea', { cls: 'fx-ta', spellcheck: 'false' });
					ta.addEventListener('input', onEdit);
					ta.addEventListener('keydown', (e) => {
						if (e.key === 's' && (e.ctrlKey || e.metaKey)) { e.preventDefault(); save(false); }
						if (e.key === 'Tab') { e.preventDefault(); ta.setRangeText('    ', ta.selectionStart, ta.selectionEnd, 'end'); onEdit(); }
					});
					host.append(ta);
				}
				await refreshFiles('');
				const files = await listFiles();
				if (files.length) await openFile(files[0]);
				else await openExample('rainbow');
				refreshDevices();
				requestAnimationFrame(frame);
			}

			ctx.addTab({
				tooltip: 'LED effects: write, preview, run on an FX_RP2040',
				onShow: (page) => { if (!built) build(page); else if (editor) editor.resize(); },
			});
			ctx.onConnect(() => { if (built) refreshDevices(); });
		},
	});
})();

/**
 * Scheduler: a simple editor for the SCHEDULER devices (docs/SCHEDULER.md), a list of schedules with an on/off
 * switch, and an edit sheet with the time, the days and what to do. Made for the phone as well as the desktop.
 * Install: the files of this folder to LittleFS /api/ext/scheduler/ (see docs/EXTENSIONS.md).
 *
 * The schedules are the items of a SCHEDULER root in /hal/cfg.json. Changes are kept here until Apply, which
 * sends the whole cfg the same way as the Config tab (checked and loaded by the firmware, saved only when that
 * worked). When the cfg has no SCHEDULER root, the first saved schedule creates one.
 *
 * Kinds (the fields decide the kind, docs/SCHEDULER.md):
 *   timer    everysec | everymin | everyhour          from the start of the device
 *   daily    h m s                                     every day (all days chosen)
 *   weekly   dow h m s                                 some days of the week
 *   monthly  D h m s                                   a day of every month
 *   yearly   M D h m s                                 a day of every year
 *   explicit Y M D h m s                               once, on a date
 */
(() => {
	const ROOT_TYPE = 'SCHEDULER';
	const DOW = ['sun', 'mon', 'tue', 'wed', 'thu', 'fri', 'sat']; // the firmware order (bit 0 = sunday)
	const WEEK = [1, 2, 3, 4, 5, 6, 0];                             // shown from monday
	const DAY_LONG = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'];
	const DAY_SHORT = ['S', 'M', 'T', 'W', 'T', 'F', 'S'];
	const MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
	const KIND_FIELDS = ['everysec', 'everymin', 'everyhour', 'h', 'm', 's', 'dow', 'D', 'M', 'Y'];
	const UNITS = [{ f: 'everysec', t: 'seconds', s: 1 }, { f: 'everymin', t: 'minutes', s: 60 }, { f: 'everyhour', t: 'hours', s: 3600 }];
	const LIVE_MS = 30000;
	const UID_MAX = 8; // the firmware limit of a uid

	const pad = (n) => String(n).padStart(2, '0');
	const has = (o, k) => o && Object.prototype.hasOwnProperty.call(o, k);
	const isObj = (v) => v && typeof v === 'object' && !Array.isArray(v);

	/** the kind of an item, from its fields (as the ModeSelector of the firmware) */
	function kindOf(it) {
		if (UNITS.some((u) => has(it, u.f))) return 'timer';
		if (has(it, 'Y')) return 'explicit';
		if (has(it, 'M')) return 'yearly';
		if (has(it, 'D')) return 'monthly';
		if (has(it, 'dow')) return 'weekly';
		return 'daily';
	}

	/** dow (a text or a list) -> Set of day numbers, 0 = sunday */
	function daysOf(it) {
		const list = typeof it.dow === 'string' ? [it.dow] : Array.isArray(it.dow) ? it.dow : [];
		return new Set(list.map((d) => DOW.indexOf(String(d).toLowerCase())).filter((i) => i >= 0));
	}

	const timeText = (it) => `${pad(it.h || 0)}:${pad(it.m || 0)}${it.s ? ':' + pad(it.s) : ''}`;

	function timerText(it) {
		const u = UNITS.find((x) => has(it, x.f));
		const n = Number(it[u.f]);
		return `every ${n} ${n === 1 ? u.t.slice(0, -1) : u.t}`;
	}

	/** the big text of a card */
	function headText(it) {
		return kindOf(it) === 'timer' ? timerText(it) : timeText(it);
	}

	/** when it repeats, as a short text */
	function whenText(it) {
		switch (kindOf(it)) {
			case 'timer': return 'counted from the start of the device';
			case 'daily': return 'Every day';
			case 'weekly': {
				const d = daysOf(it);
				if (d.size === 7) return 'Every day';
				const key = WEEK.filter((x) => d.has(x)).join('');
				if (key === '12345') return 'Weekdays';
				if (key === '60') return 'Weekends';
				return WEEK.filter((x) => d.has(x)).map((x) => DAY_LONG[x]).join(' ');
			}
			case 'monthly': return `Day ${it.D} of every month`;
			case 'yearly': return `Every year on ${it.D} ${MONTHS[(it.M || 1) - 1]}`;
			case 'explicit': return `Once on ${it.Y}-${pad(it.M)}-${pad(it.D)}`;
		}
		return '';
	}

	function actionText(it) {
		if (!it.target) return 'no action (only the Trigger event)';
		return has(it, 'value') ? `${it.target} = ${it.value}` : `run ${it.target}`;
	}

	// ═══════════════════════════════════════════════════════════════
	DalhalExt.register({
		id: 'scheduler',
		title: 'Scheduler',
		api: 2,
		async init(ctx) {
			let page = null;
			let cfg = null;          // the whole /hal/cfg.json
			let savedText = '';      // to see unsaved changes
			let rootIdx = 0;         // which SCHEDULER root is shown
			let live = new Map();    // uid -> the status of the running item (hal/read/string/<root>)
			let liveTimer = null;
			let paths = [];          // uid paths of the running devices, for the target field
			let busy = false;

			const roots = () => (cfg || []).filter((d) => isObj(d) && String(d.type || '').toUpperCase() === ROOT_TYPE);
			const root = () => roots()[rootIdx] || null;
			const dirty = () => cfg && JSON.stringify(cfg) !== savedText;

			// ── loading ──
			async function load() {
				try {
					cfg = await ctx.config.read();
					savedText = JSON.stringify(cfg);
				} catch (e) {
					cfg = null;
					render(`could not read /hal/cfg.json: ${e.message}`);
					return;
				}
				if (rootIdx >= roots().length) rootIdx = 0;
				render();
				refreshLive();
				loadPaths();
			}

			async function loadPaths() {
				try {
					const out = [];
					const walk = (list, prefix) => {
						for (const d of list || []) {
							if (!isObj(d) || !d.uid) continue;
							const p = prefix ? `${prefix}:${d.uid}` : d.uid;
							if (String(d.type || '').toUpperCase() !== ROOT_TYPE) out.push(p);
							for (const v of Object.values(d)) if (Array.isArray(v) && v.some(isObj)) walk(v, p);
						}
					};
					walk(await ctx.devices());
					paths = out;
				} catch (e) { paths = []; }
			}

			/** the state of the running items: next time, enabled, triggers */
			async function refreshLive() {
				const r = root();
				live = new Map();
				if (r && r.uid && !busy) {
					try {
						const json = JSON.parse(await ctx.request(`hal/read/string/${r.uid}`, 'hal/read/string', 5000));
						for (const it of json.items || []) live.set(it.uid, it);
					} catch (e) { /* not running (new or not applied yet) */ }
				}
				renderLive();
			}

			function startLive() {
				stopLive();
				liveTimer = setInterval(() => { if (page && !page.hidden && !document.hidden) refreshLive(); }, LIVE_MS);
			}
			function stopLive() { if (liveTimer) clearInterval(liveTimer); liveTimer = null; }

			// ── the list ──
			function render(error) {
				page.textContent = '';
				const wrap = newEl('div', { cls: 'sch-wrap' });
				page.append(wrap);
				if (error) { wrap.append(newEl('div', { cls: 'sch-msg err', text: error })); return; }

				// header: the group (root) and reload
				const head = newEl('div', { cls: 'sch-head' });
				const rs = roots();
				if (rs.length > 1) {
					const sel = newEl('select', { cls: 'sch-root', title: 'the SCHEDULER device (group of schedules)' });
					rs.forEach((r, i) => sel.append(newEl('option', { value: i, text: r.note ? `${r.uid} – ${r.note}` : r.uid })));
					sel.value = rootIdx;
					sel.onchange = () => { rootIdx = Number(sel.value); render(); refreshLive(); };
					head.append(sel);
				} else {
					head.append(newEl('div', { cls: 'sch-title', text: rs.length ? (rs[0].note || rs[0].uid) : 'Schedules' }));
				}
				head.append(newEl('button', { cls: 'sch-btn', text: '⟳', title: 'reload from the device', onclick: () => {
					if (dirty() && !confirm('Discard the unsaved changes?')) return;
					load();
				} }));
				wrap.append(head);

				// unsaved changes
				if (dirty()) {
					wrap.append(newEl('div', { cls: 'sch-dirty' },
						newEl('span', { text: 'Unsaved changes' }),
						newEl('button', { cls: 'sch-btn', text: 'Discard', onclick: () => { cfg = JSON.parse(savedText); if (rootIdx >= roots().length) rootIdx = 0; render(); renderLive(); } }),
						newEl('button', { cls: 'sch-btn primary', text: 'Apply', onclick: apply })));
				}

				const r = root();
				const items = r && Array.isArray(r.items) ? r.items : [];
				const list = newEl('div', { cls: 'sch-list' });
				if (!items.length) {
					list.append(newEl('div', { cls: 'sch-msg', text: r ? 'No schedules yet.' : 'No schedules yet. The first one creates a SCHEDULER device in the config.' }));
				}
				items.forEach((it, i) => list.append(card(it, i)));
				wrap.append(list);
				wrap.append(newEl('button', { cls: 'sch-add', text: '＋ Add schedule', onclick: () => edit(null) }));
				wrap.append(newEl('div', { cls: 'sch-log', id: 'sch-log', hidden: true }));
			}

			function card(it, i) {
				const on = it.disabled !== true;
				const sw = newEl('input', { type: 'checkbox' });
				sw.checked = on;
				sw.onclick = (e) => e.stopPropagation();
				sw.onchange = () => {
					if (sw.checked) delete it.disabled; else it.disabled = true;
					render(); renderLive();
				};
				return newEl('div', { cls: 'sch-card' + (on ? '' : ' off'), 'data-uid': it.uid || '', onclick: () => edit(i) },
					newEl('div', { cls: 'sch-card-main' },
						newEl('div', { cls: 'sch-time', text: headText(it) }),
						newEl('div', { cls: 'sch-when', text: whenText(it) + (it.once && kindOf(it) !== 'explicit' ? ' · only once' : '') }),
						newEl('div', { cls: 'sch-action', text: actionText(it) }),
						it.note ? newEl('div', { cls: 'sch-note', text: it.note }) : null,
						newEl('div', { cls: 'sch-live' })),
					newEl('label', { cls: 'sch-switch', title: on ? 'on (turn off)' : 'off (turn on)', onclick: (e) => e.stopPropagation() },
						sw, newEl('span')));
			}

			/** the live line of every card: the next time, or why it does not run */
			function renderLive() {
				const saved = JSON.parse(savedText || '[]');
				const savedRoot = saved.filter((d) => isObj(d) && String(d.type || '').toUpperCase() === ROOT_TYPE)[rootIdx];
				const savedItem = (uid) => (savedRoot && Array.isArray(savedRoot.items) ? savedRoot.items : []).find((x) => x.uid === uid);
				for (const c of page.querySelectorAll('.sch-card')) {
					const uid = c.dataset.uid;
					const box = c.querySelector('.sch-live');
					const it = (root() && root().items || []).find((x) => x.uid === uid);
					const st = live.get(uid);
					let text = '';
					let cls = 'sch-live';
					if (it && JSON.stringify(it) !== JSON.stringify(savedItem(uid))) { text = 'changed, Apply to use it'; cls += ' warn'; }
					else if (it && it.disabled) text = '';
					else if (!st) text = 'not running';
					else if (st.targetError) { text = `the target ${st.target} was not found (see the device log)`; cls += ' err'; }
					else if (st.info && /valid time/.test(st.info)) text = 'waiting for the clock (NTP)';
					else if (st.state && st.state.startsWith('disabled')) text = st.state === 'disabledOnce' ? 'done (it was only once)' : 'turned off';
					else if (st.nextTime) text = `next ${st.nextTime}`;
					else if (st.remaining !== undefined) text = `next in ${fmtSeconds(st.remaining)}`;
					box.className = cls;
					box.textContent = text;
				}
			}

			function fmtSeconds(s) {
				s = Number(s) || 0;
				const d = Math.floor(s / 86400), h = Math.floor((s % 86400) / 3600), m = Math.floor((s % 3600) / 60);
				if (d) return `${d} d ${h} h`;
				if (h) return `${h} h ${m} min`;
				if (m) return `${m} min ${s % 60} s`;
				return `${s % 60} s`;
			}

			// ── apply ──
			async function apply() {
				if (busy) return;
				busy = true;
				const log = page.querySelector('#sch-log');
				ctx.notify('sending the config…', 'info');
				try {
					const res = await ctx.config.apply(cfg);
					if (res.ok) {
						savedText = JSON.stringify(cfg);
						ctx.notify('applied, the schedules run', 'success');
						busy = false;
						render();
						await refreshLive();
						loadPaths();
						return;
					}
					ctx.notify('the device did not accept the config, the old one still runs', 'error');
					if (log) {
						log.hidden = false;
						log.textContent = '';
						log.append(newEl('div', { cls: 'sch-log-title', text: 'device log' }));
						for (const l of res.log.filter((x) => /ERR|WARN/.test(x)).slice(-20)) log.append(newEl('div', { text: l }));
					}
				} catch (e) {
					ctx.notify('apply failed: ' + e.message, 'error');
				}
				busy = false;
			}

			// ── the edit sheet ──
			function uniqueUid(items, base) {
				const used = new Set(items.map((x) => x.uid));
				for (let n = 1; ; n++) if (!used.has(base + n)) return base + n;
			}

			/** i = index in the items of the root, null = a new one */
			function edit(i) {
				const r = root();
				const items = r && Array.isArray(r.items) ? r.items : [];
				const orig = i === null ? null : items[i];
				const it = orig ? JSON.parse(JSON.stringify(orig)) : { uid: uniqueUid(items, 's'), h: 7, m: 0 };
				let kind = kindOf(it);
				let days = kind === 'weekly' ? daysOf(it) : new Set([0, 1, 2, 3, 4, 5, 6]);
				const now = new Date();

				const sheet = newEl('div', { cls: 'sch-sheet' });
				const overlay = newEl('div', { cls: 'sch-overlay', onclick: (e) => { if (e.target === overlay) close(); } }, sheet);
				const close = () => { overlay.remove(); window.removeEventListener('hashchange', close); };
				window.addEventListener('hashchange', close); // another tab: the sheet is not left open over it

				// kind tabs: daily and weekly are one ("Days")
				const KINDS = [['days', 'Days'], ['monthly', 'Monthly'], ['yearly', 'Yearly'], ['explicit', 'Once'], ['timer', 'Timer']];
				const tabOf = (k) => (k === 'daily' || k === 'weekly' ? 'days' : k);
				let tab = tabOf(kind);
				const tabs = newEl('div', { cls: 'sch-kinds' });
				const body = newEl('div', { cls: 'sch-body' });

				// ── fields ──
				const timeIn = newEl('input', { type: 'time', step: '1', cls: 'sch-time-in' });
				timeIn.value = `${pad(it.h || 0)}:${pad(it.m || 0)}:${pad(it.s || 0)}`;

				const dayBtns = WEEK.map((d) => {
					const b = newEl('button', { type: 'button', cls: 'sch-day', text: DAY_SHORT[d], title: DAY_LONG[d] });
					const upd = () => b.classList.toggle('on', days.has(d));
					b.onclick = () => { if (days.has(d)) days.delete(d); else days.add(d); upd(); updDaysHint(); };
					upd();
					return b;
				});
				const daysHint = newEl('div', { cls: 'sch-hint' });
				const updDaysHint = () => {
					daysHint.textContent = days.size === 7 ? 'every day' : days.size === 0 ? 'choose at least one day' : WEEK.filter((x) => days.has(x)).map((x) => DAY_LONG[x]).join(' ');
					daysHint.classList.toggle('err', days.size === 0);
				};
				updDaysHint();

				const dayOfMonth = newEl('select');
				for (let d = 1; d <= 31; d++) dayOfMonth.append(newEl('option', { value: d, text: d }));
				dayOfMonth.value = it.D || now.getDate();
				const monthSel = newEl('select');
				MONTHS.forEach((m, k) => monthSel.append(newEl('option', { value: k + 1, text: m })));
				monthSel.value = it.M || now.getMonth() + 1;

				const dateIn = newEl('input', { type: 'date', min: '2024-01-01', max: '2105-12-31' });
				dateIn.value = kind === 'explicit' ? `${it.Y}-${pad(it.M)}-${pad(it.D)}` : `${now.getFullYear()}-${pad(now.getMonth() + 1)}-${pad(now.getDate())}`;

				const unit = UNITS.find((u) => has(it, u.f)) || UNITS[1];
				const amountIn = newEl('input', { type: 'number', min: '1', step: '1', inputmode: 'numeric' });
				amountIn.value = has(it, unit.f) ? it[unit.f] : 10;
				const unitSel = newEl('select');
				UNITS.forEach((u) => unitSel.append(newEl('option', { value: u.f, text: u.t })));
				unitSel.value = unit.f;

				const dl = newEl('datalist', { id: 'sch-paths' });
				for (const p of paths) dl.append(newEl('option', { value: p }));
				const targetIn = newEl('input', { type: 'text', list: 'sch-paths', spellcheck: 'false', autocomplete: 'off', placeholder: 'e.g. door  or  door#open' });
				targetIn.value = it.target || '';
				const targetHint = newEl('div', { cls: 'sch-hint warn' });
				const checkTarget = () => {
					const dev = targetIn.value.trim().split('#')[0].split('[')[0];
					targetHint.textContent = dev && paths.length && !paths.includes(dev) ? `${dev} is not a running device (yet)` : '';
				};
				targetIn.addEventListener('input', checkTarget);
				checkTarget();
				const valueIn = newEl('input', { type: 'number', step: 'any', placeholder: 'empty: run the function' });
				valueIn.value = has(it, 'value') ? it.value : '';

				const onceIn = newEl('input', { type: 'checkbox' });
				onceIn.checked = it.once === true;
				const maxLateIn = newEl('input', { type: 'number', min: '0', step: '1', placeholder: '0 = no limit' });
				maxLateIn.value = it.maxLate || '';
				const noteIn = newEl('input', { type: 'text', placeholder: 'optional' });
				noteIn.value = it.note || '';
				const uidIn = newEl('input', { type: 'text', spellcheck: 'false', autocomplete: 'off', maxlength: UID_MAX });
				uidIn.value = it.uid || '';

				const row = (label, ...inputs) => newEl('div', { cls: 'sch-row' }, newEl('label', { text: label }), ...inputs);
				const err = newEl('div', { cls: 'sch-hint err' });

				function drawBody() {
					body.textContent = '';
					for (const b of tabs.children) b.classList.toggle('on', b.dataset.k === tab);
					if (tab === 'timer') {
						body.append(row('Every', newEl('div', { cls: 'sch-inline' }, amountIn, unitSel)),
							newEl('div', { cls: 'sch-hint', text: 'counted from the start of the device, no clock needed; 72 hours = 3 days' }));
					} else {
						body.append(newEl('div', { cls: 'sch-time-row' }, timeIn));
						if (tab === 'days') body.append(newEl('div', { cls: 'sch-days' }, ...dayBtns), daysHint);
						if (tab === 'monthly') body.append(row('Day', dayOfMonth), newEl('div', { cls: 'sch-hint', text: 'months without that day are skipped (e.g. 31)' }));
						if (tab === 'yearly') body.append(row('Date', newEl('div', { cls: 'sch-inline' }, dayOfMonth, monthSel)), newEl('div', { cls: 'sch-hint', text: '29 Feb: leap years only' }));
						if (tab === 'explicit') body.append(row('Date', dateIn));
					}
					body.append(newEl('div', { cls: 'sch-sep', text: 'What to do' }),
						row('Device', targetIn), dl, targetHint,
						row('Value', valueIn),
						newEl('div', { cls: 'sch-hint', text: 'with a value it is written to the device, without one the device function is run (door#open)' }));
					const more = newEl('details', { cls: 'sch-more' }, newEl('summary', { text: 'More' }),
						tab !== 'explicit' ? row('Only once', onceIn) : null,
						row('Max late (s)', maxLateIn),
						newEl('div', { cls: 'sch-hint', text: 'a time missed while the device was off still runs when it is at most this late' }),
						row('Note', noteIn),
						row('Name (uid)', uidIn));
					body.append(more, err);
				}

				for (const [k, t] of KINDS) tabs.append(newEl('button', { type: 'button', cls: 'sch-kind', text: t, 'data-k': k, onclick: () => { tab = k; drawBody(); } }));

				/** the item from the form, null (and a message) when it is not valid */
				function build() {
					err.textContent = '';
					const fail = (m) => { err.textContent = m; return null; };
					const out = { uid: uidIn.value.trim() };
					if (!out.uid) return fail('the name (uid) is needed (More)');
					if (out.uid.length > UID_MAX) return fail(`the name (uid) can have at most ${UID_MAX} characters`);
					if (items.some((x, k) => k !== i && x.uid === out.uid)) return fail(`another schedule is already named ${out.uid}`);
					if (noteIn.value.trim()) out.note = noteIn.value.trim();
					if (tab === 'timer') {
						const n = Number(amountIn.value);
						if (!Number.isInteger(n) || n < 1) return fail('the interval must be a whole number, at least 1');
						out[unitSel.value] = n;
					} else {
						const [h, m, s] = (timeIn.value || '').split(':').map(Number);
						if (![h, m].every(Number.isInteger)) return fail('choose a time');
						if (tab === 'explicit') {
							const [Y, M, D] = (dateIn.value || '').split('-').map(Number);
							if (!Y || !M || !D) return fail('choose a date');
							if (Y < 2024 || Y > 2105) return fail('the year must be 2024-2105');
							Object.assign(out, { Y, M, D });
						}
						if (tab === 'yearly') Object.assign(out, { M: Number(monthSel.value), D: Number(dayOfMonth.value) });
						if (tab === 'monthly') out.D = Number(dayOfMonth.value);
						if (tab === 'days') {
							if (days.size === 0) return fail('choose at least one day');
							if (days.size < 7) {
								const list = DOW.filter((d, k) => days.has(k));
								out.dow = list.length === 1 ? list[0] : list;
							}
						}
						out.h = h; out.m = m;
						if (s) out.s = s;
					}
					const target = targetIn.value.trim();
					if (target) out.target = target;
					if (valueIn.value.trim() !== '') {
						const v = Number(valueIn.value);
						if (Number.isNaN(v)) return fail('the value must be a number');
						if (!target) return fail('a value needs a device');
						out.value = v;
					}
					if (tab !== 'explicit' && onceIn.checked) out.once = true;
					if (maxLateIn.value.trim() !== '' && Number(maxLateIn.value) > 0) out.maxLate = Math.floor(Number(maxLateIn.value));
					if (it.disabled) out.disabled = true;
					// fields this editor does not know are kept
					for (const [k, v] of Object.entries(it)) {
						if (!has(out, k) && !KIND_FIELDS.includes(k) && !['uid', 'note', 'target', 'value', 'once', 'maxLate', 'disabled'].includes(k)) out[k] = v;
					}
					return out;
				}

				function save() {
					const out = build();
					if (!out) return;
					let r2 = root();
					if (!r2) { // no SCHEDULER yet: create it
						const used = new Set(cfg.map((d) => d && d.uid));
						let uid = 'schedule'; // 8 characters, the uid limit
						for (let n = 2; used.has(uid); n++) uid = 'sched' + n;
						r2 = { uid, type: ROOT_TYPE, items: [] };
						cfg.push(r2);
						rootIdx = roots().indexOf(r2);
					}
					if (!Array.isArray(r2.items)) r2.items = [];
					if (i === null) r2.items.push(out); else r2.items[i] = out;
					close();
					render(); renderLive();
				}

				function remove() {
					if (!confirm(`Delete the schedule ${it.uid}?`)) return;
					items.splice(i, 1);
					close();
					render(); renderLive();
				}

				const st = orig ? live.get(orig.uid) : null;
				const runNow = st && root() ? newEl('button', { type: 'button', cls: 'sch-btn', text: 'Run now', title: 'trigger it once now (the action and the event)', onclick: async () => {
					try { await ctx.request(`hal/exec/${root().uid}:${orig.uid}#trigger`, 'hal/exec', 5000); ctx.notify(`${orig.uid} was triggered`, 'success'); refreshLive(); }
					catch (e) { ctx.notify('run failed: ' + e.message, 'error'); }
				} }) : null;

				sheet.append(
					newEl('div', { cls: 'sch-sheet-bar' },
						newEl('button', { type: 'button', cls: 'sch-btn', text: '✕', title: 'cancel', onclick: close }),
						newEl('div', { cls: 'sch-sheet-title', text: orig ? 'Edit schedule' : 'New schedule' }),
						newEl('button', { type: 'button', cls: 'sch-btn primary', text: 'Save', onclick: save })),
					tabs, body,
					newEl('div', { cls: 'sch-sheet-foot' }, runNow,
						orig ? newEl('button', { type: 'button', cls: 'sch-btn danger', text: 'Delete', onclick: remove }) : null));
				drawBody();
				document.body.append(overlay); // not in the tab page: fixed to the screen, also when the page scrolls
			}

			// ── start ──
			ctx.loadCss('style.css');
			ctx.addTab({
				tooltip: 'the schedules (SCHEDULER devices)',
				onShow: (p) => {
					if (!page) {
						page = p;
						page.classList.add('sch-page');
						load();
						startLive();
					} else if (!dirty()) {
						refreshLive();
					}
				},
			});
			ctx.onConnect(() => { if (page) { refreshLive(); loadPaths(); } });
		},
	});
})();

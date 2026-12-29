/**
 * REGO600 panel: the screen, LEDs and buttons of the REGO600 front panel through a REGO600_PANEL device (the man in
 * the middle on the I2C cable between the REGO600 and its panel, docs/REGO600_PANEL.md).
 * Install: the files of this folder to LittleFS /api/ext/rego600panel/ (see docs/EXTENSIONS.md).
 *
 * The screen is the copy the device keeps from the writes of the REGO600 ("hal/read/string/<uid>"): the codes of
 * the LCD per cell, drawn with CharLCDSim (lcd_sim.js + lcd_sim_chargen.js, copies of the rego600 extension) and the
 * two CGRAM tables of the REGO600 (byte4 bit 0x80 selects the bars). Cells not written since the man in the middle
 * started are drawn dotted. The buttons are "hal/exec/<uid>#left|middle|right|power|wheelleft|wheelright".
 */
(() => {
	const POLL_MS = 500;
	const UNKNOWN = 0xFE; // a code the REGO600 does not use: the dotted cell

	// the CGRAM of the REGO600 (rego600_reverseEngineer/80c552-sim/panels/panel_front_panel_cgram_*.js)
	const CGRAM_NORMAL = {
		0x01: ["  █  ", "     ", " ███ ", "█   █", "█████", "█   █", "█   █", "     "], // Å
		0x02: [" █ █ ", "     ", " ███ ", "█   █", "█████", "█   █", "█   █", "     "], // Ä
		0x03: ["  █  ", "  █  ", "  █  ", "  █  ", "█ █ █", " ███ ", "  █  ", "     "], // arrow down
		0x04: ["  █  ", " ███ ", "█ █ █", "  █  ", "  █  ", "  █  ", "  █  ", "     "], // arrow up
		0x05: ["     ", " ██  ", "█    ", "█    ", " ██  ", "  █  ", "  █  ", "  ███"],
		0x08: ["  █  ", "     ", " ███ ", "    █", " ████", "█   █", " ████", "     "], // å
	};
	const bar = (left, right) => { const r = " ".repeat(left) + "█".repeat(5 - left - right) + " ".repeat(right); return [r, r, r, "█████", r, r, r, r]; };
	const CGRAM_BARS = {
		0x01: bar(0, 3), 0x02: bar(0, 2), 0x03: bar(0, 1), 0x04: bar(1, 0),
		0x05: bar(2, 0), 0x06: bar(3, 0), 0x07: bar(4, 0), 0x08: bar(0, 4),
	};
	const DOTTED = ["     ", "     ", "     ", "  █  ", "     ", "     ", "     ", "     "];

	const LEDS = [
		{ key: "power", text: "power" },
		{ key: "pump", text: "pump" },
		{ key: "addheat", text: "add heat" },
		{ key: "warmwater", text: "warm water" },
		{ key: "alarm", text: "alarm" },
	];

	DalhalExt.register({
		id: "rego600panel",
		title: "REGO600 panel",
		api: 1,
		requires: { deviceType: "REGO600_PANEL" },

		async init(ctx) {
			if (!window.lcd_sim_chargen) await ctx.loadScript("lcd_sim_chargen.js");
			if (!window.CharLCDSim) await ctx.loadScript("lcd_sim.js");
			ctx.loadCss("style.css");

			let page = null, lcd = null, uidSel = null, statusEl = null, mitmBox = null, timer = null, busy = false;
			let cgramAlt = null;
			const ledEls = {};
			const uid = () => (uidSel ? uidSel.value : "");

			function drawScreen(st) {
				if (st.cgramAlt !== cgramAlt) { // the other table: every cell is drawn again
					cgramAlt = st.cgramAlt;
					lcd.setCGRAM({ ...(cgramAlt ? CGRAM_BARS : CGRAM_NORMAL), [UNKNOWN]: DOTTED });
					lcd.ddram.fill(0);
				}
				const known = st.known || "";
				(st.raw || []).forEach((hex, row) => {
					for (let col = 0; col < 20; col++) {
						const i = row * 20 + col;
						const kb = parseInt(known.substr((i >> 3) * 2, 2), 16) || 0;
						const code = (kb >> (i & 7)) & 1 ? parseInt(hex.substr(col * 2, 2), 16) : UNKNOWN;
						lcd.renderChar(code, row, col);
					}
				});
				lcd.setBacklight(st.backlight !== false);
			}

			function drawState(st) {
				drawScreen(st);
				for (const l of LEDS) {
					ledEls[l.key].classList.toggle("on", !!(st.leds && st.leds[l.key]));
					ledEls[l.key].classList.toggle("blink", !!(st.leds && st.leds[l.key] && st.blink && st.blink[l.key]));
				}
				mitmBox.checked = st.mode === "mitm";
				const mode = st.mode === "mitm" ? "man in the middle" : st.mode === "bypass" ? "bypass (the REGO600 drives the panel)" : "error (see the log)";
				statusEl.textContent = `${mode} · panel ${st.panel ? "answers" : "does not answer"}` +
					(st.mode === "mitm" && !st.complete ? " · screen not complete yet (dotted = not written since the start)" : "") +
					` · reads ${st.regoReads} writes ${st.regoWrites} dropped ${st.dropped} panel errors ${st.panelErrors}`;
				page.classList.toggle("fp-off", st.mode !== "mitm");
			}

			async function poll() {
				if (busy || !uid() || !page || page.offsetParent === null) return; // only while the tab is shown
				busy = true;
				try { drawState(JSON.parse(await ctx.request(`hal/read/string/${uid()}`, "hal/read/string", 4000))); }
				catch (e) { statusEl.textContent = "no answer: " + e.message; }
				finally { busy = false; }
			}

			async function exec(fn) {
				if (!uid()) return;
				try { await ctx.request(`hal/exec/${uid()}#${fn}`, `hal/exec/${uid()}#${fn}`, 4000); }
				catch (e) { ctx.notify(`${fn}: ${e.message}`, "warning"); }
				setTimeout(poll, 150);
			}

			const button = (text, fn, cls, title) => newEl("button", { type: "button", cls: "fp-btn " + (cls || ""), text, title: title || fn, onclick: () => exec(fn) });

			function build(p) {
				page = newEl("div", { cls: "fp-page" });
				uidSel = newEl("select", { onchange: () => { cgramAlt = null; poll(); } });
				mitmBox = newEl("input", { type: "checkbox", title: "off = the bypass: the REGO600 and the panel straight together, the pulses stop" });
				mitmBox.addEventListener("change", () => {
					ctx.request(`hal/write/value/${uid()}#mitm/${mitmBox.checked ? 1 : 0}`, "hal/write/value", 4000)
						.catch((e) => ctx.notify("mitm: " + e.message, "warning")).finally(() => setTimeout(poll, 150));
				});
				statusEl = newEl("div", { cls: "fp-status", text: "…" });

				const lcdHolder = newEl("div", { cls: "fp-lcd" });
				const leds = newEl("div", { cls: "fp-leds" });
				for (const l of LEDS) { ledEls[l.key] = newEl("span", { cls: "fp-led", text: l.text }); leds.append(ledEls[l.key]); }

				const keys = newEl("div", { cls: "fp-keys" },
					button("◀", "wheelleft", "fp-wheel", "turn the wheel left"),
					button("1", "left"), button("2", "middle"), button("3", "right"),
					button("▶", "wheelright", "fp-wheel", "turn the wheel right"),
					button("⏻", "power", "fp-power", "the power button"));

				page.append(
					newEl("div", { cls: "fp-bar" }, newEl("label", { text: "device " }, uidSel), newEl("label", { text: " man in the middle " }, mitmBox)),
					newEl("div", { cls: "fp-panel" }, lcdHolder, leds, keys),
					statusEl);
				p.append(page);

				lcd = new CharLCDSim({
					container: lcdHolder, cgrom: window.lcd_sim_chargen, cgram: { ...CGRAM_NORMAL, [UNKNOWN]: DOTTED },
					rows: 4, columns: 20, pixelSize: 1, width: 360, height: 108,
					pixelOnColor: "#d4def4", pixelOffAlpha: 0x18,
				});
				lcd.setBacklight(true);

				ctx.devices("REGO600_PANEL").then((list) => {
					for (const d of list) uidSel.append(newEl("option", { value: d.uid, text: d.uid }));
					poll();
				}).catch((e) => ctx.notify("device list: " + e.message, "warning"));
				timer = setInterval(poll, POLL_MS);
			}

			ctx.addTab({ tooltip: "the screen and buttons of the REGO600 through a REGO600_PANEL device", onShow: (p) => { if (!page) build(p); else poll(); } });
		},
	});
})();

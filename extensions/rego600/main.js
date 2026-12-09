/**
 * REGO600 remote control: the front panel of the heat pump (buttons, encoder, LCD) as a DALHAL GUI extension.
 * Install: the files of this folder to LittleFS /api/ext/rego600/ (see docs/EXTENSIONS.md).
 *
 * Everything device specific lives here: register addresses, which button sends what, the LCD, the encoder
 * animation. To change what a button does, edit CONTROLS or dispatch below.
 * The LCD is CharLCDSim (lcd_sim.js + lcd_sim_chargen.js of this folder, no external library).
 */
(() => {
	// ── front panel registers ──
	const SYSREG_BASE = 0x12EC;
	const REGO_REG_BASE = 0x10000 + 0x09A6;
	const ENCODER_STEPS = 12;

	/** the system register index of a front panel register (buttons, encoder) */
	const frontPanelIndex = (regIndex) => ((REGO_REG_BASE + (regIndex << 1)) - SYSREG_BASE) >> 1;

	const smallBtn = (top) => ({ top: `${top}px`, left: "0px", width: "150px", height: "20px", border: "solid 1px", backgroundColor: "#FFFFFF", color: "#000000" });

	const CONTROLS = [
		{ id: "btn-1", type: "button", label: "1", style: { top: "586px", left: "397px", width: "60px", height: "60px", borderRadius: "30px" }, action: { type: "frontPanelSetRegister", reg: 0x09, value: 0x01 } },
		{ id: "btn-2", type: "button", label: "2", style: { top: "586px", left: "513px", width: "60px", height: "60px", borderRadius: "30px" }, action: { type: "frontPanelSetRegister", reg: 0x0a, value: 0x01 } },
		{ id: "btn-3", type: "button", label: "3", style: { top: "586px", left: "628px", width: "60px", height: "60px", borderRadius: "30px" }, action: { type: "frontPanelSetRegister", reg: 0x0b, value: 0x01 } },
		{ id: "btn-pwr", type: "button", label: "on/off", style: { top: "151px", left: "624px", width: "66px", height: "66px", borderRadius: "30px" }, action: { type: "frontPanelSetRegister", reg: 0x08, value: 0x01 } },
		{ id: "btn-left", type: "button", label: "←", style: { top: "393px", left: "100px", width: "124px", height: "124px", borderRadius: "40px" }, action: { type: "encoder", dir: "prev" } },
		{ id: "btn-right", type: "button", label: "→", style: { top: "393px", left: "240px", width: "124px", height: "124px", borderRadius: "40px" }, action: { type: "encoder", dir: "next" } },

		{ id: "btn-request-lcd-data", type: "button", label: "get LCD", style: smallBtn(40), action: { type: "getLcd" } },
		{ id: "btn-request-meny-data", type: "button", label: "get meny", style: smallBtn(62), action: { type: "requestMenySelectedRegister" } },
		{ id: "btn-set-timeout-max", type: "button", label: "set timeout2max", style: smallBtn(84), action: { type: "setRegister", reg: 0x436, value: 0xFFFF } },
		{ id: "btn-set-meny-5_12", type: "button", label: "set meny 5.12", style: smallBtn(106), action: { type: "setRegister", reg: 0x447, value: 0x2c9c } },
		{ id: "btn-set-access-kund1", type: "button", label: "set kund1 access", style: smallBtn(128), action: { type: "setRegister", reg: 0x7b95, value: 0x1 } },
		{ id: "btn-set-access-kund2", type: "button", label: "set kund2 access", style: smallBtn(150), action: { type: "setRegister", reg: 0x7b95, value: 0x2 } },
		{ id: "btn-set-access-service", type: "button", label: "set service access", style: smallBtn(172), action: { type: "setRegister", reg: 0x7b95, value: 0x4 } },
		{ id: "btn-set-access-fabric", type: "button", label: "set fabric access", style: smallBtn(194), action: { type: "setRegister", reg: 0x7b95, value: 0x8 } },

		{ id: "menu-447", type: "custom", label: "current menu data (0x447)", style: { top: "0px", left: "250px", width: "124px", height: "32px" }, render: labeledInput },
		{ id: "menu-446", type: "custom", label: "current menu data (0x446)", style: { top: "0px", left: "125px", width: "124px", height: "32px" }, render: labeledInput },
		{ id: "menu-448", type: "custom", label: "current menu data (0x448)", style: { top: "0px", left: "376px", width: "124px", height: "32px" }, render: labeledInput },

		// one sprite sheet, 12 frames of 72x73, shown at 124x124
		{ id: "encoder", type: "sprite", src: "encoder-sprite.png", frameWidth: 72, frameHeight: 73, columns: 12, frame: 0, style: { top: "393px", left: "168px", width: "124px", height: "124px" } },
		{ id: "lcd", type: "custom", style: { top: "400px", left: "350px" }, render: () => document.createElement("div") },
		{ id: "uid", type: "custom", label: "REGO600 device", style: { top: "0px", left: "0px", width: "124px", height: "32px" }, render: uidSelect },
	];

	// the custom characters of the REGO600 (bar graph steps 1..8, 9 = full), 5x8 rows
	const CGRAM = {
		1: [0x00, 0x18, 0x18, 0x18, 0x1f, 0x18, 0x18, 0x18],
		2: [0x00, 0x1c, 0x1c, 0x1c, 0x1f, 0x1c, 0x1c, 0x1c],
		3: [0x00, 0x1e, 0x1e, 0x1e, 0x1f, 0x1e, 0x1e, 0x1e],
		4: [0x00, 0x0f, 0x0f, 0x0f, 0x1f, 0x0f, 0x0f, 0x0f],
		5: [0x00, 0x07, 0x07, 0x07, 0x1f, 0x07, 0x07, 0x07],
		6: [0x00, 0x03, 0x03, 0x03, 0x1f, 0x03, 0x03, 0x03],
		7: [0x00, 0x01, 0x01, 0x01, 0x1f, 0x01, 0x01, 0x01],
		8: [0x00, 0x10, 0x10, 0x10, 0x1f, 0x10, 0x10, 0x10],
		9: [0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f, 0x1f],
	};

	function labeledInput(control) {
		const input = newEl("input", { id: "rego600-" + control.id, type: "text" });
		return newEl("div", { styles: { display: "flex", flexDirection: "column" } }, newEl("label", { for: input.id, text: control.label }), input);
	}

	let uidSel = null;
	function uidSelect(control) {
		uidSel = newEl("select", { id: "rego600-uid" });
		return newEl("div", { styles: { display: "flex", flexDirection: "column" } }, newEl("label", { for: uidSel.id, text: control.label }), uidSel);
	}

	/** the LCD lines of the device (rego600/lcd) as character codes: the firmware sends the custom characters
	    1..8 as U+2581..U+2588, 9 as U+C3BF, other codes outside 0x20..0x7E as \u00XX */
	function lcdCodes(line) {
		const out = [];
		for (const ch of line) {
			const c = ch.charCodeAt(0);
			if (c >= 0x2581 && c <= 0x2588) out.push(c - 0x2580);
			else if (c === 0xC3BF) out.push(9);
			else out.push(c & 0xFF);
		}
		return out;
	}

	DalhalExt.register({
		id: "rego600",
		title: "REGO600",
		api: 1,
		requires: { deviceType: "REGO600" },

		async init(ctx) {
			await ctx.loadScript("lcd_sim_chargen.js");
			await ctx.loadScript("lcd_sim.js");
			ctx.loadCss("style.css");

			let panel = null, lcd = null, encoderFrame = 0;
			const uid = () => uidSel.value;
			const send = (cmd) => ctx.send(cmd);
			const frontPanelSet = (reg, value) => send(`hal/write/string/${uid()}#sysreg/${frontPanelIndex(reg)}/${value}`);
			const registerSet = (reg, value) => send(`hal/write/string/${uid()}#sysreg/${reg}/${value}`);
			const requestLcd = () => send(`hal/read/string/${uid()}#lcd`);
			const requestMenu = (reg) => send(`hal/read/string/${uid()}#sysreg/0x${reg.toString(16)}`);

			function dispatch(action) {
				switch (action.type) {
					case "frontPanelSetRegister": frontPanelSet(action.reg, action.value); break;
					case "setRegister": registerSet(action.reg, action.value); break;
					case "getRegister": send(`hal/read/string/${uid()}#sysreg/${action.reg}`); break;
					case "getLcd": requestLcd(); break;
					case "requestMenySelectedRegister": requestMenu(0x447); break;
					case "encoder":
						encoderFrame = (encoderFrame + (action.dir === "next" ? 1 : ENCODER_STEPS - 1)) % ENCODER_STEPS;
						panel.updateSprite("encoder", encoderFrame);
						frontPanelSet(0x44, action.dir === "next" ? 0x01 : 0x1fffff);
						break;
					default: console.warn("rego600: unhandled action", action);
				}
			}

			function build(page) {
				const controls = CONTROLS.map((c) => (c.type === "sprite" ? { ...c, src: ctx.base + c.src } : c));
				panel = new ControlPanel({ controls, background: ctx.base + "interface-bg.jpg", width: 800, height: 872, className: "rego600-panel", onAction: dispatch });
				// the panel has absolute pixel positions: it is scaled as a whole to the width of the tab
				const holder = newEl("div", { cls: "rego600-holder" }, panel.el);
				page.append(newEl("div", { cls: "rego600-page" }, holder));
				const fit = () => {
					const s = Math.min(1, (page.clientWidth - 24) / 800);
					panel.el.style.transform = `scale(${s})`;
					holder.style.width = `${800 * s}px`;
					holder.style.height = `${872 * s}px`;
				};
				new ResizeObserver(fit).observe(page);

				lcd = new CharLCDSim({
					container: panel.nodes["lcd"], cgrom: lcd_sim_chargen, cgram: CGRAM,
					rows: 4, columns: 20, pixelSize: 1, width: 360, height: 108,
					pixelOnColor: "#d4def4", pixelOffAlpha: 0x18,
				});
				lcd.setBacklight(true);
				lcd.writeString("(press get LCD)", 0, 0);

				ctx.devices("REGO600").then((list) => {
					for (const d of list) uidSel.append(newEl("option", { value: d.uid, text: d.uid }));
				}).catch((e) => ctx.notify("device list: " + e.message, "warning"));
			}

			ctx.onTag("rego600/lcd", (data) => {
				if (!lcd) return;
				const lines = data.lines || [];
				if (lines.join("").trim().length === 0) { lcd.clearScreen(); lcd.writeString("(unit is turned off)", 0, 0); }
				else lines.forEach((line, row) => { lcdCodes(line).forEach((c, col) => lcd.renderChar(c, row, col)); });
				requestMenu(0x447);
			});
			ctx.onTag("rego600/systemregister/read", (data) => {
				const reg = parseInt(data.regIndex, 16);
				if (reg === 0x447) { el("rego600-menu-447").value = data.hex; requestMenu(0x446); }
				else if (reg === 0x446) el("rego600-menu-446").value = data.hex;
				else if (reg === 0x448) el("rego600-menu-448").value = data.hex;
			});
			ctx.onTag("rego600/systemregister/write", (data) => {
				const reg = parseInt(data.regIndex, 16);
				// a front panel button (0x08..0x0B) or the encoder (0x44) changes the LCD
				if ((reg >= 0x7b65 && reg <= 0x7b68) || reg === 0x7ba1) requestLcd();
			});

			ctx.addTab({ tooltip: "the front panel of the REGO600 heat pump controller", onShow: (page) => { if (!panel) build(page); } });
		},
	});
})();

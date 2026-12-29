// ── Config tab: cfg.json editor ───────────────────────────────────────────────
// Based on the "cfg::editor" layout (device tree left, form right, JSON panel, status bar), driven by
// what the running firmware reports, so it always matches the firmware:
//   hal/meta/reg/cfgschema   the json schema of every device type (WebSocket, tag "schema")
//   hal/meta/gpio            the GPIOs of this chip and what each can do (tag "getAvailableGPIOs")
// The cfg is read and written with the /fs route (/hal/cfg.json on LittleFS).
// The System tab edits /sys/cfg.json, the system configuration (docs/SYSTEM_CONFIG.md), with the same editor:
// its own schema (hal/meta/reg/syscfgschema, an own CfgSchema instance), read only at boot, so apply = save +
// restart. Both files keep their state (also unsaved changes) when the other tab is shown, and are checked against
// each other: /hal/cfg.json can not use the pins of /sys/cfg.json (also unsaved ones), /sys/cfg.json warns about
// pins that /hal/cfg.json uses; saving /hal/cfg.json while /sys/cfg.json is unsaved asks to save both.
// Apply = write /hal/cfg.new.json, let the firmware validate and load it (hal/config/reload/cfg.new.json);
// only when that succeeds it is written to /hal/cfg.json. When it fails the running config stays and
// the new log entries of the firmware are shown.
//
// The rules follow the firmware (src/DALHAL/Core/JsonConfig):
//   modes: in a mode every conjunction with required must be there, every one without must NOT be there,
//          exactly one mode must match; an AllOfFieldsGroup counts as there only when all its fields are
//   UInt/Int maxValue 0 = no limit, uid max 8 chars, uid paths are uid:uid:..., a string item is a comment
// The scripts in /scripts are checked against the config too: the firmware loads the scripts again after every
// config load, and a script that uses a device that is not there (removed, renamed, disabled) stops all scripts.
// So save/apply is refused while an active script (list.txt) uses such a device; inactive scripts give warnings.
// What is in the editors counts first: the script open in the Scripts tab is checked with its unsaved text, so a
// device can be renamed here and in the script at the same time; save/apply then saves that script too (asked),
// and the firmware loads both together (the Scripts tab checks the other way round against this unsaved config).

(() => {
  // the files the editor can edit: the DALHAL config and the system config (read at boot only)
  const FILES = {
    hal: { dir: '/hal', file: 'cfg.json', test: 'cfg.new.json', schema: () => CfgSchema, exportName: 'cfg.json' },
    sys: { dir: '/sys', file: 'cfg.json', schema: () => (sysSchema = sysSchema || CfgSchema.create('hal/meta/reg/syscfgschema', 'ROOT')), exportName: 'syscfg.json' },
  };
  let sysSchema = null;
  let MODE = 'hal';
  let S = CfgSchema;         // the schema instance of the file being edited
  let ROOT_REG = 'ROOT';     // its root registry
  let CFG_DIR = '/hal';
  let CFG_FILE = 'cfg.json';
  let CFG_TEST_FILE = 'cfg.new.json';
  const UID_MAX = 8;
  // the pin function bits (GPIO_manager::PinFunc), the device sends them with hal/meta/gpio ("PinModes"), these are
  // only used when it does not
  const PIN_BITS_DEFAULT = { OUT: 0x10, IN: 0x20, AIN: 0x40, AOUT: 0x80 };
  const PIN_BAD = 0x0001;       // Reserved (flash, PSRAM, USB): not usable
  const PIN_WARN = 0x0002;      // SpecialAtBoot (strapping pins, boot log)
  // usable, only a warning: UART0 (flashing over UART, the ROM boot log) and JTAG pins (only in use with an external
  // JTAG adapter). On the C3/C6 the console and JTAG are on USB, so these pins are free (xiao C3: GPIO 4-7, 20, 21)
  const PIN_UARTFLASH = 0x0200;
  const PIN_JTAG = 0x0400;
  const PIN_SHOW = ['OUT', 'IN', 'AIN', 'AOUT', 'TOUCH']; // shown in the pin list, the protocols only when the field needs them

  // ── state ──
  let SCHEMA = null;     // { registers, objects, ByReference }
  let GPIO = null;       // { list: { "pin": maskHexString }, MCU }
  let cfg = [];          // the config being edited (root array)
  let savedText = '[]';  // the cfg as last loaded/saved, to know when there are unsaved changes
  let sel = null;        // { item, arr, ctx, parents: [{ item, ctx }] }
  let jsonOpen = false;
  let problems = [];     // [{ item, arr, ctx, parents, field, msg, level: 'err'|'warn' }]
  let formErr = {};      // field name -> element showing its error, for the selected item
  let loadedOk = false;  // the file was read from the device (or does not exist yet), with the schema of this firmware
  let scripts = [];      // [{ name, active, refs: [{ row, column, path, suffix }] }] from /scripts (scriptTools.js)

  // ── small helpers ──
  const isObj = (v) => v !== null && typeof v === 'object' && !Array.isArray(v);
  const has = (o, k) => isObj(o) && Object.prototype.hasOwnProperty.call(o, k);
  const fsUrl = (name) => `/fs?fs=littlefs&path=${encodeURIComponent(CFG_DIR + '/' + name)}`;

  /** a refused action: a pop-up (also in the Console log) and the status bar, so it can be read afterwards */
  function refused(text) {
    notify(text, 'warning');
    status(text.replace(/\n/g, ' — '), 'err');
  }

  function status(text, kind = 'ok') {
    el('cfg-smsg').textContent = text;
    el('cfg-sdot').className = 'sdot' + (kind === 'err' ? ' err' : kind === 'warn' ? ' warn' : '');
    el('cfg-statusbar').className = kind === 'err' ? 'err' : kind === 'warn' ? 'warn' : '';
  }

  async function http(method, url, body) {
    const r = await devFetch(url, { method, body, cache: 'no-store' });
    const text = await r.text();
    if (!r.ok) throw new Error(`${r.status} ${text}`);
    return text;
  }

  // ═══════════════════════════════════════════════════════════════
  // SCHEMA
  // ═══════════════════════════════════════════════════════════════
  // the schema helpers are shared with the Import/Export tab (cfgSchema.js)
  // the helpers of the active schema instance (hal or sys)
  const fieldsOf = (d) => S.fieldsOf(d);
  const typeDef = (r, t) => S.typeDef(r, t);
  const objectDef = (t) => S.objectDef(t);
  const defOf = (i, c) => S.defOf(i, c);
  function initSchema(raw) {
    SCHEMA = S.init(raw);
  }

  /** the fields that hold child items shown in the tree: registry arrays and object arrays (not inline ones) */
  function childArrays(def) {
    const out = [];
    for (const f of fieldsOf(def)) {
      if (f.type === 'ArrayOfRegistryItems') out.push({ f, ctx: { kind: 'reg', regPath: f.regPath } });
      else if (f.type === 'ArrayOfObjects' && !(f.gui || []).includes('UseInline')) {
        const d = objectDef(f.subtype);
        if (d) out.push({ f, ctx: { kind: 'obj', def: d } });
      }
    }
    return out;
  }

  /** a field (or group) of def by name */
  const fieldByName = (def, name) => fieldsOf(def).find((f) => f.name === name) || null;

  /** every json key a field (or group) uses */
  function keysOf(f) {
    if (f.type === 'OneOfFieldsGroup' || f.type === 'AllOfFieldsGroup') return f.fields.map((x) => x.name);
    return [f.name];
  }

  /** is the field there in the item, as the firmware sees it (ModeSelector::evaluate) */
  function present(item, f) {
    if (!f) return false;
    if (f.type === 'OneOfFieldsGroup') return f.fields.some((x) => has(item, x.name));
    if (f.type === 'AllOfFieldsGroup') return f.fields.length > 0 && f.fields.every((x) => has(item, x.name));
    return has(item, f.name);
  }

  // ── modes ──
  /** index of the matching mode, -1 none, -2 more than one (same as the firmware) */
  function evalMode(item, def) {
    let match = -1;
    def.modes.forEach((mode, i) => {
      const ok = mode.conjunctions.every((c) => !!c.required === present(item, fieldByName(def, c.name)));
      if (!ok) return;
      match = match === -1 ? i : -2;
    });
    return match;
  }

  /** a field that the selected mode does not allow is not shown */
  function hiddenByMode(item, def, f) {
    if (!def.modes || !def.modes.length) return false;
    const m = evalMode(item, def);
    if (m < 0) return false; // no clear mode: show everything so it can be fixed
    const c = def.modes[m].conjunctions.find((x) => x.name === f.name);
    return !!c && !c.required;
  }

  /** the field is a required part of the current mode */
  function requiredByMode(item, def, f) {
    if (!def.modes || !def.modes.length) return false;
    const m = evalMode(item, def);
    if (m < 0) return false;
    const c = def.modes[m].conjunctions.find((x) => x.name === f.name);
    return !!c && !!c.required;
  }

  function applyMode(item, def, mode) {
    for (const c of mode.conjunctions) {
      const f = fieldByName(def, c.name);
      if (!f) continue;
      if (c.required && !present(item, f)) addField(item, f);
      if (!c.required) for (const k of keysOf(f)) delete item[k];
    }
  }

  // ── defaults ──
  function defaultValue(f) {
    if (f.default !== undefined && f.default !== null) return f.default;
    switch (f.type) {
      case 'Bool': return false;
      case 'UInt': case 'Int': case 'Float': case 'Number': return f.minValue || 0;
      case 'HardwarePin': return null; // must be chosen
      case 'StringUID_Path': return refTypesOf(f) ? (refPaths(f)[0] || '') : ''; // the first item of that type (often the only one)
      case 'StringAnyOfByFuncConstrained': return (f.allowedValues || [''])[0];
      case 'StringListAnyOfArrayConstrained': return [(f.allowedValues || [''])[0]];
      case 'StringHexBytes': return Array(f.byteCount || 1).fill('00').join(':');
      case 'Object': return {};
      case 'ArrayOfObjects': case 'ArrayOfRegistryItems': case 'ArrayOfPrimitives': return [];
      default: return '';
    }
  }

  /** puts a field (or group) into the item with default values */
  function addField(item, f) {
    if (f.type === 'OneOfFieldsGroup') {
      const pick = f.fields.find((x) => x.name === 'refreshtimesec') || f.fields[0];
      item[pick.name] = defaultValue(pick);
    } else if (f.type === 'AllOfFieldsGroup') {
      for (const x of f.fields) if (!has(item, x.name)) item[x.name] = defaultValue(x);
    } else {
      item[f.name] = defaultValue(f);
    }
  }

  /** a uid that is not used in arr: base1, base2 ... (max 8 chars) */
  function freeUid(arr, base) {
    base = (base || 'item').toLowerCase().replace(/[^a-z0-9_]/g, '').slice(0, UID_MAX - 2) || 'item';
    const used = new Set(arr.filter(isObj).map((x) => x.uid));
    for (let n = 1; ; n++) if (!used.has(base + n)) return base + n;
  }

  // ── instance limits of the registries (schema "limits", Registry::Item maxCount/countGroup) ──
  /** { max, group } of a type in a registry, null when it has no limit */
  function limitOf(regPath, type) {
    const lims = SCHEMA && SCHEMA.limits && SCHEMA.limits[regPath];
    if (!lims || typeof type !== 'string') return null;
    const k = Object.keys(lims).find((x) => x.toUpperCase() === type.toUpperCase());
    return k ? lims[k] : null;
  }
  /** do two types share one limit (the same type, or the same countGroup) */
  function sameLimit(regPath, a, b) {
    const la = limitOf(regPath, a), lb = limitOf(regPath, b);
    if (!la || !lb) return false;
    return la.group ? la.group === lb.group : String(a).toUpperCase() === String(b).toUpperCase();
  }
  /** the enabled items of arr that count against the limit of type */
  const limitUsers = (arr, regPath, type) => arr.filter((x) => isObj(x) && x.disabled !== true && sameLimit(regPath, x.type, type));
  /** "1 SD item (SD_SDMMC or SD_SPI)" / "2 SPI items": what a limit counts */
  function limitText(regPath, type, lim) {
    const s = lim.max > 1 ? 's' : '';
    if (!lim.group) return `${lim.max} ${type} item${s}`;
    const members = Object.entries((SCHEMA.limits || {})[regPath] || {}).filter(([, l]) => l.group === lim.group).map(([k]) => k);
    return `${lim.max} ${lim.group} item${s} (${members.join(' or ')})`;
  }
  /** why one more item of type can not be added to arr, '' when it can */
  function limitReached(arr, regPath, type) {
    const lim = limitOf(regPath, type);
    if (!lim || limitUsers(arr, regPath, type).length < lim.max) return '';
    const have = limitUsers(arr, regPath, type).map((x) => `"${x.uid}"`).join(', ');
    return `${type} not added: this firmware supports at most ${limitText(regPath, type, lim)} here.\nAlready there: ${have}`;
  }

  /** a new item of a registry type (typeKey) or of a fixed object type, with its required fields */
  function newItem(arr, ctx, typeKey) {
    const def = ctx.kind === 'reg' ? typeDef(ctx.regPath, typeKey) : ctx.def;
    const item = {};
    if (ctx.kind === 'reg') item.type = typeKey;
    item.uid = freeUid(arr, ctx.kind === 'reg' ? typeKey : def && def.name);
    for (const f of fieldsOf(def)) {
      if (['disabled', 'uid', 'note', 'type'].includes(f.name)) continue;
      if (f.required) addField(item, f);
    }
    if (def && def.modes && def.modes.length) applyMode(item, def, def.modes[0]);
    return item;
  }

  // ═══════════════════════════════════════════════════════════════
  // WALK + VALIDATION
  // ═══════════════════════════════════════════════════════════════
  /** calls fn(item, arr, ctx, parents) for every object item in the tree (depth first) */
  function walk(arr, ctx, parents, fn) {
    for (const item of arr) {
      if (!isObj(item)) continue;
      fn(item, arr, ctx, parents);
      const def = defOf(item, ctx);
      for (const { f, ctx: cctx } of childArrays(def)) {
        if (Array.isArray(item[f.name])) walk(item[f.name], cctx, [...parents, { item, ctx }], fn);
      }
    }
  }

  /** every uid path in the config, e.g. temps, temps:a, temps:a:b (for StringUID_Path) */
  function allUidPaths() {
    const out = [];
    walk(cfg, { kind: 'reg', regPath: ROOT_REG }, [], (item, arr, ctx, parents) => {
      if (typeof item.uid !== 'string' || !item.uid) return;
      out.push([...parents.map((p) => p.item.uid), item.uid].join(':'));
    });
    return out;
  }

  // ── references with refTypes (firmware: the registry types a UID_Path may point to; absent = any item) ──
  /** the accepted type names of a reference field, null = any item */
  const refTypesOf = (f) => (Array.isArray(f.refTypes) && f.refTypes.length ? f.refTypes : null);
  /** true when an item of type t may be referenced by f */
  const refTypeOk = (f, t) => { const l = refTypesOf(f); return !l || l.some((x) => x.toUpperCase() === String(t || '').toUpperCase()); };
  /** the accepted types for messages, e.g. "SPI" or "SPI or SD_SPI" ('' = any item) */
  const refLabel = (f) => { const l = refTypesOf(f); return l ? l.join(' or ') : ''; };

  /** uid path -> type of every item with a uid (for references with refTypes, e.g. a SPI bus) */
  function uidTypes() {
    const map = new Map();
    walk(cfg, { kind: 'reg', regPath: ROOT_REG }, [], (item, arr, ctx, parents) => {
      if (typeof item.uid !== 'string' || !item.uid) return;
      map.set([...parents.map((p) => p.item.uid), item.uid].join(':'), typeof item.type === 'string' ? item.type : '');
    });
    return map;
  }
  /** the uid paths of the items a reference field accepts (all when it has no refTypes) */
  const pathsOfRef = (f) => [...uidTypes()].filter(([, t]) => refTypeOk(f, t)).map(([p]) => p);

  // ── references into /sys/cfg.json (refFile "sys"): a node of /hal/cfg.json that uses a shared bus of the system ──
  /** the system file as it is in the editor (System tab), null when it is not loaded */
  const sysDoc = () => { const d = MODE === 'sys' ? stash() : docs.sys; return d && d.loadedOk ? d : null; };
  /** path -> item of the enabled items of a file (its own schema instance) */
  function itemsOfDoc(d) {
    const map = new Map();
    if (d) d.S.walk(d.cfg, (item, def, path) => { if (item.disabled !== true && typeof item.uid === 'string' && item.uid) map.set(path, item); });
    return map;
  }
  /** the uid paths a reference may point to: items of its refTypes in its file (refFile "sys": the System tab) */
  function refPaths(f) {
    if (f.refFile !== 'sys') return pathsOfRef(f);
    const out = [];
    for (const [p, item] of itemsOfDoc(sysDoc())) {
      if (refTypeOk(f, item.type)) out.push(p);
    }
    return out;
  }

  /** GPIO number -> [{ item, field }] of all enabled items, for pin conflict checks */
  function pinUsers() {
    const map = new Map();
    const add = (pin, item, name) => {
      if (typeof pin !== 'number' || pin < 0) return;
      if (!map.has(pin)) map.set(pin, []);
      map.get(pin).push({ item, name });
    };
    const scan = (obj, def, owner, disabled) => {
      for (const f of fieldsOf(def)) {
        for (const sub of f.type === 'AllOfFieldsGroup' ? f.fields : [f]) {
          if (sub.type === 'HardwarePin' && !disabled) add(obj[sub.name], owner, sub.name);
          if (sub.type === 'Object' && isObj(obj[sub.name])) scan(obj[sub.name], objectDef(sub.subtype), owner, disabled);
        }
      }
    };
    walk(cfg, { kind: 'reg', regPath: ROOT_REG }, [], (item, arr, ctx, parents) => {
      const disabled = item.disabled === true || parents.some((p) => p.item.disabled === true);
      scan(item, defOf(item, ctx), item, disabled);
    });
    return map;
  }

  // ── load order: the firmware creates the top level items in the array order and looks a reference up when it creates
  // the item that has it (CachedDeviceAccess::Set), so a referenced device must be earlier in the file. A reference into
  // the own top level item is never found (that item is not in the device list while it is created). The editor puts
  // the items in order before a save, the firmware stays as it is. ──
  const REF_NAME_FIELDS = ['on_press']; // references that the schema has as a plain string (ButtonInput on_press)

  /** the uid paths an item refers to (its fields and inline objects), without #function, with a [..] operand */
  function refsOf(item, def) {
    const out = [];
    const addRef = (v) => {
      if (typeof v !== 'string' || !v) return;
      const b = v.indexOf('[');
      if (b >= 0) {
        const e = v.lastIndexOf(']');
        addRef(v.slice(b + 1, e > b ? e : undefined));
        v = v.slice(0, b);
      }
      const p = v.split('#')[0];
      if (p) out.push(p);
    };
    const scan = (obj, d) => {
      if (!d) return;
      for (const f of fieldsOf(d)) {
        for (const sub of (f.type === 'AllOfFieldsGroup' || f.type === 'OneOfFieldsGroup') ? f.fields : [f]) {
          const v = obj[sub.name];
          if (sub.type === 'StringUID_Path') { if (sub.refFile !== 'sys') addRef(v); }
          else if (REF_NAME_FIELDS.includes(sub.name)) addRef(v);
          else if (sub.type === 'Object' && isObj(v)) scan(v, objectDef(sub.subtype));
          else if (sub.type === 'ArrayOfObjects' && (sub.gui || []).includes('UseInline') && Array.isArray(v)) {
            for (const x of v) if (isObj(x)) scan(x, objectDef(sub.subtype));
          }
        }
      }
    };
    scan(item, def);
    return out;
  }

  /** can an item of this def (with its children) refer to other devices (HOMEASSISTANT, BUTTON, a display, ...) */
  function defCanRefer(def, seen = new Set()) {
    if (!def || seen.has(def)) return false;
    seen.add(def);
    for (const f of fieldsOf(def)) {
      for (const sub of (f.type === 'AllOfFieldsGroup' || f.type === 'OneOfFieldsGroup') ? f.fields : [f]) {
        if (sub.type === 'StringUID_Path' && sub.refFile !== 'sys') return true;
        if (REF_NAME_FIELDS.includes(sub.name)) return true;
        if ((sub.type === 'Object' || sub.type === 'ArrayOfObjects') && defCanRefer(objectDef(sub.subtype), seen)) return true;
        if (sub.type === 'ArrayOfRegistryItems' &&
            Object.values(SCHEMA.registers[sub.regPath] || {}).some((d) => defCanRefer(d, seen))) return true;
      }
    }
    return false;
  }

  /** where a new top level item of type goes: a device that others can use goes before the first item that can
   *  refer to devices, so the file reads "devices first, then their users"; one that refers goes to the end */
  function newRootIndex(type) {
    if (defCanRefer(typeDef(ROOT_REG, type))) return cfg.length;
    const i = cfg.findIndex((it) => isObj(it) && defCanRefer(defOf(it, { kind: 'reg', regPath: ROOT_REG })));
    return i < 0 ? cfg.length : i;
  }

  /** deps[i]: the top level items that item i uses (they must be before it); self: references into the own top
   *  level item; later: references to a top level item after it (fixed by the save) */
  function loadOrder() {
    const rootIdx = new Map(); // uid -> index, enabled top level items
    cfg.forEach((it, i) => { if (isObj(it) && it.disabled !== true && typeof it.uid === 'string' && it.uid) rootIdx.set(it.uid, i); });
    const deps = cfg.map(() => new Set());
    const self = [], later = [];
    const root = { kind: 'reg', regPath: ROOT_REG };
    cfg.forEach((top, i) => {
      if (!isObj(top) || top.disabled === true) return;
      const one = [top];
      walk(one, root, [], (item, arr, ctx, parents) => {
        if (item.disabled === true || parents.some((p) => p.item.disabled === true)) return;
        const where = { item, arr: arr === one ? cfg : arr, ctx, parents };
        for (const ref of refsOf(item, defOf(item, ctx))) {
          const j = rootIdx.get(ref.split(':')[0]);
          if (j === undefined) continue; // not in the config or disabled: checkObject says so
          if (j === i) self.push({ ...where, ref, top });
          else {
            deps[i].add(j);
            if (j > i) later.push({ ...where, ref });
          }
        }
      });
    });
    return { deps, self, later };
  }

  /** the top level order with every used item before its user, else as it is (stable); stuck: the items that can not
   *  be ordered (circular references, or they depend on such) */
  function sortedOrder(deps) {
    const n = cfg.length, done = new Array(n).fill(false), order = [];
    while (order.length < n) {
      let pick = -1;
      for (let i = 0; i < n; i++) {
        if (!done[i] && [...deps[i]].every((j) => done[j])) { pick = i; break; }
      }
      if (pick < 0) return { order: null, stuck: cfg.map((_, i) => i).filter((i) => !done[i]) };
      done[pick] = true;
      order.push(pick);
    }
    return { order, stuck: [] };
  }

  /** before a save: the top level items in load order. Returns a note of what moved ('' when nothing) */
  function fixLoadOrder() {
    if (MODE !== 'hal') return '';
    const { deps, later } = loadOrder();
    const { order } = sortedOrder(deps);
    if (!order || order.every((v, i) => v === i)) return ''; // a cycle stays as it is (an error in the problem list)
    const moved = [...new Set(later.map((l) => l.ref.split(':')[0]))]; // the used devices that were later
    const sorted = order.map((i) => cfg[i]);
    cfg.splice(0, cfg.length, ...sorted); // the same array (sel.arr may be it)
    renderTree();
    validate();
    return ` (load order: ${moved.join(', ')} moved up, before the items that use ${moved.length > 1 ? 'them' : 'it'})`;
  }

  function pinMask(pin) {
    if (!GPIO || !GPIO.list || GPIO.list[pin] === undefined) return null;
    return parseInt(GPIO.list[pin], 16);
  }

  /** name -> bit of every pin function, from the device */
  let pinBitsCache = null;
  function pinBits() {
    if (pinBitsCache) return pinBitsCache;
    if (!GPIO || !GPIO.PinModes) return PIN_BITS_DEFAULT;
    pinBitsCache = Object.fromEntries(Object.entries(GPIO.PinModes).map(([k, v]) => [k, parseInt(v, 16)]));
    return pinBitsCache;
  }

  /** the GPIO capabilities a HardwarePin field needs: "I2C|OUT|IN" needs all three */
  const pinNeeds = (f) => (f.mode || '').split('|').reduce((m, x) => m | (pinBits()[x.trim()] || 0), 0);

  /** the protocols the field needs that the pin has as a dedicated hardware pin (DED_SPI for SPI ...): the fast choice */
  function pinDedicated(mask, f) {
    const bits = pinBits();
    return (f.mode || '').split('|').map((x) => x.trim()).filter((x) => bits['DED_' + x] && (mask & bits['DED_' + x]));
  }

  /** the dedicated hardware signals of a pin ("VSPI_MOSI"), from the device */
  const pinHw = (pin) => (GPIO && GPIO.hw && GPIO.hw[pin]) || '';
  /** the owner of a pin locked at boot by /sys/cfg.json, '' when free; from the system file in the editor (also
      unsaved changes) when it is loaded, else from the device; in the editor of /sys/cfg.json these are its own
      pins, so they count as free there */
  const pinLocked = (pin) => {
    if (MODE !== 'hal') return '';
    const sys = docs.sys;
    if (sys && sys.loadedOk) {
      const users = crossPins().get(pin);
      if (users) return users.join(', ') + (docDirty(sys) ? ', not saved yet' : '');
      // the SD autodetect locks the SDMMC slot when /sys/cfg.json has no SD item
      const hasSd = sys.cfg.some((x) => isObj(x) && x.disabled !== true && /^SD_/i.test(x.type || ''));
      const dev = GPIO && GPIO.locked && GPIO.locked[pin];
      return !hasSd && dev === 'SD card' ? dev : '';
    }
    return (GPIO && GPIO.locked && GPIO.locked[pin]) || '';
  };
  /** pin -> ['W5500 "eth"', ...] of the enabled items of a file (with its own schema instance) */
  function pinsOfDoc(d) {
    const map = new Map();
    if (!d || !d.loadedOk) return map;
    d.S.walk(d.cfg, (item, def) => {
      if (!def || item.disabled === true) return;
      for (const f of d.S.fieldsOf(def)) {
        for (const sub of f.type === 'AllOfFieldsGroup' ? f.fields : [f]) {
          const p = item[sub.name];
          if (sub.type !== 'HardwarePin' || typeof p !== 'number' || p < 0) continue;
          if (!map.has(p)) map.set(p, []);
          map.get(p).push(`${item.type || ''} "${item.uid}"`.trim());
        }
      }
    });
    return map;
  }
  let crossCache = null; // the pins of the other file, cleared by validate()
  const crossPins = () => crossCache || (crossCache = pinsOfDoc(otherDoc()));

  /** problems of one value; returns [msg, level] or null */
  function checkValue(f, v, ctx) {
    const isNum = typeof v === 'number' && isFinite(v);
    switch (f.type) {
      case 'Bool':
        return typeof v === 'boolean' ? null : ['must be true or false', 'err'];
      case 'UInt': case 'Int': {
        if (!isNum || !Number.isInteger(v)) return ['must be a whole number', 'err'];
        if (f.type === 'UInt' && v < 0) return ['must not be negative', 'err'];
        if (f.minValue && v < f.minValue) return [`must be at least ${f.minValue}`, 'err'];
        if (f.maxValue && v > f.maxValue) return [`must be at most ${f.maxValue}`, 'err'];
        return null;
      }
      case 'Float': {
        if (!isNum) return ['must be a number', 'err'];
        if (f.minValue !== null && f.minValue !== undefined && v < f.minValue) return [`must be at least ${f.minValue}`, 'err'];
        if (f.maxValue !== null && f.maxValue !== undefined && f.maxValue !== 0 && v > f.maxValue) return [`must be at most ${f.maxValue}`, 'err'];
        return null;
      }
      case 'Number': {
        const t = f.allowedTypes || {};
        if (typeof v === 'boolean') return t.bool ? null : ['must be a number', 'err'];
        if (!isNum) return ['must be a number', 'err'];
        if (!Number.isInteger(v) && t.float === false) return ['must be a whole number', 'err'];
        return null;
      }
      case 'StringUID':
        if (typeof v !== 'string' || !v) return ['uid is required', 'err'];
        if (v.length > UID_MAX) return [`uid is max ${UID_MAX} characters`, 'err'];
        if (/[:#@\s]/.test(v)) return ['uid can not contain : # @ or spaces', 'err'];
        return null;
      case 'StringUID_Path':
        if (typeof v !== 'string') return ['must be a text', 'err'];
        // empty: a required one, or a reference that is there in its mode (e.g. "sys" of an I2C node)
        if (!v && (f.required || refTypesOf(f))) return [refTypesOf(f) ? `choose a ${refLabel(f)}` : 'required', 'err'];
        if (v && f.refFile === 'sys') { // a bus of /sys/cfg.json (System tab), as it is in the editor
          const d = sysDoc();
          if (!d) return ['the system config (/sys/cfg.json) is not loaded, this can not be checked', 'warn'];
          const it = itemsOfDoc(d).get(v);
          if (!it) return [`"${v}" is not an item of /sys/cfg.json (System tab), it must be a ${refLabel(f) || 'item'} there`, 'err'];
          if (!refTypeOk(f, it.type)) return [`"${v}" in /sys/cfg.json is a ${it.type}, it must be a ${refLabel(f)}`, 'err'];
          return null;
        }
        if (v && refTypesOf(f) && ctx && ctx.uidTypes) { // must be an item of that type (the firmware checks it when it creates the item)
          const t = ctx.uidTypes.get(v.split('#')[0]);
          if (t === undefined) return [`"${v}" is not a uid in this config, it must be a ${refLabel(f)}`, 'err'];
          if (!refTypeOk(f, t)) return [`"${v}" is a ${t || 'item'}, it must be a ${refLabel(f)}`, 'err'];
          return null;
        }
        if (v && ctx && ctx.uidPaths && !ctx.uidPaths.has(v.split('#')[0])) return [`"${v}" is not a uid in this config`, 'warn'];
        return null;
      case 'StringSizeConstrained':
        if (typeof v !== 'string') return ['must be a text', 'err'];
        if (f.minLength && v.length < f.minLength) return [f.minLength === f.maxLength ? `must be ${f.minLength} characters` : `at least ${f.minLength} characters`, 'err'];
        if (f.maxLength && v.length > f.maxLength) return [`at most ${f.maxLength} characters`, 'err'];
        return null;
      case 'StringHexBytes': {
        if (typeof v !== 'string') return ['must be a text', 'err'];
        const hex = v.replace(/[:\s-]/g, '');
        if (!/^[0-9a-fA-F]*$/.test(hex) || hex.length !== 2 * (f.byteCount || 1)) return [`must be ${f.byteCount || 1} hex byte${f.byteCount > 1 ? 's' : ''}`, 'err'];
        return null;
      }
      case 'StringAnyOfByFuncConstrained':
        if (typeof v !== 'string') return ['must be a text', 'err'];
        if (f.allowedValues && !f.allowedValues.some((a) => a.toUpperCase() === v.toUpperCase())) return [`must be one of ${f.allowedValues.join(', ')}`, 'err'];
        return null;
      case 'StringListAnyOfArrayConstrained': { // one value or a list of values from allowedValues
        const list = typeof v === 'string' ? [v] : v;
        if (!Array.isArray(list) || list.some((x) => typeof x !== 'string')) return ['must be a text or a list of texts', 'err'];
        if (!list.length) return ['choose at least one', 'err'];
        const up = list.map((x) => x.toUpperCase());
        if (f.allowedValues && up.some((x) => !f.allowedValues.some((a) => a.toUpperCase() === x))) return [`each must be one of ${f.allowedValues.join(', ')}`, 'err'];
        if (new Set(up).size !== up.length) return ['a value is given twice', 'err'];
        return null;
      }
      case 'HardwarePin': {
        if (v === null || v === '' || v === undefined) return ['choose a pin', 'err'];
        if (!Number.isInteger(v) || v < -128 || v > 127) return ['must be a GPIO number', 'err'];
        if (v < 0) return null; // a negative pin is a disabled pin use, the firmware does not check it
        if (!GPIO) return null;
        const mask = pinMask(v);
        if (mask === null) return [`GPIO ${v} is not available on this ${GPIO.MCU || 'chip'}`, 'err'];
        if (mask & PIN_BAD) return [`GPIO ${v} is reserved (flash/PSRAM/USB)`, 'err'];
        if (pinLocked(v)) return [`GPIO ${v} is locked at boot by ${pinLocked(v)} (/sys/cfg.json)`, 'err'];
        if (MODE === 'sys' && crossPins().get(v)) return [`GPIO ${v} is also used by ${crossPins().get(v).join(', ')} in /hal/cfg.json, that device would not start`, 'warn'];
        const need = pinNeeds(f);
        if ((mask & need) !== need) {
          const missing = Object.entries(pinBits()).filter(([, b]) => (need & ~mask) & b).map(([n]) => n);
          return [`GPIO ${v} can not be used as ${f.mode} (no ${missing.join(', ')})`, 'err'];
        }
        if (mask & PIN_UARTFLASH) return [`GPIO ${v} is a UART0 pin (flashing over UART, the boot log is sent on TX at boot)`, 'warn'];
        if (mask & PIN_WARN) return [`GPIO ${v} is a boot strapping pin, check the boot level`, 'warn'];
        if (mask & PIN_JTAG) return [`GPIO ${v} is a JTAG pin (fine unless an external JTAG adapter is used)`, 'warn'];
        return null;
      }
      case 'ArrayOfPrimitives':
        return Array.isArray(v) && v.every((x) => typeof x !== 'object') ? null : ['must be an array of values', 'err'];
      case 'Object':
        return isObj(v) ? null : ['must be an object', 'err'];
      case 'ArrayOfObjects': case 'ArrayOfRegistryItems':
        return Array.isArray(v) ? null : ['must be an array', 'err'];
      default:
        return typeof v === 'string' ? null : ['must be a text', 'err'];
    }
  }

  /** problems of one object (item or Object field) against its definition: [{ field, msg, level }] */
  function checkObject(obj, def, vctx, prefix = '') {
    const out = [];
    const add = (field, msg, level = 'err') => out.push({ field: prefix + field, msg, level });
    const known = new Set();
    for (const f of fieldsOf(def)) {
      keysOf(f).forEach((k) => known.add(k));
      if (hiddenByMode(obj, def, f)) continue;
      if (f.type === 'OneOfFieldsGroup') {
        const there = f.fields.filter((x) => has(obj, x.name));
        if (there.length > 1) add(f.name, `only one of ${f.fields.map((x) => x.name).join(', ')}`);
        else if (!there.length && f.required) add(f.name, `${f.name} is required`);
        for (const x of there) { const p = checkValue(x, obj[x.name], vctx); if (p) add(x.name, p[0], p[1]); }
        continue;
      }
      if (f.type === 'AllOfFieldsGroup') {
        const there = f.fields.filter((x) => has(obj, x.name));
        if (there.length && there.length < f.fields.length) add(f.name, `${f.name} needs all of ${f.fields.map((x) => x.name).join(', ')}`);
        for (const x of there) { const p = checkValue(x, obj[x.name], vctx); if (p) add(x.name, p[0], p[1]); }
        continue;
      }
      if (!has(obj, f.name)) {
        if (f.required) add(f.name, `${f.name} is required`);
        continue;
      }
      const p = checkValue(f, obj[f.name], vctx);
      if (p) { add(f.name, p[0], p[1]); continue; }
      if (f.type === 'Object') {
        const sub = objectDef(f.subtype);
        if (sub) out.push(...checkObject(obj[f.name], sub, vctx, prefix + f.name + '.'));
      }
      if ((f.type === 'ArrayOfObjects' || f.type === 'ArrayOfRegistryItems') && f.required && obj[f.name].length === 0) {
        add(f.name, `${f.name} is empty`, 'warn');
      }
    }
    for (const k of Object.keys(obj)) {
      if (!known.has(k)) add(k, `unknown field "${k}"`, def.unknownPolicy === 'Error' ? 'err' : 'warn');
    }
    if (def.modes && def.modes.length) {
      const m = evalMode(obj, def);
      if (m === -1) add('_mode', 'the fields do not match any mode, choose a mode');
      if (m === -2) add('_mode', 'the fields match more than one mode');
    }
    for (const c of def.constraints || []) {
      const fa = fieldByName(def, c.fieldA), fb = fieldByName(def, c.fieldB);
      if (!fa || !fb || hiddenByMode(obj, def, fa) || hiddenByMode(obj, def, fb)) continue;
      const a = has(obj, c.fieldA) ? obj[c.fieldA] : fa.default;
      const b = has(obj, c.fieldB) ? obj[c.fieldB] : fb.default;
      if (typeof a !== 'number' || typeof b !== 'number') continue;
      const ok = c.type === '<' ? a < b : c.type === '<=' ? a <= b : true;
      if (!ok) add(c.fieldA, `${c.fieldA} (${a}) must be ${c.type} ${c.fieldB} (${b})`);
    }
    return out;
  }

  /** validates the whole config into problems[] */
  function validate() {
    problems = [];
    crossCache = null;
    const vctx = { uidPaths: new Set(allUidPaths()), uidTypes: uidTypes() };
    const users = pinUsers();
    const root = { kind: 'reg', regPath: ROOT_REG };
    if (!cfg.some((x) => isObj(x) && x.disabled !== true)) {
      problems.push({ item: null, field: '', msg: 'the config has no enabled devices, the firmware will not load it', level: 'err' });
    }
    walk(cfg, root, [], (item, arr, ctx, parents) => {
      const push = (field, msg, level) => problems.push({ item, arr, ctx, parents, field, msg, level });
      const disabled = item.disabled === true || parents.some((p) => p.item.disabled === true);
      const def = defOf(item, ctx);
      if (!def) {
        push('type', ctx.kind === 'reg' ? `unknown type "${item.type}" for this firmware` : 'unknown item', disabled ? 'warn' : 'err');
        return;
      }
      for (const p of checkObject(item, def, vctx)) push(p.field, p.msg, disabled && p.level === 'err' ? 'warn' : p.level);
      const lim = ctx.kind === 'reg' && !disabled ? limitOf(ctx.regPath, item.type) : null;
      if (lim && limitUsers(arr, ctx.regPath, item.type).indexOf(item) >= lim.max) {
        push('type', `this firmware supports at most ${limitText(ctx.regPath, item.type, lim)} here, disable or remove this one`, 'err');
      }
      if (typeof item.uid === 'string' && arr.filter((x) => isObj(x) && x.uid === item.uid).length > 1) {
        push('uid', `uid "${item.uid}" is used more than once here`, disabled ? 'warn' : 'err');
      }
      if (!disabled) {
        for (const f of fieldsOf(def)) {
          for (const sub of f.type === 'AllOfFieldsGroup' ? f.fields : [f]) {
            if (sub.type !== 'HardwarePin' || typeof item[sub.name] !== 'number' || item[sub.name] < 0) continue;
            const others = (users.get(item[sub.name]) || []).filter((u) => u.item !== item || u.name !== sub.name);
            if (others.length) push(sub.name, `GPIO ${item[sub.name]} is also used by ${others.map((u) => `${u.item.uid}.${u.name}`).join(', ')}`, 'err');
          }
        }
      }
    });
    if (MODE === 'hal') checkLoadOrder();
    checkScripts();
    renderProblems();
    renderTreeBadges();
    renderFormErrors();
  }

  /** the uid paths of the devices the firmware will create: enabled, with all parents enabled */
  function enabledUidPaths() {
    const out = new Set();
    walk(cfg, { kind: 'reg', regPath: ROOT_REG }, [], (item, arr, ctx, parents) => {
      if (typeof item.uid !== 'string' || item.disabled === true || parents.some((p) => p.item.disabled === true)) return;
      out.add([...parents.map((p) => p.item.uid), item.uid].join(':'));
    });
    return out;
  }

  /** references the firmware can not find at load: into the own top level item, circular ones; a later item: a note */
  function checkLoadOrder() {
    const { deps, self, later } = loadOrder();
    for (const s of self) {
      problems.push({ item: s.item, arr: s.arr, ctx: s.ctx, parents: s.parents, field: '', level: 'err',
        msg: `"${s.ref}" is inside the same top level item "${s.top.uid}": the firmware looks it up while "${s.top.uid}" is created, before it exists, so it is never found (move the used device out to the top level)` });
    }
    const { stuck } = sortedOrder(deps);
    if (stuck.length) {
      const names = stuck.map((i) => cfg[i].uid).join(', ');
      for (const i of stuck) {
        problems.push({ item: cfg[i], arr: cfg, ctx: { kind: 'reg', regPath: ROOT_REG }, parents: [], field: '', level: 'err',
          msg: `can not be ordered, circular references (${names}): there is no order where every device is created before it is used` });
      }
    } else {
      for (const l of later) {
        problems.push({ item: l.item, arr: l.arr, ctx: l.ctx, parents: l.parents, field: '', level: 'warn',
          msg: `uses "${l.ref}", which is later in the file (the firmware would not find it): it is moved up when saved` });
      }
    }
  }

  /** every device a script uses must be an enabled device of this config */
  function checkScripts() {
    if (MODE !== 'hal' || !scripts.length) return; // the scripts use the DALHAL devices only (a load started before a switch)
    const enabled = enabledUidPaths();
    const all = new Set(allUidPaths());
    for (const sc of scripts) {
      for (const r of sc.refs) {
        if (enabled.has(r.path)) continue;
        const why = all.has(r.path) ? 'is disabled' : 'is not in the config';
        problems.push({ item: null, field: '', script: sc.name, row: r.row, level: sc.active ? 'err' : 'warn',
          msg: `${sc.active ? 'active' : 'inactive'} script ${sc.name} line ${r.row + 1} uses "${r.path}", which ${why}` +
            (sc.active ? ' (the firmware would stop all scripts)' : '') });
      }
    }
  }

  /** reads the scripts and list.txt from the device (fresh before save/apply) */
  async function loadScripts() {
    if (MODE !== 'hal') { scripts = []; return; }
    try {
      const items = JSON.parse(await http('GET', '/fs?op=list&fs=littlefs&path=' + encodeURIComponent('/scripts')));
      let listText = '';
      try { listText = await http('GET', '/fs?fs=littlefs&path=' + encodeURIComponent('/scripts/list.txt')); } catch (e) { /* no list */ }
      const activeNames = ScriptTools.listNames(listText);
      const names = items.filter((i) => !i.dir && i.name !== 'list.txt').map((i) => i.name);
      // the script open in the Scripts tab with unsaved changes: its text in the editor counts
      const edited = window.ScriptsTab && window.ScriptsTab.editing ? window.ScriptsTab.editing() : null;
      scripts = [];
      for (const name of names) {
        const unsaved = !!(edited && edited.dirty && edited.name === name);
        const text = unsaved ? edited.text : await http('GET', '/fs?fs=littlefs&path=' + encodeURIComponent('/scripts/' + name));
        scripts.push({ name, unsaved, active: activeNames.includes(name), refs: ScriptTools.refs(text.replace(/\r\n/g, '\n')) });
      }
    } catch (e) {
      scripts = []; // no /scripts folder
    }
  }

  /** the active script open in the Scripts tab with unsaved changes is saved with the config (its text was checked
      against this config, not the saved one): asked first; true = go on with the config */
  async function saveEditedScript() {
    const sc = scripts.find((s) => s.unsaved && s.active);
    if (!sc) return true;
    if (!confirm(`The active script ${sc.name} has unsaved changes in the Scripts tab, it was checked with them against this config.\n\n` +
      `Save ${sc.name} too? (Cancel: nothing is saved)`)) { status('not saved', 'warn'); return false; }
    try { await window.ScriptsTab.saveForConfig(); return true; }
    catch (e) { status(`not saved: could not save ${sc.name}: ${e.message}`, 'err'); return false; }
  }

  /** true when no active script uses a device that this config does not create; else it says so */
  async function scriptsOk() {
    if (MODE !== 'hal') return true; // the scripts use the DALHAL devices only
    await loadScripts();
    validate();
    const bad = problems.filter((p) => p.script && p.level === 'err');
    if (!bad.length) return saveEditedScript();
    status(`not saved: ${bad.length} use(s) in active scripts of devices that this config does not create ` +
      '(see the problem list). Change the scripts first, or make them inactive in the Scripts tab.', 'err');
    el('cfg-problem-list').hidden = false;
    return false;
  }

  // ═══════════════════════════════════════════════════════════════
  // TREE (sidebar)
  // ═══════════════════════════════════════════════════════════════
  const treeRows = new Map(); // item -> row element

  // expanded tree nodes by uid path ("temps", "temps:a"), kept in the browser so a reload keeps the tree as it was
  const EXPANDED_KEY = 'dalhal.cfg.expanded';
  const expanded = (() => {
    try { return new Set(JSON.parse(localStorage.getItem(EXPANDED_KEY)) || []); } catch (e) { return new Set(); }
  })();
  function saveExpanded() {
    try { localStorage.setItem(EXPANDED_KEY, JSON.stringify([...expanded])); } catch (e) { /* private mode */ }
  }
  const pathOf = (parents, item) => [...parents.map((p) => p.item.uid), item.uid].join(':');

  function toggleNode(path) {
    if (expanded.has(path)) expanded.delete(path); else expanded.add(path);
    saveExpanded();
    renderTree();
  }

  /** expands (all = true) or collapses every node */
  function expandAll(all) {
    expanded.clear();
    if (all) walk(cfg, { kind: 'reg', regPath: ROOT_REG }, [], (item, arr, ctx, parents) => expanded.add(pathOf(parents, item)));
    saveExpanded();
    renderTree();
  }

  function renderTree() {
    const list = el('cfg-tree');
    list.innerHTML = '';
    treeRows.clear();
    renderTreeLevel(list, cfg, { kind: 'reg', regPath: ROOT_REG }, [], 0);
    el('cfg-dev-cnt').textContent = cfg.filter(isObj).length;
    renderTreeBadges();
  }

  function renderTreeLevel(container, arr, ctx, parents, depth) {
    arr.forEach((item, idx) => {
      if (typeof item === 'string') { // a comment item
        const row = newEl('div', { cls: 'di comment', style: `padding-left:${4 + depth * 14}px`, title: 'comment (a text item, ignored by the firmware)' },
          newEl('span', { cls: 'tw' }), newEl('span', { cls: 'du', text: '// ' + item }));
        row.addEventListener('click', () => {
          const t = prompt('Comment:', item);
          if (t === null) return;
          arr[idx] = t;
          changed();
        });
        container.append(row);
        return;
      }
      if (!isObj(item)) return;
      const def = defOf(item, ctx);
      const kids = childArrays(def);
      const childCount = kids.reduce((n, k) => n + (Array.isArray(item[k.f.name]) ? item[k.f.name].filter(isObj).length : 0), 0);
      const isSel = sel && sel.item === item;
      const path = pathOf(parents, item);
      const hasKids = kids.some((k) => Array.isArray(item[k.f.name]) && item[k.f.name].length > 0);
      const open = hasKids && expanded.has(path);
      const row = newEl('div', {
        cls: `di${isSel ? ' active' : ''}${item.disabled === true ? ' dis' : ''}`,
        style: `padding-left:${4 + depth * 14}px`,
        onclick: () => select(item, arr, ctx, parents),
        ondblclick: () => { if (hasKids) toggleNode(path); },
      },
      hasKids
        ? newEl('span', { cls: 'tw', text: open ? '▾' : '▸', title: open ? 'collapse' : 'expand',
            onclick: (e) => { e.stopPropagation(); toggleNode(path); } })
        : newEl('span', { cls: 'tw' }),
      newEl('span', { cls: 'du', text: item.uid || '(no uid)' }),
      newEl('span', { cls: 'tb', text: ctx.kind === 'reg' ? (item.type || '?') : (ctx.def.name || 'item') }),
      childCount ? newEl('span', { cls: 'ch', text: String(childCount), title: `${childCount} item${childCount === 1 ? '' : 's'} inside` }) : null,
      newEl('span', { cls: 'pb' }));
      treeRows.set(item, row);
      container.append(row);
      if (!open) return;
      for (const k of kids) {
        if (Array.isArray(item[k.f.name])) renderTreeLevel(container, item[k.f.name], k.ctx, [...parents, { item, ctx }], depth + 1);
      }
    });
  }

  /** red/yellow dot on the rows with problems (also on their parents) */
  function renderTreeBadges() {
    const worst = new Map();
    const mark = (item, level) => { if (worst.get(item) !== 'err') worst.set(item, level); };
    for (const p of problems) {
      if (!p.item) continue;
      mark(p.item, p.level);
      for (const parent of p.parents || []) mark(parent.item, p.level === 'err' ? 'err' : 'warn');
    }
    for (const [item, row] of treeRows) {
      const b = row.querySelector('.pb');
      const lvl = worst.get(item);
      b.className = 'pb' + (lvl ? ' ' + lvl : '');
      b.title = lvl ? problems.filter((p) => p.item === item).map((p) => p.msg).join('\n') : '';
    }
  }

  function select(item, arr, ctx, parents) {
    sel = item ? { item, arr, ctx, parents } : null;
    mobileDetail('tab-config', !!item);
    // the address follows the selection (bookmarkable), replaceState does not fire hashchange;
    // window.history: autocomplete.js has a global "history" (the command history)
    const path = sel ? [...parents.map((p) => p.item.uid), item.uid].join(':') : '';
    if (location.hash.startsWith('#config')) window.history.replaceState(null, '', path ? '#config=' + encodeURIComponent(path).replace(/%3A/gi, ':') : '#config');
    let opened = false;
    if (sel) {
      parents.forEach((p, i) => {
        const pp = pathOf(parents.slice(0, i), p.item);
        if (!expanded.has(pp)) { expanded.add(pp); opened = true; }
      });
    }
    if (opened) { saveExpanded(); renderTree(); }
    for (const [it, row] of treeRows) row.classList.toggle('active', it === item);
    if (sel) treeRows.get(item)?.scrollIntoView({ block: 'nearest' });
    renderForm();
    syncJson();
  }

  /** the add bar adds root devices */
  function fillAddSelect() {
    const s = el('cfg-add-type');
    s.innerHTML = '';
    for (const [k, def] of Object.entries(SCHEMA.registers[ROOT_REG] || {})) {
      s.append(newEl('option', { value: k, text: `${k} – ${def.name}` }));
    }
  }

  // ═══════════════════════════════════════════════════════════════
  // FORM
  // ═══════════════════════════════════════════════════════════════
  function renderForm() {
    const fa = el('cfg-form');
    fa.innerHTML = '';
    formErr = {};
    renderPath();
    el('cfg-del').disabled = !sel;
    el('cfg-dup').disabled = !sel;
    el('cfg-up').disabled = !sel || sel.arr.indexOf(sel.item) <= 0;
    el('cfg-down').disabled = !sel || sel.arr.indexOf(sel.item) >= sel.arr.length - 1;
    if (!sel) {
      fa.append(newEl('div', { cls: 'empty' }, newEl('div', { cls: 'em-icon', text: '⬡' }),
        newEl('div', { cls: 'em-txt', text: SCHEMA ? 'Select a device or add one' : 'Loading…' })));
      return;
    }
    const { item, ctx } = sel;
    const def = defOf(item, ctx);

    const dis = newEl('input', { type: 'checkbox', id: 'cfg-f-disabled' });
    dis.checked = item.disabled === true;
    dis.addEventListener('change', () => { if (dis.checked) item.disabled = true; else delete item.disabled; changed({ tree: true }); });
    fa.append(newEl('div', { cls: 'dev-hdr' },
      newEl('span', { cls: 'dname', text: item.uid || '(no uid)' }),
      newEl('span', { cls: 'dtype', text: (ctx.kind === 'reg' ? (item.type || '?') + ' — ' : '') + (def ? def.name : 'unknown') }),
      newEl('div', { cls: 'dis-wrap' }, dis, newEl('label', { for: 'cfg-f-disabled', text: 'disabled' }))));

    if (!def) {
      fa.append(newEl('div', { cls: 'warn-box', text: ctx.kind === 'reg'
        ? `The type "${item.type}" is not known by this firmware. Its fields are shown as they are.`
        : 'Unknown item, its fields are shown as they are.' }));
      renderExtraFields(fa, item, new Set());
      return;
    }

    if (def.modes && def.modes.length) fa.append(renderModeBox(item, def));
    renderFields(fa, item, def, '');
    renderFormErrors();
  }

  /** root › parent › item in the toolbar, every part opens that item */
  function renderPath() {
    const box = el('cfg-path');
    box.innerHTML = '';
    box.append(newEl('span', { cls: 'bc-seg', text: 'root', onclick: () => select(null) }));
    if (!sel) return;
    const chain = [...sel.parents, { item: sel.item, ctx: sel.ctx }];
    chain.forEach((p, i) => {
      box.append(newEl('span', { cls: 'bc-arr', text: '›' }));
      box.append(newEl('span', { cls: 'bc-seg' + (i === chain.length - 1 ? ' bc-cur' : ''), text: p.item.uid || '?', onclick: () => {
        const parents = chain.slice(0, i);
        const owner = parents[parents.length - 1];
        const arr = owner
          ? owner.item[childArrays(defOf(owner.item, owner.ctx)).find((k) => (owner.item[k.f.name] || []).includes(p.item)).f.name]
          : cfg;
        select(p.item, arr, p.ctx, parents);
      } }));
    });
  }

  function renderModeBox(item, def) {
    const m = evalMode(item, def);
    const s = newEl('select');
    if (m < 0) s.append(newEl('option', { value: '', text: m === -1 ? '(no mode matches, choose one)' : '(more than one mode matches)' }));
    def.modes.forEach((mode, i) => s.append(newEl('option', { value: i, text: mode.name })));
    s.value = m >= 0 ? m : '';
    s.addEventListener('change', () => {
      if (s.value === '') return;
      applyMode(item, def, def.modes[s.value]);
      changed({ form: true, tree: true });
    });
    const errEl = newEl('div', { cls: 'err' });
    formErr._mode = errEl;
    return newEl('div', { cls: 'mode-box' }, newEl('label', { text: 'mode' }), s, errEl);
  }

  /** all fields of def for obj (an item or an Object field value); prefix is for nested error names */
  function renderFields(container, obj, def, prefix) {
    const shown = new Set();
    const fields = fieldsOf(def);
    // uid, note first (they are in every device), disabled is in the header
    const order = [...fields.filter((f) => f.name === 'uid'), ...fields.filter((f) => f.name === 'note'),
      ...fields.filter((f) => !['uid', 'note', 'disabled', 'type'].includes(f.name))];
    for (const f of fields) if (['disabled', 'type'].includes(f.name) && prefix === '') keysOf(f).forEach((k) => shown.add(k));
    for (const f of order) {
      keysOf(f).forEach((k) => shown.add(k));
      if (hiddenByMode(obj, def, f)) continue;
      switch (f.type) {
        case 'OneOfFieldsGroup': container.append(renderOneOf(obj, f, prefix)); break;
        case 'AllOfFieldsGroup': container.append(renderAllOf(obj, f, prefix, requiredByMode(obj, def, f))); break;
        case 'ArrayOfRegistryItems': container.append(renderChildArray(obj, f, { kind: 'reg', regPath: f.regPath })); break;
        case 'ArrayOfObjects': {
          const sub = objectDef(f.subtype);
          if ((f.gui || []).includes('RenderAllAllowedValues') && f.renderAllAllowedValuesFromStringConstraint && sub) container.append(renderChips(obj, f, sub));
          else if (sub) container.append(renderChildArray(obj, f, { kind: 'obj', def: sub }));
          else container.append(renderJsonField(obj, f, prefix));
          break;
        }
        case 'Object': {
          const sub = objectDef(f.subtype);
          container.append(sub ? renderObject(obj, f, sub, prefix) : renderJsonField(obj, f, prefix));
          break;
        }
        case 'ArrayOfPrimitives': container.append(renderJsonField(obj, f, prefix)); break;
        default: container.append(renderField(obj, f, prefix));
      }
    }
    renderExtraFields(container, obj, shown);
  }

  // ── one value ──
  function label(f, extraHint) {
    return newEl('label', {}, f.name, f.required ? newEl('span', { cls: 'req', text: ' *' }) : null,
      newEl('span', { cls: 'type-hint', text: extraHint || f.type }));
  }

  function hintOf(f) {
    const parts = [];
    if (['UInt', 'Int', 'Float'].includes(f.type)) {
      const lo = f.minValue || f.minValue === 0 ? f.minValue : null;
      const hi = f.maxValue ? f.maxValue : null;
      if (lo !== null && hi !== null) parts.push(`${lo} – ${hi}`);
      else if (lo) parts.push(`≥ ${lo}`);
      else if (hi !== null) parts.push(`≤ ${hi}`);
    }
    if (f.type === 'StringSizeConstrained') parts.push(f.minLength === f.maxLength ? `${f.minLength} characters` : `${f.minLength || 0}–${f.maxLength || '∞'} characters`);
    if (f.type === 'StringHexBytes') parts.push(`${f.byteCount || 1} hex byte${f.byteCount > 1 ? 's, e.g. ' + Array(f.byteCount).fill('00').join(':') : ', e.g. 3C'}`);
    if (f.type === 'StringUID') parts.push(`max ${UID_MAX} characters`);
    if (f.type === 'StringUID_Path') parts.push(f.refFile === 'sys' ? `a ${refLabel(f)} bus of /sys/cfg.json (System tab)` : refTypesOf(f) ? `the uid of a ${refLabel(f)} item in this config` : 'uid or uid:uid:… of a device in this config');
    if (f.type === 'HardwarePin') parts.push(`GPIO, needs ${f.mode || '-'} · a negative number disables the pin use`);
    if (f.default !== undefined && f.default !== null && f.default !== '' && !f.required) parts.push(`default ${JSON.stringify(f.default)}`);
    return parts.join(' · ');
  }

  /** sets obj[name] (or removes it when the optional field is cleared) and validates */
  function setVal(obj, f, v, opts) {
    if (v === undefined) delete obj[f.name];
    else obj[f.name] = v;
    changed(opts);
  }

  function clearButton(obj, f, onClear) {
    if (f.required) return null;
    return newEl('button', { cls: 'clr', title: 'remove this field (use the default)', text: '×', onclick: () => { delete obj[f.name]; onClear(); changed(); } });
  }

  function renderField(obj, f, prefix) {
    const row = newEl('div', { cls: 'fr' }, label(f));
    const there = has(obj, f.name);
    const val = obj[f.name];
    let input;

    if (f.type === 'Bool') {
      input = newEl('input', { type: 'checkbox' });
      input.checked = there ? val === true : f.default === true;
      input.addEventListener('change', () => setVal(obj, f, input.checked));
      row.append(newEl('div', { cls: 'fr-check' }, input, newEl('span', { cls: 'fn', text: there ? '' : '(default)' })));
    } else if (f.type === 'StringAnyOfByFuncConstrained') {
      input = newEl('select');
      if (!f.required) input.append(newEl('option', { value: '', text: f.default ? `(default: ${f.default})` : '(not set)' }));
      for (const v of f.allowedValues || []) input.append(newEl('option', { value: v, text: v }));
      if (there && !(f.allowedValues || []).some((a) => a.toUpperCase() === String(val).toUpperCase())) input.append(newEl('option', { value: val, text: `${val} (not allowed)` }));
      input.value = there ? (f.allowedValues || []).find((a) => a.toUpperCase() === String(val).toUpperCase()) || val : '';
      input.addEventListener('change', () => setVal(obj, f, input.value === '' ? undefined : input.value));
      row.append(input);
    } else if (f.type === 'StringListAnyOfArrayConstrained') {
      // one check box per allowed value; one chosen is written as a text, more as a list (in the allowed order)
      const chosen = new Set((typeof val === 'string' ? [val] : Array.isArray(val) ? val : []).map((x) => String(x).toUpperCase()));
      const boxes = (f.allowedValues || []).map((a) => {
        const cb = newEl('input', { type: 'checkbox' });
        cb.checked = chosen.has(a.toUpperCase());
        cb.addEventListener('change', () => {
          const list = boxes.filter((b) => b.cb.checked).map((b) => b.a);
          setVal(obj, f, list.length === 0 ? (f.required ? [] : undefined) : list.length === 1 ? list[0] : list);
        });
        return { a, cb };
      });
      input = boxes.length ? boxes[0].cb : newEl('span');
      row.append(newEl('div', { cls: 'fr-line' }, ...boxes.map((b) => newEl('label', { cls: 'fr-check' }, b.cb, newEl('span', { text: b.a }))), clearButton(obj, f, () => { boxes.forEach((b) => { b.cb.checked = false; }); })));
    } else if (f.type === 'StringUID_Path' && (f.gui || []).includes('Dropdown')) {
      // a reference chosen from the items of its types (refTypes), e.g. the SPI bus of the W5500
      input = newEl('select');
      const opts = refPaths(f);
      const what = refLabel(f) || 'item';
      const none = f.refFile === 'sys' ? `— no ${what} in /sys/cfg.json (System tab), add one there —` : `— no ${what} in this config, add one first —`;
      input.append(newEl('option', { value: '', text: opts.length ? (f.required ? `— choose a ${what} —` : '(not set)') : none }));
      for (const p of opts) input.append(newEl('option', { value: p, text: p }));
      if (there && val !== '' && !opts.includes(val)) input.append(newEl('option', { value: val, text: `${val} (no ${what} with this uid)` }));
      input.value = there ? String(val) : '';
      input.addEventListener('change', () => setVal(obj, f, input.value === '' ? (f.required ? null : undefined) : input.value));
      row.append(input);
    } else if (f.type === 'HardwarePin') {
      input = renderPinSelect(obj, f);
      row.append(input);
    } else if (['UInt', 'Int', 'Float', 'Number'].includes(f.type)) {
      input = newEl('input', { type: 'number', step: f.type === 'UInt' || f.type === 'Int' ? '1' : 'any' });
      if (f.minValue || f.minValue === 0) input.min = f.minValue;
      if (f.maxValue) input.max = f.maxValue;
      input.value = there && typeof val === 'number' ? val : '';
      if (!there && f.default !== undefined && f.default !== null) input.placeholder = `default ${f.default}`;
      if (there && typeof val !== 'number') input.placeholder = `${JSON.stringify(val)} (not a number)`;
      input.addEventListener('input', () => {
        if (input.value === '') { setVal(obj, f, f.required ? null : undefined); return; }
        const n = Number(input.value);
        setVal(obj, f, isNaN(n) ? input.value : n);
      });
      row.append(newEl('div', { cls: 'fr-line' }, input, clearButton(obj, f, () => { input.value = ''; })));
    } else {
      const secret = (f.gui || []).includes('Secret'); // firmware schema flag: masked, the eye button shows it
      input = newEl('input', { type: secret ? 'password' : 'text', spellcheck: 'false', autocomplete: secret ? 'new-password' : 'off' });
      if (f.type === 'StringUID') input.maxLength = UID_MAX;
      if (f.type === 'StringSizeConstrained' && f.maxLength) input.maxLength = f.maxLength;
      if (f.type === 'StringUID_Path' && !refTypesOf(f)) input.setAttribute('list', 'cfg-uidpaths');
      if (f.type === 'StringUID_Path' && refTypesOf(f)) { // autocomplete with the items of that type only
        const dl = newEl('datalist', { id: `cfg-ref-${f.name}-${Math.random().toString(36).slice(2, 8)}` });
        for (const p of refPaths(f)) dl.append(newEl('option', { value: p }));
        row.append(dl);
        input.setAttribute('list', dl.id);
      }
      input.value = there ? (typeof val === 'string' ? val : JSON.stringify(val)) : '';
      if (!there && f.default) input.placeholder = `default ${f.default}`;
      input.addEventListener('input', () => {
        const v = input.value;
        if (v === '' && !f.required && f.type !== 'StringUID') { setVal(obj, f, undefined, { tree: f.name === 'uid' }); return; }
        setVal(obj, f, v, { tree: f.name === 'uid', header: f.name === 'uid' });
      });
      const show = secret ? newEl('button', { cls: 'clr', title: 'show / hide', text: '👁', onclick: () => { input.type = input.type === 'password' ? 'text' : 'password'; } }) : null;
      row.append(newEl('div', { cls: 'fr-line' }, input, show, clearButton(obj, f, () => { input.value = ''; })));
    }
    const hint = hintOf(f);
    if (hint) row.append(newEl('div', { cls: 'fn', text: hint }));
    const err = newEl('div', { cls: 'err' });
    formErr[prefix + f.name] = err;
    row.append(err);
    return row;
  }

  function renderPinSelect(obj, f) {
    const s = newEl('select');
    const val = obj[f.name];
    s.append(newEl('option', { value: '', text: f.required ? '— choose a GPIO —' : '— not used —' }));
    const users = pinUsers();
    const need = pinNeeds(f);
    const pins = GPIO ? Object.keys(GPIO.list).map(Number).sort((a, b) => a - b) : [];
    for (const p of pins) {
      const mask = pinMask(p);
      const caps = PIN_SHOW.filter((n) => pinBits()[n] && (mask & pinBits()[n])).join('/');
      const others = (users.get(p) || []).filter((u) => !(u.item === sel.item && u.name === f.name));
      const ded = pinDedicated(mask, f);
      let txt = `GPIO ${p}  ${caps}`;
      if (ded.length) txt += `  ★ ${pinHw(p) || 'hw ' + ded.join('/')}`; // a dedicated pin of the protocol the field needs
      else if (pinHw(p)) txt += `  (${pinHw(p)})`;
      if (mask & PIN_UARTFLASH) txt += '  ⚠ UART0';
      else if (mask & PIN_WARN) txt += '  ⚠ boot';
      if (mask & PIN_JTAG) txt += '  ⚠ JTAG';
      if (others.length) txt += `  ← ${others.map((u) => u.item.uid).join(', ')}`;
      if (pinLocked(p)) txt += `  🔒 ${pinLocked(p)}`;
      const unusable = (mask & PIN_BAD) || (mask & need) !== need || !!pinLocked(p);
      s.append(newEl('option', { value: p, text: txt, disabled: unusable && p !== val }));
    }
    if (typeof val === 'number' && val < 0) s.append(newEl('option', { value: val, text: `GPIO ${-val} disabled (${val})` }));
    else if (typeof val === 'number' && !pins.includes(val)) s.append(newEl('option', { value: val, text: `GPIO ${val} (not on this chip)` }));
    s.value = typeof val === 'number' ? String(val) : '';
    s.addEventListener('change', () => setVal(obj, f, s.value === '' ? (f.required ? null : undefined) : Number(s.value)));
    return s;
  }

  // ── groups ──
  function renderOneOf(obj, f, prefix) {
    const row = newEl('div', { cls: 'fr' }, label(f, 'one of'));
    const cur = f.fields.find((x) => has(obj, x.name));
    const sel_ = newEl('select');
    if (!f.required || !cur) sel_.append(newEl('option', { value: '', text: f.required ? '(choose)' : '(not set)' }));
    for (const x of f.fields) sel_.append(newEl('option', { value: x.name, text: x.name.replace(/^refreshtime/, '') || x.name }));
    sel_.value = cur ? cur.name : '';
    const inp = newEl('input', { type: 'number', step: 'any' });
    inp.value = cur && typeof obj[cur.name] === 'number' ? obj[cur.name] : '';
    inp.disabled = !cur;
    const write = () => {
      for (const x of f.fields) delete obj[x.name];
      const x = f.fields.find((y) => y.name === sel_.value);
      if (x) obj[x.name] = inp.value === '' ? defaultValue(x) : Number(inp.value);
      changed();
    };
    sel_.addEventListener('change', () => { inp.disabled = !sel_.value; if (sel_.value && inp.value === '') inp.value = 1; write(); });
    inp.addEventListener('input', write);
    row.append(newEl('div', { cls: 'rfg' }, sel_, inp));
    row.append(newEl('div', { cls: 'fn', text: f.fields.map((x) => x.name).join(' / ') }));
    const err = newEl('div', { cls: 'err' });
    formErr[prefix + f.name] = err;
    f.fields.forEach((x) => { formErr[prefix + x.name] = err; });
    row.append(err);
    return row;
  }

  function renderAllOf(obj, f, prefix, byMode) {
    const box = newEl('div', { cls: 'grp-box' });
    const there = f.fields.some((x) => has(obj, x.name));
    const title = newEl('div', { cls: 'grp-title' }, f.name, newEl('span', { cls: 'pill pill-pur', text: byMode ? 'needed by the mode' : 'all or none' }));
    if (!byMode) {
      const toggle = newEl('input', { type: 'checkbox', title: 'use this group' });
      toggle.checked = there;
      toggle.addEventListener('change', () => {
        if (toggle.checked) addField(obj, f);
        else for (const x of f.fields) delete obj[x.name];
        changed({ form: true });
      });
      title.prepend(toggle);
    }
    box.append(title);
    const err = newEl('div', { cls: 'err' });
    formErr[prefix + f.name] = err;
    box.append(err);
    if (there) for (const x of f.fields) box.append(renderField(obj, x, prefix));
    return box;
  }

  function renderObject(obj, f, sub, prefix) {
    const box = newEl('div', { cls: 'grp-box' });
    const there = isObj(obj[f.name]);
    const title = newEl('div', { cls: 'grp-title' }, f.name, newEl('span', { cls: 'pill pill-cya', text: sub.name || 'object' }));
    if (!f.required) {
      const toggle = newEl('input', { type: 'checkbox', title: 'use this object' });
      toggle.checked = there;
      toggle.addEventListener('change', () => {
        if (toggle.checked) {
          const o = {};
          for (const x of fieldsOf(sub)) if (x.required) addField(o, x);
          obj[f.name] = o;
        } else delete obj[f.name];
        changed({ form: true });
      });
      title.prepend(toggle);
    }
    box.append(title);
    const err = newEl('div', { cls: 'err' });
    formErr[prefix + f.name] = err;
    box.append(err);
    if (there) renderFields(box, obj[f.name], sub, prefix + f.name + '.');
    else if (f.required) box.append(newEl('button', { cls: 'btn sml', text: '+ create', onclick: () => { obj[f.name] = {}; changed({ form: true }); } }));
    return box;
  }

  /** free JSON (Object without a known subtype, arrays of values) */
  function renderJsonField(obj, f, prefix) {
    const row = newEl('div', { cls: 'fr' }, label(f, f.type === 'ArrayOfPrimitives' ? 'array of values' : 'JSON'));
    const ta = newEl('textarea', { spellcheck: 'false', placeholder: f.type === 'ArrayOfPrimitives' ? '[1, 2, 3]' : '{ }' });
    ta.value = has(obj, f.name) ? JSON.stringify(obj[f.name], null, f.type === 'ArrayOfPrimitives' ? 0 : 2) : '';
    ta.addEventListener('input', () => {
      if (ta.value.trim() === '' && !f.required) { ta.classList.remove('bad'); setVal(obj, f, undefined); return; }
      try { const v = JSON.parse(ta.value); ta.classList.remove('bad'); setVal(obj, f, v); }
      catch (e) { ta.classList.add('bad'); }
    });
    row.append(ta);
    const err = newEl('div', { cls: 'err' });
    formErr[prefix + f.name] = err;
    row.append(err);
    return row;
  }

  // ── child items ──
  function renderChildArray(obj, f, ctx) {
    const wrap = newEl('div');
    const there = Array.isArray(obj[f.name]);
    const arr = there ? obj[f.name] : [];
    wrap.append(newEl('div', { cls: 'sec-title' }, f.name, f.required ? newEl('span', { cls: 'req', text: '*' }) : null,
      newEl('span', { cls: 'pill pill-grn', text: ctx.kind === 'reg' ? `types: ${ctx.regPath}` : (ctx.def.name || 'objects') })));
    const box = newEl('div', { cls: 'items-box' });
    box.append(newEl('div', { cls: 'items-hdr' }, 'items', newEl('span', { cls: 'cnt ic', text: arr.filter(isObj).length })));
    arr.forEach((child) => {
      if (!isObj(child)) {
        if (typeof child === 'string') box.append(newEl('div', { cls: 'ni comment' }, newEl('span', { cls: 'ni-uid', text: '// ' + child })));
        return;
      }
      const parents = [...sel.parents, { item: sel.item, ctx: sel.ctx }];
      const open = () => select(child, arr, ctx, parents);
      box.append(newEl('div', { cls: `ni${child.disabled === true ? ' dis' : ''}`, onclick: open },
        newEl('span', { cls: 'ni-uid', text: child.uid || '(no uid)' }),
        child.type ? newEl('span', { cls: 'ni-type', text: child.type }) : null,
        newEl('button', { cls: 'ni-btn', text: 'edit ›', onclick: (e) => { e.stopPropagation(); open(); } }),
        newEl('button', { cls: 'ni-btn ni-del', text: '✕', title: 'delete', onclick: (e) => {
          e.stopPropagation();
          if (!confirm(`Delete "${child.uid || '?'}"?`)) return;
          arr.splice(arr.indexOf(child), 1);
          changed({ form: true, tree: true });
        } })));
    });
    const add = newEl('div', { cls: 'items-add' });
    let typeSel = null;
    if (ctx.kind === 'reg') {
      typeSel = newEl('select');
      for (const [k, d] of Object.entries(SCHEMA.registers[ctx.regPath] || {})) typeSel.append(newEl('option', { value: k, text: `${k} – ${d.name}` }));
      add.append(typeSel);
    }
    add.append(newEl('button', { cls: 'btn pri sml', text: '+ add', onclick: () => {
      if (!Array.isArray(obj[f.name])) obj[f.name] = [];
      const why = ctx.kind === 'reg' && typeSel ? limitReached(obj[f.name], ctx.regPath, typeSel.value) : '';
      if (why) { refused(why); return; }
      const n = newItem(obj[f.name], ctx, typeSel && typeSel.value);
      obj[f.name].push(n);
      changed({ tree: true });
      status(`added ${n.type || 'item'} "${n.uid}"`);
      select(n, obj[f.name], ctx, [...sel.parents, { item: sel.item, ctx: sel.ctx }]);
    } }));
    box.append(add);
    wrap.append(box);
    const err = newEl('div', { cls: 'err' });
    formErr[f.name] = err;
    wrap.append(err);
    return wrap;
  }

  /** REGO600 style: every allowed value as a toggle chip */
  function renderChips(obj, f, sub) {
    const key = f.renderAllAllowedValuesFromStringConstraint;
    const vf = fieldsOf(sub).find((x) => x.name === key);
    const wrap = newEl('div');
    wrap.append(newEl('div', { cls: 'sec-title' }, f.name, newEl('span', { cls: 'pill pill-grn', text: `${key}: click to toggle` })));
    const grid = newEl('div', { cls: 'chips' });
    const arr = () => (Array.isArray(obj[f.name]) ? obj[f.name] : (obj[f.name] = []));
    for (const v of (vf && vf.allowedValues) || []) {
      const on = Array.isArray(obj[f.name]) && obj[f.name].some((r) => isObj(r) && String(r[key]).toUpperCase() === v.toUpperCase());
      grid.append(newEl('div', { cls: 'chip' + (on ? ' on' : ''), text: v, onclick: () => {
        const a = arr();
        const i = a.findIndex((r) => isObj(r) && String(r[key]).toUpperCase() === v.toUpperCase());
        if (i >= 0) a.splice(i, 1);
        else {
          const uid = v.toLowerCase().slice(0, UID_MAX); // the register name as uid, as in the examples
          a.push({ uid: a.some((r) => isObj(r) && r.uid === uid) ? freeUid(a, v) : uid, [key]: v });
        }
        changed({ form: true });
      } }));
    }
    wrap.append(grid);
    const err = newEl('div', { cls: 'err' });
    formErr[f.name] = err;
    wrap.append(err);
    return wrap;
  }

  /** keys the definition does not know */
  function renderExtraFields(container, obj, known) {
    const extra = Object.keys(obj).filter((k) => !known.has(k));
    if (!extra.length) return;
    container.append(newEl('div', { cls: 'sec-title' }, 'unknown fields', newEl('span', { cls: 'pill pill-yel', text: 'not in the schema' })));
    for (const k of extra) {
      const row = newEl('div', { cls: 'fr' }, newEl('label', { cls: 'unknown', text: k }));
      const ta = newEl('textarea', { spellcheck: 'false', rows: 1 });
      ta.value = JSON.stringify(obj[k]);
      ta.addEventListener('input', () => {
        try { obj[k] = JSON.parse(ta.value); ta.classList.remove('bad'); changed(); } catch (e) { ta.classList.add('bad'); }
      });
      row.append(newEl('div', { cls: 'fr-line' }, ta, newEl('button', { cls: 'clr', title: 'remove', text: '×', onclick: () => { delete obj[k]; changed({ form: true }); } })));
      const err = newEl('div', { cls: 'err' });
      formErr[k] = err;
      row.append(err);
      container.append(row);
    }
  }

  /** the validation messages of the selected item into its form */
  function renderFormErrors() {
    const msgs = new Map(); // element -> [problems]
    if (sel) {
      for (const p of problems) {
        if (p.item !== sel.item) continue;
        const e = formErr[p.field] || formErr[p.field.split('.')[0]];
        if (!e) continue;
        if (!msgs.has(e)) msgs.set(e, []);
        msgs.get(e).push(p);
      }
    }
    for (const e of new Set(Object.values(formErr))) {
      const list = msgs.get(e) || [];
      e.textContent = list.map((p) => p.msg).join(' · ');
      e.classList.toggle('warn', list.length > 0 && list.every((p) => p.level === 'warn'));
    }
  }

  // ═══════════════════════════════════════════════════════════════
  // PROBLEMS, JSON PANEL, CHANGES
  // ═══════════════════════════════════════════════════════════════
  function renderProblems() {
    const errs = problems.filter((p) => p.level === 'err').length;
    const warns = problems.length - errs;
    const b = el('cfg-problems');
    b.textContent = errs || warns ? `${errs} error${errs === 1 ? '' : 's'}, ${warns} warning${warns === 1 ? '' : 's'}` : '✓ no problems';
    b.className = 'btn sml ' + (errs ? 'dan' : warns ? 'wrn' : 'ok');
    const list = el('cfg-problem-list');
    list.innerHTML = '';
    for (const p of [...problems].sort((a, b) => (a.level === b.level ? 0 : a.level === 'err' ? -1 : 1))) { // errors first
      const where = p.item ? [...(p.parents || []).map((x) => x.item.uid), p.item.uid].join(':') : p.script ? 'script' : 'config';
      const go = () => {
        if (p.item) select(p.item, p.arr, p.ctx, p.parents);
        else if (p.script) location.hash = '#scripts=' + encodeURIComponent(p.script); // opens it in the Scripts tab
        list.hidden = true;
      };
      list.append(newEl('div', { cls: 'prob ' + p.level, onclick: go },
        newEl('span', { cls: 'prob-where', text: where + (p.field && !p.field.startsWith('_') ? '.' + p.field : '') }), ' ', p.msg));
    }
  }

  function syncJson() {
    if (!jsonOpen) return;
    const ta = el('cfg-json');
    if (document.activeElement === ta) return; // do not overwrite while typing there
    ta.value = JSON.stringify(sel ? sel.item : cfg, null, 2);
    ta.classList.remove('bad');
    el('cfg-json-what').textContent = sel ? `JSON of ${sel.item.uid || 'item'}` : 'JSON of the whole config';
  }

  function refreshDirty() {
    const dirty = JSON.stringify(cfg) !== savedText;
    el('cfg-dirty').hidden = !dirty;
    const other = otherDoc();
    for (const [tab, mode] of [['config', 'hal'], ['system', 'sys']]) {
      const a = document.querySelector(`#tabs a[data-tab="${tab}"]`);
      if (a) a.classList.toggle('unsaved', mode === MODE ? dirty : docDirty(other));
    }
    return dirty;
  }

  /** after every change: validate, refresh what depends on it */
  function changed(opts = {}) {
    if (opts.tree) renderTree();
    if (opts.form) renderForm();
    else if (opts.header && sel) {
      const n = document.querySelector('#cfg-form .dname');
      if (n) n.textContent = sel.item.uid || '(no uid)';
      renderPath();
    }
    validate();
    syncJson();
    refreshDirty();
    const list = el('cfg-uidpaths');
    list.innerHTML = '';
    for (const p of allUidPaths()) list.append(newEl('option', { value: p }));
  }

  // ═══════════════════════════════════════════════════════════════
  // LOAD / SAVE / APPLY
  // ═══════════════════════════════════════════════════════════════
  /** one device per line, as in a hand written cfg.json: a device is compact JSON, but its arrays of child
      items (items, units ...) are expanded, one child per line, indented by depth:
        {"uid":"temps","type":"1WTG","items":[
          {"uid":"a","pin":27,"items":[
            {"uid":"a","romid":"28:.."}
          ]}
        ]},
      other values (objects, arrays of values, empty arrays) stay inline. Not much bigger than compact JSON,
      which matters as the firmware reserves about twice the file size in RAM to parse it. */
  const cfgText = () => CfgSchema.format(cfg);

  async function loadFromDevice(force = false) {
    if (!force && refreshDirty() && !confirm('Discard the unsaved changes and load the config from the device?')) return;
    status('loading the config from the device…', 'warn');
    loadedOk = false;
    try {
      const text = await http('GET', fsUrl(CFG_FILE));
      const parsed = JSON.parse(text);
      if (!Array.isArray(parsed)) throw new Error('cfg.json is not a JSON array');
      setCfg(parsed);
      loadedOk = true;
      status(`loaded ${CFG_DIR}/${CFG_FILE}: ${cfg.filter(isObj).length} root items`);
    } catch (e) {
      if (String(e.message).startsWith('404')) { setCfg([]); loadedOk = true; status(`${CFG_DIR}/${CFG_FILE} does not exist yet, start with an empty config`, 'warn'); }
      else status(`could not load the config: ${e.message}`, 'err');
    }
  }

  function setCfg(arr) {
    cfg = arr;
    savedText = JSON.stringify(cfg);
    sel = null;
    renderTree();
    renderForm();
    changed();
  }

  async function writeFile(name, text) {
    await http('PUT', fsUrl(name), new Blob([text], { type: 'application/octet-stream' }));
  }

  /** never write a file the editor could not load properly (no schema = no checks, maybe an empty cfg) */
  function canWrite() {
    if (SCHEMA && loadedOk) return true;
    status('not saved: the schema or the config could not be loaded from the device, reload the page', 'err');
    return false;
  }

  /** a dialog with buttons ([{ id, text, cls }]), resolves the id of the clicked one, 'cancel' when closed */
  function askChoice(title, text, buttons) {
    return new Promise((resolve) => {
      let done = false;
      const m = new Modal({ title, backdrop: true, draggable: false, onClose: () => { if (!done) { done = true; resolve('cancel'); } setTimeout(() => m.destroy(), 0); } });
      m.setBody(newEl('div', { text, styles: { whiteSpace: 'pre-line', maxWidth: '480px', lineHeight: '1.45' } }));
      const row = newEl('div', { styles: { display: 'flex', gap: '8px', justifyContent: 'flex-end' } });
      for (const b of buttons) row.append(newEl('button', { type: 'button', cls: 'btn ' + (b.cls || 'btn-secondary'), id: 'cfg-choice-' + b.id, text: b.text, onclick: () => { done = true; resolve(b.id); m.close(); } }));
      m.setFooter(row);
      m.mount();
      m.open();
    });
  }

  /** before /hal/cfg.json is written: /sys/cfg.json with unsaved changes is saved too ('both') or nothing ('cancel') */
  async function sysFirst(restart) {
    if (MODE !== 'hal' || !docDirty(docs.sys)) return 'hal';
    return askChoice('System config not saved',
      '/sys/cfg.json (System tab) has unsaved changes, and this config depends on it (its pins and buses).\n\n' +
      (restart ? 'Save both and restart the device (the system config is read at boot only)?' : 'Save both? The system config is used at the next start.'),
      [{ id: 'both', text: restart ? 'Save both + restart' : 'Save both', cls: 'btn-primary' }, { id: 'cancel', text: 'Cancel' }]);
  }

  /** writes the system file from the editor state (the System tab) */
  async function saveSysDoc() {
    const d = docs.sys;
    await http('PUT', `/fs?fs=littlefs&path=${encodeURIComponent(FILES.sys.dir + '/' + FILES.sys.file)}`,
      new Blob([CfgSchema.format(d.cfg)], { type: 'application/octet-stream' }));
    d.savedText = JSON.stringify(d.cfg);
  }

  async function saveOnly() {
    if (!canWrite()) return;
    const reordered = fixLoadOrder();
    if (!(await scriptsOk())) return;
    const errs = problems.filter((p) => p.level === 'err').length;
    if (errs && !confirm(`The config has ${errs} error(s), the firmware will not load it at the next start.\n\nSave it anyway?`)) return;
    const which = await sysFirst(false);
    if (which === 'cancel') return;
    try {
      if (which === 'both') await saveSysDoc();
      await writeFile(CFG_FILE, cfgText());
      savedText = JSON.stringify(cfg);
      refreshDirty();
      status((which === 'both' ? 'saved /sys/cfg.json and /hal/cfg.json (used at the next start)' : `saved ${CFG_DIR}/${CFG_FILE} (used at the next start, or with apply)`) + reordered);
    } catch (e) { status(`save failed: ${e.message}`, 'err'); }
  }

  /** log lines of the firmware that are new since before (the log is a ring buffer) */
  function newLogLines(before, after) {
    const seen = new Map();
    for (const l of before) seen.set(l, (seen.get(l) || 0) + 1);
    return after.filter((l) => { const n = seen.get(l) || 0; if (n) { seen.set(l, n - 1); return false; } return true; });
  }
  const logLines = (t) => t.split(/\r?\n/).map((l) => l.trim()).filter(Boolean);

  /** /sys/cfg.json is read at boot only: save it, restart the device and show the state of its items */
  async function applySys() {
    if (!canWrite()) return;
    const errs = problems.filter((p) => p.level === 'err').length;
    if (errs && !confirm(`The editor found ${errs} error(s).\n\nA /sys/cfg.json with errors is ignored at boot (the board defaults are used). Save and restart anyway?`)) return;
    if (!confirm(`${CFG_DIR}/${CFG_FILE} is read at boot only.\n\nSave it and restart the device now?`)) return;
    showDeviceLog(null);
    try {
      await writeFile(CFG_FILE, cfgText());
      savedText = JSON.stringify(cfg);
      refreshDirty();
    } catch (e) { status(`save failed: ${e.message}`, 'err'); return; }
    await restartAndReport();
  }

  /** restarts the device, waits for it and shows the state of the system items (and the cfg load) */
  async function restartAndReport() {
    status('saved, the device restarts…', 'warn');
    const oldWs = ws;
    wsRequest('system/restart', 'reset', 3000).catch(() => {}); // no answer when it restarts at once
    // the device restarts without closing the TCP connection, so the old WebSocket would look open for minutes:
    // close it, main.js then reconnects by itself; wait for the new connection, then show the system items
    await new Promise((r) => setTimeout(r, 1500));
    try { oldWs.close(); } catch (e) { /* already closed */ }
    for (let i = 0; i < 90 && !(ws && ws !== oldWs && ws.readyState === WebSocket.OPEN); i++) await new Promise((r) => setTimeout(r, 500));
    await new Promise((r) => setTimeout(r, 1000)); // the first messages of a new connection (the mode line)
    try {
      const items = JSON.parse(await wsRequest('system/syscfg', 'syscfg', 10000));
      const log = logLines(await wsRequest('printLog', 'logs').catch(() => ''));
      const sysLog = log.filter((l) => /sys cfg|CheckIfPinAvailable|SPI|W5500|SD|Created devices|cfg/.test(l));
      const lines = items.length
        ? items.map((it) => `${it.type} ${it.uid}: ${it.state || ''}${it.ip ? ' ' + it.ip : ''}${it.bus ? ' (' + it.bus + ')' : ''}`)
        : ['no items were loaded from /sys/cfg.json: the board defaults are used'];
      const failed = !items.length || items.some((it) => /error|no card/.test(it.state || ''));
      showDeviceLog([...lines, ...sysLog], failed);
      status(failed ? 'restarted, but not every system item works (see below)' : 'restarted with the new system config', failed ? 'err' : 'ok');
      try { GPIO = JSON.parse(await wsRequest('hal/meta/gpio', 'getAvailableGPIOs')); } catch (e) { /* keep the old list */ }
    } catch (e) {
      status(`saved; the device did not answer after the restart yet (${e.message}), check it with system/syscfg`, 'warn');
    }
  }

  async function apply() {
    if (MODE === 'sys') return applySys();
    if (!canWrite()) return;
    const reordered = fixLoadOrder();
    if (!(await scriptsOk())) return;
    const errs = problems.filter((p) => p.level === 'err').length;
    if (errs && !confirm(`The editor found ${errs} error(s).\n\nSend it to the device anyway? The device checks it again and keeps the running config if it is not valid.`)) return;
    const which = await sysFirst(true);
    if (which === 'cancel') return;
    if (which === 'both') { // the device can only check /hal/cfg.json against the new system config after a restart
      showDeviceLog(null);
      try {
        await saveSysDoc();
        await writeFile(CFG_FILE, cfgText());
        savedText = JSON.stringify(cfg);
        refreshDirty();
      } catch (e) { status(`save failed: ${e.message}`, 'err'); return; }
      await restartAndReport();
      return;
    }
    const text = cfgText();
    showDeviceLog(null);
    try {
      status('writing the new config…', 'warn');
      await writeFile(CFG_TEST_FILE, text);
      const before = logLines(await wsRequest('printLog', 'logs').catch(() => ''));
      status('the device checks and loads the new config…', 'warn');
      const answer = JSON.parse(await wsRequest(`hal/config/reload/${CFG_TEST_FILE}`, 'reloadJSON', 30000));
      const after = logLines(await wsRequest('printLog', 'logs').catch(() => ''));
      const fresh = newLogLines(before, after);
      if (answer.info === 'OK') {
        await writeFile(CFG_FILE, text);
        await http('DELETE', fsUrl(CFG_TEST_FILE)).catch(() => {});
        savedText = JSON.stringify(cfg);
        refreshDirty();
        status(`applied: the device runs the new config, saved to ${CFG_DIR}/${CFG_FILE}` + reordered);
        showDeviceLog(fresh, false);
      } else {
        await http('DELETE', fsUrl(CFG_TEST_FILE)).catch(() => {});
        status('the device did not accept the config, it keeps running the old one (see the device log)', 'err');
        showDeviceLog(fresh, true);
      }
    } catch (e) {
      status(`apply failed: ${e.message}`, 'err');
    }
  }

  function showDeviceLog(lines, failed) {
    const box = el('cfg-devlog');
    if (!lines) { box.hidden = true; return; }
    box.hidden = false;
    box.className = failed ? 'failed' : '';
    box.innerHTML = '';
    box.append(newEl('div', { cls: 'devlog-title' }, failed ? 'device log: why the config was not accepted' : 'device log', newEl('button', { cls: 'clr', text: '×', onclick: () => { box.hidden = true; } })));
    const shown = lines.filter((l) => !/raw (u)?int value converted/.test(l)); // conversion info is noise here
    for (const l of shown.length ? shown : ['(no new log entries)']) {
      box.append(newEl('div', { cls: /\[ERR\]/.test(l) ? 'l-err' : /\[WARN\]/.test(l) ? 'l-warn' : '', text: l }));
    }
  }

  // ═══════════════════════════════════════════════════════════════
  // TOOLBAR, SIDEBAR ACTIONS
  // ═══════════════════════════════════════════════════════════════
  function wire() {
    el('cfg-reload').onclick = () => loadFromDevice(); // not the click event as force: unsaved changes are asked for
    el('cfg-save').onclick = saveOnly;
    el('cfg-apply').onclick = apply;
    el('cfg-problems').onclick = () => { el('cfg-problem-list').hidden = !el('cfg-problem-list').hidden || !problems.length; };
    el('cfg-export').onclick = () => { // a config to share: the NoExport fields (secrets) are left out
      const { cfg: out, removed } = S.strip(cfg, 'NoExport');
      downloadUrl(URL.createObjectURL(new Blob([CfgSchema.format(out)], { type: 'application/json' })), FILES[MODE].exportName);
      status(`exported cfg.json` + (removed.length ? `, without the values of ${removed.map((r) => r.path + '.' + r.key).join(', ')} (NoExport)` : ''));
    };
    el('cfg-import').onclick = () => el('cfg-import-file').click();
    el('cfg-import-file').onchange = async (e) => {
      const f = e.target.files[0];
      e.target.value = '';
      if (!f) return;
      try {
        const parsed = JSON.parse(await f.text());
        if (!Array.isArray(parsed)) throw new Error('not a JSON array');
        if (refreshDirty() && !confirm('Replace the config in the editor (not saved yet)?')) return;
        const { filled } = S.fillFrom(parsed, cfg, 'NoExport'); // an exported cfg has no secrets: keep the current ones
        cfg = parsed;
        sel = null;
        renderTree(); renderForm(); changed();
        status(`imported ${f.name} into the editor, not saved on the device yet` + (filled.length ? ` (kept ${filled.map((x) => x.path + '.' + x.key).join(', ')} from the current config)` : ''), 'warn');
      } catch (err) { status(`import failed: ${err.message}`, 'err'); }
    };
    el('cfg-json-btn').onclick = () => {
      jsonOpen = !jsonOpen;
      el('cfg-json-panel').hidden = !jsonOpen;
      el('cfg-json-btn').classList.toggle('on', jsonOpen);
      syncJson();
    };
    el('cfg-json').addEventListener('input', (e) => {
      const ta = e.target;
      try {
        const v = JSON.parse(ta.value);
        if (sel) {
          if (!isObj(v)) throw new Error('an item must be an object');
          for (const k of Object.keys(sel.item)) delete sel.item[k]; // keep the object, the tree refers to it
          Object.assign(sel.item, v);
        } else {
          if (!Array.isArray(v)) throw new Error('the config must be an array');
          cfg.splice(0, cfg.length, ...v);
        }
        ta.classList.remove('bad');
        changed({ tree: true, form: true });
      } catch (err) { ta.classList.add('bad'); }
    });
    el('cfg-expand-all').onclick = () => expandAll(true);
    el('cfg-collapse-all').onclick = () => expandAll(false);
    el('cfg-add').onclick = () => {
      const t = el('cfg-add-type').value;
      const root = { kind: 'reg', regPath: ROOT_REG };
      const why = limitReached(cfg, ROOT_REG, t);
      if (why) { refused(why); return; }
      const n = newItem(cfg, root, t);
      cfg.splice(newRootIndex(t), 0, n); // devices before the items that can use them (load order)
      changed({ tree: true });
      select(n, cfg, root, []);
      status(`added ${t} "${n.uid}"`);
    };
    el('cfg-add-comment').onclick = () => {
      const t = prompt('Comment (a text item, ignored by the firmware):');
      if (!t) return;
      const i = sel && sel.arr === cfg ? cfg.indexOf(sel.item) + 1 : cfg.length;
      cfg.splice(i, 0, t);
      changed({ tree: true });
    };
    el('cfg-del').onclick = () => {
      if (!sel || !confirm(`Delete "${sel.item.uid || '?'}"${childArrays(defOf(sel.item, sel.ctx)).length ? ' with everything in it' : ''}?`)) return;
      sel.arr.splice(sel.arr.indexOf(sel.item), 1);
      const p = sel.parents[sel.parents.length - 1];
      sel = null;
      changed({ tree: true, form: true });
      status('deleted');
      if (p) treeRows.get(p.item)?.click();
    };
    el('cfg-dup').onclick = () => {
      if (!sel) return;
      const why = sel.ctx.kind === 'reg' && sel.item.disabled !== true ? limitReached(sel.arr, sel.ctx.regPath, sel.item.type) : '';
      if (why) { refused(why.replace('not added', 'not duplicated')); return; }
      const copy = JSON.parse(JSON.stringify(sel.item));
      copy.uid = freeUid(sel.arr, String(sel.item.uid || 'copy').replace(/\d+$/, ''));
      sel.arr.splice(sel.arr.indexOf(sel.item) + 1, 0, copy);
      changed({ tree: true });
      select(copy, sel.arr, sel.ctx, sel.parents);
    };
    const move = (d) => {
      if (!sel) return;
      const i = sel.arr.indexOf(sel.item), j = i + d;
      if (j < 0 || j >= sel.arr.length) return;
      [sel.arr[i], sel.arr[j]] = [sel.arr[j], sel.arr[i]];
      changed({ tree: true, form: true });
    };
    el('cfg-up').onclick = () => move(-1);
    el('cfg-down').onclick = () => move(1);
    window.addEventListener('beforeunload', (e) => { if (cfg && (refreshDirty() || docDirty(otherDoc()))) { e.preventDefault(); e.returnValue = ''; } });
    document.addEventListener('click', (e) => {
      if (!e.target.closest('#cfg-problem-list') && e.target.id !== 'cfg-problems') el('cfg-problem-list').hidden = true;
    });
  }

  // ═══════════════════════════════════════════════════════════════
  // INIT
  // ═══════════════════════════════════════════════════════════════
  /** button texts/titles of the edited file */
  function updateModeUi() {
    const path = `${CFG_DIR}/${CFG_FILE}`;
    el('cfg-reload').title = `load ${path} from the device (discards changes)`;
    el('cfg-save').title = `save ${path}, used at the next start`;
    el('cfg-apply').textContent = MODE === 'sys' ? '▶ save + restart' : '▶ apply';
    el('cfg-apply').title = MODE === 'sys'
      ? 'read at boot only: save it and restart the device, then the state of the system items is shown'
      : 'the device checks and loads it now; saved only when it is accepted';
    el('cfg-file').textContent = path;
  }

  /** switches the edited file: hal (/hal/cfg.json, the DALHAL devices) or sys (/sys/cfg.json, the system) */
  // ── the two files (Config and System tab): each keeps its state, also unsaved changes, while the other is shown ──
  const docs = { hal: null, sys: null }; // the state of the file that is NOT shown; the shown one is in the variables
  const stash = () => ({ S, SCHEMA, ROOT_REG, cfg, savedText, sel, loadedOk });
  function unstash(d) { S = d.S; SCHEMA = d.SCHEMA; ROOT_REG = d.ROOT_REG; cfg = d.cfg; savedText = d.savedText; sel = d.sel; loadedOk = d.loadedOk; }
  const docDirty = (d) => !!d && d.loadedOk && JSON.stringify(d.cfg) !== d.savedText;
  /** the file that is not shown, null when it was not loaded */
  const otherDoc = () => docs[MODE === 'hal' ? 'sys' : 'hal'];

  /** loads a file with its schema without showing it (the other file, for the checks between them) */
  async function loadDoc(mode) {
    const f = FILES[mode];
    const inst = f.schema();
    const raw = await inst.load(); // throws when the firmware has no such schema
    const d = { S: inst, SCHEMA: raw, ROOT_REG: inst.rootReg, cfg: [], savedText: '[]', sel: null, loadedOk: false };
    try {
      const parsed = JSON.parse(await http('GET', `/fs?fs=littlefs&path=${encodeURIComponent(f.dir + '/' + f.file)}`));
      if (Array.isArray(parsed)) { d.cfg = parsed; d.savedText = JSON.stringify(parsed); d.loadedOk = true; }
    } catch (e) { if (String(e.message).startsWith('404')) d.loadedOk = true; /* not there yet: empty */ }
    return d;
  }

  /** shows the other file: hal (/hal/cfg.json, Config tab) or sys (/sys/cfg.json, System tab) */
  async function setMode(mode) {
    if (mode === MODE || !FILES[mode]) return true;
    let d = docs[mode];
    if (!d) {
      status('loading the schema from the firmware…', 'warn');
      try { d = await loadDoc(mode); } catch (e) {
        status(`this firmware has no schema for ${FILES[mode].dir}/${FILES[mode].file} (${e.message})`, 'err');
        return false;
      }
    }
    docs[MODE] = stash();
    docs[mode] = null;
    MODE = mode;
    const f = FILES[mode];
    CFG_DIR = f.dir; CFG_FILE = f.file; CFG_TEST_FILE = f.test || null;
    unstash(d);
    updateModeUi();
    fillAddSelect();
    renderTree();
    renderForm();
    await loadScripts();
    changed();
    if (d.loadedOk) status(`loaded ${CFG_DIR}/${CFG_FILE}: ${cfg.filter(isObj).length} root items` + (refreshDirty() ? ' (with your unsaved changes)' : ''));
    else status(`could not load ${CFG_DIR}/${CFG_FILE}, reload the page`, 'err');
    return true;
  }

  async function waitForWs() {
    // ws is a global "let" of main.js: visible here, but not as window.ws
    for (let i = 0; i < 100 && !(typeof ws !== 'undefined' && ws && ws.readyState === WebSocket.OPEN); i++) await new Promise((r) => setTimeout(r, 100));
  }

  async function init() {
    wire();
    renderForm();
    status('loading the schema from the firmware…', 'warn');
    try {
      await waitForWs();
      initSchema(await CfgSchema.load());
      try { GPIO = JSON.parse(await wsRequest('hal/meta/gpio', 'getAvailableGPIOs')); } catch (e) { GPIO = null; }
    } catch (e) {
      status(`could not get the schema from the device: ${e.message}`, 'err');
      return;
    }
    fillAddSelect();
    updateModeUi();
    await loadFromDevice(true);
    await loadScripts();
    validate();
    // the other file in the background, for the pin checks between the two (no system schema: no checks)
    loadDoc('sys').then((d) => { if (MODE === 'hal' && !docs.sys) { docs.sys = d; validate(); refreshDirty(); } }).catch(() => {});
    if (location.hash.startsWith('#system')) await setMode('sys');
    openFromHash();
  }

  /** #config=uid:uid opens that item (bookmarkable, also when only the hash changes) */
  function openFromHash() {
    const m = /^#(config|system)=(.*)$/.exec(location.hash);
    if (!SCHEMA || !m || (m[1] === 'system') !== (MODE === 'sys')) return;
    const want = decodeURIComponent(m[2]);
    walk(cfg, { kind: 'reg', regPath: ROOT_REG }, [], (item, arr, ctx, parents) => {
      if ([...parents.map((p) => p.item.uid), item.uid].join(':') === want && (!sel || sel.item !== item)) {
        select(item, arr, ctx, parents);
        treeRows.get(item)?.scrollIntoView({ block: 'nearest' });
      }
    });
  }

  // an extension applied a new /hal/cfg.json (ctx.config.apply): show it, unless there are unsaved changes here
  window.addEventListener('dalhal-cfg-applied', () => {
    if (!SCHEMA || MODE !== 'hal') return;
    if (JSON.stringify(cfg) === savedText) loadFromDevice(true);
    else status('the config on the device was changed by an extension: reload before you apply, or the change is overwritten', 'warn');
  });

  window.ConfigTab = {
    onShow: async (tab) => {
      if (SCHEMA) await setMode(tab === 'system' ? 'sys' : 'hal');
      openFromHash();
      if (SCHEMA) { await loadScripts(); validate(); }
    },
    /** the GPIOs the enabled items of the edited file use (also unsaved changes), for the pinout window:
        { file, map: Map(pin -> ['uid.field', ...]) }, null before a file is loaded */
    /** the /hal/cfg.json being edited (also unsaved, also while the System tab is shown), for the Scripts tab:
        { cfg, dirty }, null before it is loaded */
    halEdit: () => {
      if (!SCHEMA) return null;
      if (MODE === 'hal') return loadedOk ? { cfg, dirty: JSON.stringify(cfg) !== savedText } : null;
      const d = docs.hal;
      return d && d.loadedOk ? { cfg: d.cfg, dirty: docDirty(d) } : null;
    },
    pinUsage: () => {
      if (!SCHEMA || !loadedOk) return null;
      const map = new Map();
      for (const [pin, users] of pinUsers()) map.set(pin, users.map((u) => `${u.item.uid}.${u.name}`));
      return { file: `${CFG_DIR}/${CFG_FILE}`, map };
    },
    // for tests: the editor state and actions
    _state: () => ({ cfg, problems: problems.map((p) => ({ where: p.item ? [...(p.parents || []).map((x) => x.item.uid), p.item.uid].join(':') : '', field: p.field, msg: p.msg, level: p.level })) }),
    _apply: apply,
    _text: () => cfgText(),
    _select: (path) => { window.history.replaceState(null, '', (MODE === 'sys' ? '#system=' : '#config=') + path); openFromHash(); },
    _mode: () => MODE,
    _sel: () => sel && sel.item,
    _changed: () => changed({ tree: true, form: true }),
    _debug: () => { const d = defOf(sel.item, sel.ctx); return { mode: d.modes ? evalMode(sel.item, d) : null, conj: d.modes ? d.modes.map((m) => m.conjunctions.map((c) => c.name + (c.required ? '*' : '') + '=' + present(sel.item, fieldByName(d, c.name)))) : null, check: checkObject(sel.item, d, { uidPaths: new Set() }) }; },
  };
  init();
})();

# GUI extensions

An extension adds a tab to the DALHAL GUI without a firmware build. It is a folder in the LittleFS of the device:

```
/api/ext/<folder>/main.js      required, loaded at start
/api/ext/<folder>/...          its own files (images, css, more js)
```

Files in `/api/` are served at `/`, so `/api/ext/rego600/panel.png` is `http://<device>/ext/rego600/panel.png`.
The GUI (`ext-loader.js`) lists `/api/ext` when it starts and loads every `main.js`, in folder order.

- A folder whose name starts with `_` or `.` is skipped: rename `rego600` to `_rego600` to turn it off.
- Never loaded in `/failsafe/`, so a broken extension can not lock you out. `?noext` in the URL turns them off for
  one visit (`http://<device>/?noext`).
- An extension that throws while loading or in `init` is shown as an error message and skipped. The GUI and the
  other extensions keep working.
- `DalhalExt.list()` in the browser console shows what was found and its state.

The sources live in the repo under `APIFrontendFiles/ext/<name>/`, next to the GUI files but not built into the
firmware (`tools/gen_frontend.py` skips `ext/`); `tools/pack_fs_zips.py` packs each into `APIextensions/<name>.zip`. To install one, open the **Extensions** tab and drop the zip on it (or *choose zip…*), then *install*
and reload the page. The tab accepts three layouts:

| Zip content | Installed as |
|---|---|
| `<name>/main.js ...` (the repo zips; several folders = several extensions) | `/api/ext/<name>/` |
| `main.js ...` at the top | `/api/ext/<zip name>/` |
| `api/ext/<name>/main.js ...` (the full path) | `/api/ext/<name>/` |

Only folders with a `main.js` are installed, other files are left out. An extension with the same name is replaced as
a whole (its old files are removed first, also when it is off). The tab also lists the installed extensions with their
state, turns one off and on (the folder is renamed to and from `_<name>`), downloads one as `<name>.zip` and removes
one. Without the tab: make `/api/ext/` in the Files tab, select it and unpack the zip there with `⇪ unzip`.

After a change to an extension, build the zips again with `python tools/pack_fs_zips.py` (sorted entries and a fixed
time stamp, so a zip changes in git only when its files do).

## main.js

```js
DalhalExt.register({
  id: 'rego600',                        // [a-z0-9_-], the tab is #ext-<id>
  title: 'REGO600',                     // the tab text
  api: 1,                               // the extension API it is written for
  requires: { deviceType: 'REGO600' },  // optional: only when the running cfg has such a device
  async init(ctx) {
    ctx.addTab({ onShow: (page) => { /* build the page the first time */ } });
  },
});
```

An extension written for a newer API than the GUI has is refused with a message (update the firmware).

`requires` is set by the extension itself, the loader only checks it. When it is not met, `init` is not called:
the extension still gets its tab, greyed out, and the page says why (e.g. "the running cfg has no REGO600
device. Add one in Config, then reload the page."). Leave `requires` out for an extension that always starts.

## ctx

Use only `ctx` (and the shared GUI classes `ControlPanel`, `AppWindow`, `Modal`, `newEl`, `el`). The rest of the GUI
may change between firmware versions.

| member | what |
|---|---|
| `id`, `base` | the id, the URL folder of the files (`ext/<folder>/`) |
| `addTab({ tooltip, onShow(page) })` | a tab after the built in ones; `onShow` every time it is shown |
| `window(options)` | an `AppWindow` (movable, remembers its place) |
| `modal(options)` | a `Modal` |
| `send(cmd)` | sends a command, the answer goes to the console log (and to `onTag`) |
| `request(cmd, tag, timeoutMs)` | Promise of the answer text with that tag, not logged |
| `onTag(tag, fn(json, text))` | every chunked JSON answer with that tag |
| `onLog(fn(entry))` | every device message `{ level, source, msg }` |
| `onConnect(fn)`, `onDisconnect(fn)` | the WebSocket; `onConnect` is called at once when already connected |
| `devices(type)` | Promise of the running devices (`hal/config/list`), all or of one type |
| `loadCss(file)`, `loadScript(file)` | files of the extension (`loadScript` returns a Promise) |
| `fetch(file, opts)` | (API 3) Promise of a `Response` with a file of the extension (GET). Use it instead of `fetch(base + file)`: over Web Serial the page can not fetch, the file is read from the device |
| `notify(msg, type)` | a pop-up message: info, success, warning, error |
| `config.read()` | (API 2) Promise of the saved `/hal/cfg.json` (the array of root items) |
| `config.apply(cfg)` | (API 2) Promise of `{ ok, log }`: written to `cfg.new.json`, checked and loaded by the firmware (`hal/config/reload`), saved to `cfg.json` only when that worked, else the running config stays; `log` = the new firmware log lines. An open Config tab without unsaved changes loads it again |
| `config.format(cfg)` | (API 2) the text as the Config tab writes it |
| `fs.read(path, opts)`, `fs.readBytes(path, opts)` | (API 3) Promise of the file as text / `Uint8Array`; rejects when it is missing |
| `fs.write(path, data, opts)` | (API 3) write a file (text, `Uint8Array` or `Blob`); the folder must exist |
| `fs.list(path, opts)` | (API 3) Promise of the entries of a folder |
| `fs.mkdir(path, opts)` | (API 3) create a folder: `true`, `false` when it already exists |
| `fs.remove(path, opts)`, `fs.rename(from, to, opts)` | (API 3) delete a file or empty folder / rename or move |

`ctx.fs` uses the `fs/...` commands over the open WebSocket ([API.md](API.md#fs-files)), not HTTP; `opts.fs` is
`littlefs` (default) or `sd`.

`onTag`, `onLog`, `onConnect` and `onDisconnect` return a function that removes the listener again.

## Security

An extension runs with the same rights as the GUI: it can send every command and read and write every file of the
device. Install only your own extensions or ones you have read.

## pc_sim

The simulated LittleFS is the current directory of the sim. Put an extension in `<cwd>/api/ext/<name>/` and
open `http://127.0.0.1:82/`. pc_sim answers the `fs/...` commands (the Config and Files tabs, `ctx.config` and
`ctx.fs` work), the HTTP `/fs` for tools, and serves `/api/` overrides.

## Over the serial bridge

`tools/dalhal_serial_bridge.py <port>` ([API.md](API.md#the-serial-bridge-toolsdalhal_serial_bridgepy)) serves the
extensions straight from their sources in `APIFrontendFiles/ext/<name>/`: develop one against a real device,
edit and F5, no zip and no install. A repo folder is used before an installed one with the same name (also one that
is off on the device); extensions only on the device are loaded from it. `--device-ext` uses only the ones on the
device. The Extensions tab shows for each one where it was found and which copy runs.

## Over Web Serial

The GUI opened from disk talks to the serial port itself ([API.md](API.md#web-serial-no-bridge)). It loads only the
extensions installed on the device: `main.js`, `ctx.loadScript`, `ctx.loadCss` and `ctx.fetch` read the files from
`/api/ext/<name>/` over `fs/get` (scripts and CSS as `blob:` URLs). A plain `fetch(ctx.base + file)` does not work
there, and neither does a CSS `url()` to another file of the extension.

## Extensions in the repo

In `APIFrontendFiles/`, each with its zip in `APIextensions/`:

- `ext/fx`: write LED effects for an `FX_RP2040` (the FX language, [FX_EFFECTS.md](FX_EFFECTS.md)): editor
  with live compile, a preview of the tree in the browser, param sliders, send to the device, keep in cfg. Needs
  extension API 3 (`ctx.fs`).
- `ext/rego600`: the front panel of the REGO600 heat pump controller (buttons, encoder, LCD with
  CharLCDSim from the 80c552-sim project, no external library). Needs a `REGO600` device.
- `ext/rego600panel`: the screen, LEDs and buttons of the REGO600 front panel through a `REGO600_PANEL`
  device (the man in the middle, [REGO600_PANEL.md](REGO600_PANEL.md)). Cells not written since it started are
  dotted. Has its own copy of CharLCDSim, so it can be installed together with `rego600`.
- `ext/scheduler`: the schedules of the `SCHEDULER` devices as a list with on/off switches and an edit sheet,
  made for the phone as well (docs/SCHEDULER.md, GUI). Needs extension API 2. A cfg without a `SCHEDULER` gets one
  with the first schedule.
- `ext/script`: runtime JavaScript against the API, e.g. to test a `UART_BRIDGE` without an external
  program. Scripts are kept in `/api/ext/script/scripts/` (select, new, save, save as). A script is the body of
  an async function and gets `api` (cmd, send, request, read, write, devices, onTag, onLog, `ws(path)` for an
  own WebSocket such as `/uart/<uid>`, fs read/write/list), `log`, `hex`, `text`, `bytes`, `sleep` and the
  timer functions; see the top of its `main.js`. Run with Ctrl+Enter, save with Ctrl+S. A script with open
  sockets, timers or listeners runs until Stop, which closes them all. Examples: `scripts/api-example.js`,
  `scripts/uart-bridge.js`.

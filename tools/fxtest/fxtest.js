// Compares the JS FX VM (APIFrontendFiles/ext/fx/fxvm.js) with the firmware VM (fxrun, src/DALHAL/FX/fxvm.c) frame by frame,
// and compiles the .fxs files with APIFrontendFiles/ext/fx/fxc.js first.
//
//   node fxtest.js <fxrun executable> <file.fxs | file.fxb> ... [--n 100 --nc 16 --frames 60 --dt 20]
//
// For every file: compile (.fxs), load in both VMs, render the frames with the same T/DT/prev, compare the CRCs.
// Exit code 0 when everything is bit exact.
'use strict';
const fs = require('fs');
const path = require('path');
const os = require('os');
const { execFileSync } = require('child_process');
const FXVM = require('../../APIFrontendFiles/ext/fx/fxvm.js');
const FXC = require('../../APIFrontendFiles/ext/fx/fxc.js');

const args = process.argv.slice(2);
const opt = { n: 100, nc: 16, frames: 60, dt: 20 };
const files = [];
let exe = null;
for (let k = 0; k < args.length; k++) {
  if (args[k].startsWith('--')) opt[args[k].slice(2)] = Number(args[++k]);
  else if (!exe) exe = args[k];
  else files.push(args[k]);
}
if (!exe || !files.length) { console.error('usage: node fxtest.js <fxrun> <file.fxs|.fxb> ...'); process.exit(2); }

let bad = 0;
for (const file of files) {
  let bytes;
  if (file.endsWith('.fxs')) {
    const r = FXC.compile(fs.readFileSync(file, 'utf8'));
    if (!r.ok) { console.log(`${file}: compile error ${r.errors.map((e) => `${e.line}:${e.col} ${e.msg}`).join('; ')}`); bad++; continue; }
    bytes = r.bytes;
    const tmp = path.join(os.tmpdir(), `fxtest_${process.pid}.fxb`);
    fs.writeFileSync(tmp, bytes);
    bytes.tmp = tmp;
  } else {
    bytes = new Uint8Array(fs.readFileSync(file));
  }
  const fxbPath = bytes.tmp || file;
  let out;
  try { out = execFileSync(exe, [fxbPath, opt.n, opt.nc, opt.frames, opt.dt].map(String), { encoding: 'utf8' }); }
  catch (e) { out = e.stdout || ''; }   // exit code 1 = rejected, the reason is on stdout
  const c = out.trim().split(/\r?\n/);
  const L = FXVM.load(bytes, opt.n, opt.nc, { ptrSize: 8 });   // fxrun is a 64-bit PC build
  if (c[0].startsWith('load')) {
    const [, err, rec] = c[0].split(' ').map(Number);
    const same = !L.ok && L.err === err;
    console.log(`${file}: rejected by C (check ${err}, record ${rec}), JS ${L.ok ? 'loaded it' : `check ${L.err}, record ${L.record}`} ${same ? 'OK' : 'DIFFERENT'}`);
    if (!same) bad++;
    continue;
  }
  if (!L.ok) { console.log(`${file}: C loaded it, JS: ${L.msg}`); bad++; continue; }
  const P = L.prog;
  const nb = opt.n * opt.nc * 3;
  const rgb = [new Uint8Array(nb), new Uint8Array(nb)];
  let cur = 0, diff = 0;
  for (let k = 0; k < opt.frames; k++) {
    FXVM.render(P, opt.n, opt.nc, k * opt.dt, k ? opt.dt : 0, rgb[cur ^ 1], rgb[cur]);
    const crc = FXVM.crc32(rgb[cur]).toString(16).toUpperCase().padStart(8, '0');
    const want = c[k + 1].split(' ')[1];
    if (crc !== want) { if (!diff) console.log(`${file}: frame ${k} differs: JS ${crc}, C ${want}`); diff++; }
    cur ^= 1;
  }
  const [, name, alloc] = c[0].split(' ');
  console.log(`${file}: ${name}, ${bytes.length} B, alloc C ${alloc} / JS ${P.allocSize}, ${opt.frames} frames ${diff ? `${diff} DIFFERENT` : 'bit exact'}`
    + (String(P.allocSize) !== alloc ? ' (alloc differs)' : ''));
  if (diff || String(P.allocSize) !== alloc) bad++;
  if (bytes.tmp) fs.unlinkSync(bytes.tmp);
}
console.log(bad ? `${bad} FAILED` : 'all OK');
process.exit(bad ? 1 : 0);

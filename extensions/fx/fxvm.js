// FX VM in JavaScript: the verifier and preview of the FX extension (docs/FX_VM_SPEC.md). A port of
// src/DALHAL/FX/fxvm.c: the same op table, the same checks when loading (section 6) and the same integer results,
// so the preview in the browser shows the bits the RP2040 shows. tools/fxtest compares the two frame by frame.
//
//   FXVM.OPS                    [{ index, name, sig, flags, arity, fp }] (null = reserved), index = opcode
//   FXVM.byName[name]           the op
//   FXVM.opHash()               FNV-1a over (index u8, fp u16 LE) of every real op, as the firmware PING
//   FXVM.crc32(bytes)           IEEE CRC-32
//   FXVM.load(bytes, N, NC, { maxAlloc, ptrSize })  -> { ok, prog } or { ok: false, err, record, msg }
//   FXVM.render(prog, N, NC, T, DT, prev, rgb)      one frame into rgb (N * NC * 3 bytes, channel by channel)
//   FXVM.paramSet(prog, index, value)               clamped to the range, returns the value
(function (root) {
  'use strict';

  // the lookup tables: copied from src/DALHAL/FX/fxvm_tables.h (data, not formulas: the same bits as the C code)
  const SIN8 = [
    128, 131, 134, 137, 140, 143, 146, 149, 152, 155, 158, 162, 165, 167, 170, 173, 176, 179, 182, 185, 188, 190, 193, 196, 198, 201, 203, 206, 208, 211, 213, 215,
    218, 220, 222, 224, 226, 228, 230, 232, 234, 235, 237, 238, 240, 241, 243, 244, 245, 246, 248, 249, 250, 250, 251, 252, 253, 253, 254, 254, 254, 255, 255, 255,
    255, 255, 255, 255, 254, 254, 254, 253, 253, 252, 251, 250, 250, 249, 248, 246, 245, 244, 243, 241, 240, 238, 237, 235, 234, 232, 230, 228, 226, 224, 222, 220,
    218, 215, 213, 211, 208, 206, 203, 201, 198, 196, 193, 190, 188, 185, 182, 179, 176, 173, 170, 167, 165, 162, 158, 155, 152, 149, 146, 143, 140, 137, 134, 131,
    128, 124, 121, 118, 115, 112, 109, 106, 103, 100, 97, 93, 90, 88, 85, 82, 79, 76, 73, 70, 67, 65, 62, 59, 57, 54, 52, 49, 47, 44, 42, 40,
    37, 35, 33, 31, 29, 27, 25, 23, 21, 20, 18, 17, 15, 14, 12, 11, 10, 9, 7, 6, 5, 5, 4, 3, 2, 2, 1, 1, 1, 0, 0, 0,
    0, 0, 0, 0, 1, 1, 1, 2, 2, 3, 4, 5, 5, 6, 7, 9, 10, 11, 12, 14, 15, 17, 18, 20, 21, 23, 25, 27, 29, 31, 33, 35,
    37, 40, 42, 44, 47, 49, 52, 54, 57, 59, 62, 65, 67, 70, 73, 76, 79, 82, 85, 88, 90, 93, 97, 100, 103, 106, 109, 112, 115, 118, 121, 124,
  ];
  const SIN16 = [
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793, 12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956, 30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285, 32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571, 30273, 29956, 29621, 29268, 28898, 28510, 28105, 27683, 27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
    23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151, 15446, 14732, 14010, 13279, 12539, 11793, 11039, 10278, 9512, 8739, 7962, 7179, 6393, 5602, 4808, 4011, 3212, 2410, 1608, 804,
    0, -804, -1608, -2410, -3212, -4011, -4808, -5602, -6393, -7179, -7962, -8739, -9512, -10278, -11039, -11793, -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159, -20787, -21403, -22005, -22594,
    -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790, -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956, -30273, -30571, -30852, -31113, -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
    -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285, -32137, -31971, -31785, -31580, -31356, -31113, -30852, -30571, -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683, -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731,
    -23170, -22594, -22005, -21403, -20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279, -12539, -11793, -11039, -10278, -9512, -8739, -7962, -7179, -6393, -5602, -4808, -4011, -3212, -2410, -1608, -804,
  ];
  const GAMMA8 = [
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 5, 6, 6, 6, 6, 7,
    7, 7, 8, 8, 8, 9, 9, 9, 10, 10, 10, 11, 11, 11, 12, 12, 13, 13, 13, 14, 14, 15, 15, 16, 16, 17, 17, 18, 18, 19, 19, 20,
    20, 21, 21, 22, 22, 23, 24, 24, 25, 25, 26, 27, 27, 28, 29, 29, 30, 31, 31, 32, 33, 34, 34, 35, 36, 37, 38, 38, 39, 40, 41, 42,
    42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 68, 69, 70, 71, 72, 73, 75,
    76, 77, 78, 80, 81, 82, 84, 85, 86, 88, 89, 90, 92, 93, 94, 96, 97, 99, 100, 102, 103, 105, 106, 108, 109, 111, 112, 114, 115, 117, 119, 120,
    122, 124, 125, 127, 129, 130, 132, 134, 136, 137, 139, 141, 143, 145, 146, 148, 150, 152, 154, 156, 158, 160, 162, 164, 166, 168, 170, 172, 174, 176, 178, 180,
    182, 184, 186, 188, 191, 193, 195, 197, 199, 202, 204, 206, 209, 211, 213, 215, 218, 220, 223, 225, 227, 230, 232, 235, 237, 240, 242, 245, 247, 250, 252, 255,
  ];

  const PURE = 1, STATEFUL = 2, ARRAY = 4;
  const HEADER = 40, VERSION = 1, FIRST_FREE = 11, RUNTIME_SLOTS = 7, MAX_ARRAYS = 32, NAME_MAX = 31;
  const SLOT = { I: 0, N: 1, C: 2, NC: 3, T: 4, DT: 5, F: 6, R: 7, G: 8, B: 9, W: 10 };
  const ERR = ['', 'header', 'opCount', 'used op', 'array', 'memory', 'slot', 'names', 'instruction', 'CRC', 'size'];

  // ---- the op table (FX_VM_SPEC.md 7, the same as fxvm.c) ----
  const P = PURE, ST = STATEFUL, AR = ARRAY;
  const TABLE = [
    [1, 'mov', 'i=i', P], [2, 'add', 'i=ii', P], [3, 'sub', 'i=ii', P], [4, 'mul', 'i=ii', P],
    [5, 'div', 'i=ii', P], [6, 'mod', 'i=ii', P], [7, 'neg', 'i=i', P], [8, 'abs', 'i=i', P],
    [9, 'min', 'i=ii', P], [10, 'max', 'i=ii', P], [11, 'clamp', 'i=iii', P], [12, 'select', 'i=iii', P],
    [13, 'lt', 'i=ii', P], [14, 'le', 'i=ii', P], [15, 'gt', 'i=ii', P], [16, 'ge', 'i=ii', P],
    [17, 'eq', 'i=ii', P], [18, 'ne', 'i=ii', P], [19, 'and', 'i=ii', P], [20, 'or', 'i=ii', P],
    [21, 'xor', 'i=ii', P], [22, 'not', 'i=i', P], [23, 'shl', 'i=ii', P], [24, 'shr', 'i=ii', P],
    [25, 'shru', 'i=ii', P], [26, 'mulshr', 'i=iic', P], [27, 'ldi', 'i=c', P],
    [32, 'sin8', 'i=i', P], [33, 'cos8', 'i=i', P], [34, 'sin16', 'i=i', P], [35, 'cos16', 'i=i', P],
    [36, 'tri8', 'i=i', P], [37, 'quad8', 'i=i', P], [38, 'cubic8', 'i=i', P], [39, 'scale8', 'i=ii', P],
    [40, 'scale16', 'i=ii', P], [41, 'lerp8', 'i=iii', P], [42, 'qadd8', 'i=ii', P], [43, 'qsub8', 'i=ii', P],
    [44, 'sqrt16', 'i=i', P], [45, 'beat8', 'i=ii', P], [46, 'beat16', 'i=ii', P],
    [64, 'hsv', 'iii=iii', P], [65, 'hsv16', 'iii=iii', P], [66, 'wheel', 'iii=i', P],
    [67, 'blend', 'iii=iiiiiii', P], [68, 'pack', 'i=iii', P], [69, 'unpack', 'iii=i', P],
    [70, 'gamma8', 'i=i', P], [71, 'prev', 'iiii=i', ST],
    [96, 'random8', 'i=', ST], [97, 'random16', 'i=', ST], [98, 'randrange', 'i=ii', ST],
    [99, 'hash', 'i=ii', P], [100, 'noise8', 'i=ii', P],
    [128, 'rd', 'i=ai', ST | AR], [129, 'wr', '=aii', ST | AR], [130, 'rdw', 'i=ai', ST | AR],
    [131, 'wrw', '=aii', ST | AR], [132, 'fill', '=ai', ST | AR], [133, 'shift', '=ai', ST | AR],
    [134, 'len', 'i=a', P | AR],
  ];
  const OP_COUNT = 135;

  function fnv1a(h, bytes) {
    for (const b of bytes) { h ^= b; h = Math.imul(h, 16777619) >>> 0; }
    return h >>> 0;
  }
  const ascii = (s) => Array.from(s, (ch) => ch.charCodeAt(0));
  function opFp(name, sig) {
    const h = fnv1a(fnv1a(2166136261, ascii(name).concat([0])), ascii(sig));
    return ((h >>> 16) ^ (h & 0xFFFF)) >>> 0;
  }

  const OPS = new Array(OP_COUNT).fill(null);
  const byName = {};
  for (const [index, name, sig, flags] of TABLE) {
    const outs = sig.indexOf('=');
    const op = { index, name, sig, flags, arity: sig.length - 1, fp: opFp(name, sig),
      written: sig.slice(0, outs), read: sig.slice(outs + 1) };
    OPS[index] = op;
    byName[name] = op;
  }
  function opHash() {
    let h = 2166136261;
    for (const op of OPS) if (op) h = fnv1a(h, [op.index, op.fp & 255, op.fp >>> 8]);
    return h >>> 0;
  }

  // ---- CRC-32 (IEEE) ----
  const CRC_T = (() => {
    const t = new Uint32Array(256);
    for (let n = 0; n < 256; n++) { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[n] = c >>> 0; }
    return t;
  })();
  function crc32(bytes, crc = 0) {
    crc = ~crc >>> 0;
    for (let i = 0; i < bytes.length; i++) crc = (CRC_T[(crc ^ bytes[i]) & 255] ^ (crc >>> 8)) >>> 0;
    return ~crc >>> 0;
  }

  // ---- integer helpers (the C semantics on int32 / uint32) ----
  const scale8 = (i, s) => ((i & 255) * (1 + (s & 255))) >>> 8;
  const tri8 = (x) => { x &= 255; if (x & 0x80) x = 255 - x; return x << 1; };
  function ease8Quad(i) {
    let j = i & 255;
    if (j & 0x80) j = 255 - j;
    let jj2 = scale8(j, j) << 1;
    if (i & 0x80) jj2 = 255 - jj2;
    return jj2 & 255;
  }
  function ease8Cubic(i) {
    i &= 255;
    const ii = scale8(i, i), iii = scale8(ii, i);
    const r1 = (3 * ii - 2 * iii) & 0xFFFF;
    return (r1 & 0x100) ? 255 : (r1 & 255);
  }
  const floorDiv256 = (d) => (d < 0 ? -((-d + 255) >> 8) : (d >> 8));
  function sin16(x) {
    const idx = (x >>> 8) & 255, f = x & 255;
    const a = SIN16[idx], b = SIN16[(idx + 1) & 255];
    return a + floorDiv256((b - a) * f);
  }
  function lerp8(a, b, f) {
    a &= 255; b &= 255; f &= 255;
    return a + floorDiv256((b - a) * f);
  }
  function isqrt32(x) {
    let r = 0, bit = 1 << 30;
    while (bit > x) bit >>>= 2;
    while (bit) {
      if (x >= r + bit) { x -= r + bit; r = (r >>> 1) + bit; } else r >>>= 1;
      bit >>>= 2;
    }
    return r;
  }
  // trunc(t * speed / 1000) & mask with the 64-bit product of the C code
  function beat(t, speed, mask) {
    const p = t * speed;
    let q;
    if (Math.abs(p) < 9e15) {
      q = Math.trunc(p / 1000);
      const r = p - q * 1000;   // exact: correct a rounding of the division
      if (p >= 0 && r < 0) q -= 1; else if (p >= 0 && r >= 1000) q += 1;
      else if (p < 0 && r > 0) q += 1; else if (p < 0 && r <= -1000) q -= 1;
      return (q & mask) >>> 0;
    }
    return Number((BigInt(t) * BigInt(speed) / 1000n) & BigInt(mask));
  }
  function mulshr(a, b, k) {
    k &= 63;
    const p = a * b;
    if (Math.abs(p) < 9e15) return Math.floor(p / 2 ** k) | 0;   // arithmetic shift = floor, then wraps to int32
    return Number(BigInt.asIntN(32, (BigInt(a) * BigInt(b)) >> BigInt(k)));
  }
  function hsv16(h, sat, v) {
    const h6 = (h & 0xFFFF) * 6, sector = h6 >>> 16, f = (h6 >>> 8) & 0xFF;
    const p = Math.floor(v * (255 - sat) / 255);
    const q = Math.floor(v * (255 - Math.floor(sat * f / 255)) / 255);
    const t = Math.floor(v * (255 - Math.floor(sat * (255 - f) / 255)) / 255);
    switch (sector) {
      case 0: return [v, t, p];
      case 1: return [q, v, p];
      case 2: return [p, v, t];
      case 3: return [p, q, v];
      case 4: return [t, p, v];
      default: return [v, p, q];
    }
  }
  function wheel(x) {
    x = 255 - (x & 255);
    if (x < 85) return [255 - x * 3, 0, x * 3];
    if (x < 170) { x -= 85; return [0, x * 3, 255 - x * 3]; }
    x -= 170; return [x * 3, 255 - x * 3, 0];
  }
  function mix32(x) {   // lowbias32
    x = (x ^ (x >>> 16)) >>> 0; x = Math.imul(x, 0x7FEB352D) >>> 0;
    x = (x ^ (x >>> 15)) >>> 0; x = Math.imul(x, 0x846CA68B | 0) >>> 0;
    return (x ^ (x >>> 16)) >>> 0;
  }
  const smooth8 = (f) => Math.floor(f * f * (768 - 2 * f) / 65536);
  const nv = (a, b) => mix32((Math.imul(a, 0x8DA6B343 | 0) ^ Math.imul(b, 0xD8163841 | 0)) >>> 0) & 255;
  function noise8(x, y) {
    const cx = (x >> 8) >>> 0, cy = (y >> 8) >>> 0;
    const fx = smooth8(x & 255), fy = smooth8(y & 255);
    const cx1 = (cx + 1) >>> 0, cy1 = (cy + 1) >>> 0;
    const top = lerp8(nv(cx, cy), nv(cx1, cy), fx);
    const bot = lerp8(nv(cx, cy1), nv(cx1, cy1), fx);
    return lerp8(top, bot, fy);
  }
  function rngNext(P) {
    let x = P.rng;
    x = (x ^ (x << 13)) >>> 0; x = (x ^ (x >>> 17)) >>> 0; x = (x ^ (x << 5)) >>> 0;
    P.rng = x;
    return x;
  }
  const wrapIdx = (i, len) => { const m = i % len; return m < 0 ? m + len : m; };

  // ---- the ops: factory(prog, operands in signature order) -> step function ----
  // pure ops also run at compile time (constant folding in fxc.js) through FXVM.evalPure
  const PURE_FN = {
    mov: (a) => [a],
    ldi: (c) => [c],
    add: (a, b) => [(a + b) | 0],
    sub: (a, b) => [(a - b) | 0],
    mul: (a, b) => [Math.imul(a, b)],
    div: (a, b) => [b === 0 ? 0 : b === -1 ? (-a) | 0 : (a / b) | 0],
    mod: (a, b) => [(b === 0 || b === -1) ? 0 : (a % b) | 0],
    neg: (a) => [(-a) | 0],
    abs: (a) => [a < 0 ? (-a) | 0 : a],
    min: (a, b) => [a < b ? a : b],
    max: (a, b) => [a > b ? a : b],
    clamp: (x, lo, hi) => [x < lo ? lo : x > hi ? hi : x],
    select: (c, a, b) => [c ? a : b],
    lt: (a, b) => [a < b ? 1 : 0], le: (a, b) => [a <= b ? 1 : 0], gt: (a, b) => [a > b ? 1 : 0],
    ge: (a, b) => [a >= b ? 1 : 0], eq: (a, b) => [a === b ? 1 : 0], ne: (a, b) => [a !== b ? 1 : 0],
    and: (a, b) => [a & b], or: (a, b) => [a | b], xor: (a, b) => [a ^ b], not: (a) => [~a],
    shl: (a, k) => [a << (k & 31)],
    shr: (a, k) => [a >> (k & 31)],
    shru: (a, k) => [(a >>> (k & 31)) | 0],
    mulshr: (a, b, k) => [mulshr(a, b, k)],
    sin8: (x) => [SIN8[x & 255]],
    cos8: (x) => [SIN8[(x + 64) & 255]],
    sin16: (x) => [sin16(x >>> 0)],
    cos16: (x) => [sin16(((x >>> 0) + 16384) >>> 0)],
    tri8: (x) => [tri8(x)],
    quad8: (x) => [ease8Quad(tri8(x))],
    cubic8: (x) => [ease8Cubic(tri8(x))],
    scale8: (i, s) => [scale8(i, s)],
    scale16: (i, s) => [((i & 0xFFFF) * (1 + (s & 0xFFFF))) >>> 16],
    lerp8: (a, b, f) => [lerp8(a, b, f)],
    qadd8: (a, b) => { const v = (a & 255) + (b & 255); return [v > 255 ? 255 : v]; },
    qsub8: (a, b) => { const v = (a & 255) - (b & 255); return [v < 0 ? 0 : v]; },
    sqrt16: (x) => [x <= 0 ? 0 : isqrt32(x)],
    beat8: (t, s) => [beat(t, s, 0xFF)],
    beat16: (t, s) => [beat(t, s, 0xFFFF)],
    hsv: (h, s, v) => hsv16((h & 255) << 8, s & 255, v & 255),
    hsv16: (h, s, v) => hsv16(h >>> 0, s & 255, v & 255),
    wheel: (x) => wheel(x),
    blend: (r1, g1, b1, r2, g2, b2, f) => [lerp8(r1, r2, f), lerp8(g1, g2, f), lerp8(b1, b2, f)],
    pack: (r, g, b) => [((r & 255) << 16) | ((g & 255) << 8) | (b & 255)],
    unpack: (v) => [(v >> 16) & 255, (v >> 8) & 255, v & 255],
    gamma8: (x) => [GAMMA8[x & 255]],
    hash: (x, seed) => [mix32((x ^ Math.imul(seed, 0x9E3779B9 | 0)) >>> 0) & 0xFFFF],
    noise8: (x, y) => [noise8(x, y)],
  };

  function makeStep(P, op, o) {
    const S = P.S;
    const f = PURE_FN[op.name];
    if (f) {   // generic pure op: outputs first in o, then the reads
      const nw = op.written.length, nr = op.read.length;
      // the common shapes without an array for the result (speed of the preview)
      if (nw === 1 && nr === 2 && op.read === 'ii') { const x = o[0], a = o[1], b = o[2]; return () => { S[x] = f(S[a], S[b])[0]; }; }
      return () => {
        const args = new Array(nr);
        for (let k = 0; k < nr; k++) args[k] = op.read[k] === 'c' ? o[nw + k] : S[o[nw + k]];
        const r = f.apply(null, args);
        for (let k = 0; k < nw; k++) S[o[k]] = r[k];
      };
    }
    switch (op.name) {
      case 'prev': return () => {
        const idx = S[o[4]];
        let r = 0, g = 0, b = 0;
        if (P.prev && idx >= 0 && idx < P.prevCount) { r = P.prev[idx * 3]; g = P.prev[idx * 3 + 1]; b = P.prev[idx * 3 + 2]; }
        S[o[0]] = r; S[o[1]] = g; S[o[2]] = b; S[o[3]] = 0;
      };
      case 'random8': return () => { S[o[0]] = rngNext(P) >>> 24; };
      case 'random16': return () => { S[o[0]] = rngNext(P) >>> 16; };
      case 'randrange': return () => {
        const lo = S[o[1]], hi = S[o[2]], r = rngNext(P) >>> 16;
        S[o[0]] = hi > lo ? (lo + Math.floor(r * ((hi - lo) >>> 0) / 65536)) | 0 : lo;
      };
      case 'rd': return () => { const a = o[1], i = S[o[2]]; S[o[0]] = (i >= 0 && i < a.len) ? a.data[i] : 0; };
      case 'wr': return () => { const a = o[0], i = S[o[1]]; if (i >= 0 && i < a.len) a.data[i] = S[o[2]]; };
      case 'rdw': return () => { const a = o[1]; S[o[0]] = a.data[wrapIdx(S[o[2]], a.len)]; };
      case 'wrw': return () => { const a = o[0]; a.data[wrapIdx(S[o[1]], a.len)] = S[o[2]]; };
      case 'fill': return () => { o[0].data.fill(S[o[1]]); };
      case 'shift': return () => {
        const a = o[0], d = a.data, n = a.len, k = S[o[1]];
        if (k > 0) { for (let i = n - 1; i >= 0; i--) d[i] = i >= k ? d[i - k] : 0; }
        else if (k < 0) { const uk = -k; for (let i = 0; i < n; i++) d[i] = (uk < n && i < n - uk) ? d[i + uk] : 0; }
      };
      case 'len': return () => { S[o[0]] = o[1].len; };
    }
    throw new Error('no implementation for ' + op.name);
  }

  // ---- loader: the checks of FX_VM_SPEC.md section 6, in order ----
  const r16 = (b, o) => b[o] | (b[o + 1] << 8);
  const r32 = (b, o) => (r16(b, o) | (r16(b, o + 2) << 16)) >>> 0;
  const i32 = (b, o) => r32(b, o) | 0;
  const align8 = (v) => (v + 7) & ~7;
  const esize = (t) => (t === 0 ? 1 : t === 1 ? 2 : 4);
  const TYPED = [Uint8Array, Uint16Array, Int32Array];

  function load(bytes, N, NC, opt = {}) {
    const maxAlloc = opt.maxAlloc || 48 * 1024, ptr = opt.ptrSize || 4;   // the RP2040 (48 KB, 32 bit)
    const fail = (err, record = 0) => ({ ok: false, err, record, msg: `check ${err} (${ERR[err] || '?'}), record ${record}` });
    const b = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
    if (b.length < HEADER) return fail(10, b.length);
    if (b[0] !== 0x46 || b[1] !== 0x58 || b[2] !== 0x42 || b[3] !== 0 || b[4] !== VERSION || r16(b, 6) < HEADER) return fail(1);
    const h = { flags: b[5], headerSize: r16(b, 6), opCount: r16(b, 8), iSlots: r16(b, 10), nArr: b[12], nUsed: b[13],
      nConst: r16(b, 14), nParam: b[16], minLeds: b[17], nFrame: r16(b, 18), nPixel: r16(b, 20), nameBytes: r16(b, 22),
      codeBytes: r32(b, 24), dataBytes: r32(b, 28), crc: r32(b, 36) };
    if (h.opCount > OP_COUNT) return fail(2);
    if (h.nArr > MAX_ARRAYS) return fail(4, MAX_ARRAYS);
    if (h.iSlots < FIRST_FREE) return fail(6, 0xFFFF);
    const total = h.headerSize + 4 * h.nUsed + 6 * h.nArr + 6 * h.nConst + 14 * h.nParam + h.nameBytes + h.codeBytes + h.dataBytes;
    let o = h.headerSize;
    const need = (n) => o + n <= b.length;
    // used ops
    const used = new Map();
    for (let k = 0; k < h.nUsed; k++) {
      if (!need(4)) return fail(10, b.length);
      const op = b[o], arity = b[o + 1], fp = r16(b, o + 2); o += 4;
      const d = OPS[op];
      if (op >= h.opCount || !d || arity !== d.arity || fp !== d.fp) return fail(3, k);
      used.set(op, arity);
    }
    // arrays
    const arr = [];
    for (let k = 0; k < h.nArr; k++) {
      if (!need(6)) return fail(10, b.length);
      const type = b[o], flags = b[o + 1], lenMul = r16(b, o + 2), lenAdd = r16(b, o + 4); o += 6;
      if (type > 2 || ((flags & 1) && lenMul !== 0)) return fail(4, k);
      const len = lenMul * N * NC + lenAdd;
      if (len === 0 || len > 65536) return fail(4, k);
      arr.push({ type, flags, len });
    }
    // check 5: the one allocation (the same layout as alloc_prog in fxvm.c)
    if (N < h.minLeds || N < 1 || NC < 1) return fail(5);
    const nInstr = h.nFrame + h.nPixel;
    if (h.codeBytes < 2 * nInstr || (h.codeBytes & 1)) return fail(8);
    const nCells = nInstr + (h.codeBytes - 2 * nInstr) / 2 + 2;
    const progSize = ptr === 4 ? 48 : 80, arrSize = ptr === 4 ? 12 : 16, parSize = ptr === 4 ? 20 : 24;
    let size = align8(progSize) + align8(h.iSlots * 4) + align8(h.nArr * arrSize) + align8(h.nParam * parSize)
      + align8(h.nameBytes + 1) + nCells * ptr;
    let dataNeed = 0;
    for (const a of arr) { size = align8(size) + a.len * esize(a.type); if (a.flags & 1) dataNeed += a.len * esize(a.type); }
    size = align8(size);
    if (size > maxAlloc) return { ...fail(5), allocSize: size, maxAlloc };
    if (dataNeed !== h.dataBytes) return fail(4, h.nArr);

    const P = { name: '', flags: h.flags, nSlots: h.iSlots, S: new Int32Array(h.iSlots), arrays: [], params: [],
      frame: [], pixel: [], rng: 0x2545F491, prev: null, prevCount: 0, allocSize: size, header: h };
    for (const a of arr) P.arrays.push({ type: a.type, len: a.len, data: new TYPED[a.type](a.len), flags: a.flags });
    // constants and params (check 6)
    for (let k = 0; k < h.nConst; k++) {
      if (!need(6)) return fail(10, b.length);
      const slot = r16(b, o);
      if (slot < FIRST_FREE || slot >= h.iSlots) return fail(6, k);
      P.S[slot] = i32(b, o + 2); o += 6;
    }
    for (let k = 0; k < h.nParam; k++) {
      if (!need(14)) return fail(10, b.length);
      const slot = r16(b, o), def = i32(b, o + 2), mn = i32(b, o + 6), mx = i32(b, o + 10); o += 14;
      if (slot < FIRST_FREE || slot >= h.iSlots || mn > mx || def < mn || def > mx) return fail(6, h.nConst + k);
      P.params.push({ slot, def, min: mn, max: mx, name: '' });
      P.S[slot] = def;
    }
    // names (check 7)
    if (h.nameBytes === 0) return fail(7, 0);
    if (!need(h.nameBytes)) return fail(10, b.length);
    const names = [];
    for (let end = o + h.nameBytes; o < end;) {
      const len = b[o++];
      if (len < 1 || len > NAME_MAX || names.length >= 1 + h.nParam || o + len > end) return fail(7, names.length);
      let s = '';
      for (let k = 0; k < len; k++) {
        const c = b[o++];
        if (!((c >= 97 && c <= 122) || (c >= 65 && c <= 90) || (c >= 48 && c <= 57) || c === 95)) return fail(7, names.length);
        s += String.fromCharCode(c);
      }
      names.push(s);
    }
    if (names.length !== 1 + h.nParam) return fail(7, names.length);
    P.name = names[0];
    P.params.forEach((p, k) => { p.name = names[k + 1]; });
    // code (check 8)
    const codeEnd = o + h.codeBytes;
    for (let k = 0; k < nInstr; k++) {
      if (o + 2 > codeEnd) return fail(8, k);
      const op = b[o], n = b[o + 1];
      if (!used.has(op) || n !== used.get(op)) return fail(8, k);
      if (o + 2 + 2 * n > codeEnd) return fail(8, k);
      const d = OPS[op];
      const operands = [];
      let written = true, si = 0;
      for (let j = 0; j < n; j++, si++) {
        if (d.sig[si] === '=') { written = false; si++; }
        const v = r16(b, o + 2 + 2 * j);
        const kind = d.sig[si];
        if (kind === 'i') { if (v >= h.iSlots || (written && v < RUNTIME_SLOTS)) return fail(8, k); operands.push(v); }
        else if (kind === 'a') { if (v >= h.nArr) return fail(8, k); operands.push(P.arrays[v]); }
        else operands.push(v);
      }
      o += 2 + 2 * n;
      (k < h.nFrame ? P.frame : P.pixel).push(makeStep(P, d, operands));
    }
    if (o !== codeEnd) return fail(8, nInstr);
    // data
    if (!need(h.dataBytes)) return fail(10, b.length);
    for (const a of P.arrays) {
      if (!(a.flags & 1)) continue;
      const nb = a.len * esize(a.type);
      new Uint8Array(a.data.buffer).set(b.subarray(o, o + nb));   // little-endian, as the firmware
      o += nb;
    }
    if (o !== total || b.length !== total) return fail(10, b.length);
    // check 9
    if (crc32(b.subarray(h.headerSize)) !== h.crc) return fail(9);   // the sections, not the header
    P.fileCrc = crc32(b);
    return { ok: true, prog: P };
  }

  function render(P, N, NC, T, DT, prev, rgb) {
    const S = P.S;
    P.prev = prev; P.prevCount = N * NC;
    S[SLOT.N] = N; S[SLOT.NC] = NC; S[SLOT.T] = T; S[SLOT.DT] = DT; S[SLOT.I] = 0; S[SLOT.C] = 0;
    for (const f of P.frame) f();
    const reverse = (P.flags & 2) !== 0, px = P.pixel, np = px.length;
    const clamp = (x) => (x < 0 ? 0 : x > 255 ? 255 : x);
    for (let c = 0; c < NC; c++) {
      S[SLOT.C] = c;
      for (let k = 0; k < N; k++) {
        const i = reverse ? N - 1 - k : k;
        S[SLOT.I] = i;
        S[SLOT.R] = S[SLOT.G] = S[SLOT.B] = S[SLOT.W] = 0;
        for (let j = 0; j < np; j++) px[j]();
        const q = (c * N + i) * 3;
        rgb[q] = clamp(S[SLOT.R]); rgb[q + 1] = clamp(S[SLOT.G]); rgb[q + 2] = clamp(S[SLOT.B]);
      }
    }
    S[SLOT.F] = (S[SLOT.F] + 1) | 0;
  }

  function paramSet(P, index, v) {
    const d = P.params[index];
    if (!d) return 0;
    v = Math.max(d.min, Math.min(d.max, v | 0));
    P.S[d.slot] = v;
    return v;
  }

  /** a pure op on constants (the compiler folds them): the results, or null when the op is not pure */
  function evalPure(name, args) {
    const f = PURE_FN[name];
    return f && (byName[name].flags & PURE) && !(byName[name].flags & ARRAY) ? f.apply(null, args) : null;
  }

  const api = { OPS, byName, OP_COUNT, SLOT, HEADER, VERSION, FIRST_FREE, RUNTIME_SLOTS, MAX_ARRAYS, NAME_MAX,
    PURE, STATEFUL, ARRAY, ERR, opFp, opHash, crc32, load, render, paramSet, evalPure };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.FXVM = api;
})(typeof window !== 'undefined' ? window : globalThis);

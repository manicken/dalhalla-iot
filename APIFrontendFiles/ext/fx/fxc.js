// FX compiler: effect source (.fxs) -> FXB (docs/FX_VM_SPEC.md 4, the language in section 8). Needs fxvm.js (the op
// table and the pure ops, used for constant folding).
//
//   FXC.compile(source) -> { ok, bytes, info, warnings } or { ok: false, errors: [{ line, col, msg }] }
//
// A source:
//   fx rainbow                              the effect name ([A-Za-z0-9_], 1..31)
//   param speed = 2000 [10..65535]          a param: default and range (set from the GUI, cfg, commands)
//   const K = 40                            a name for a number (no slot)
//   state heat : u8[leds]                   an array: u8 / u16 / i32, length N, leds (one per LED over all
//   state pal : u8[4] = { 1, 2, 3, 4 }        channels), or k * leds + m; initial data only with a fixed length
//   order reverse                           the pixel pass runs from n-1 down to 0 (state moving up in place)
//   frame { ... }                           once per frame
//   pixel { ... }                           once per LED: i, c, led (= c * n + i) in, r g b w out
//
// Statements: x = e; x += e (and -= *= /= %= &= |= ^= <<= >>=); a, b, c = f(...) for ops with several results
// (_ drops one); arr[k] = e; f(...) for ops without a result (wr, wrw, fill, shift).
// Expressions: numbers (also 0x..), names, + - * / % << >> >>> & | ^ ~ ! < <= > >= == != && || ?: and every op of
// the table as a function (sin8(x), beat16(t, speed), heat[k] = rd(heat, k)). && || ?: evaluate both sides
// (select). Variables keep their value from frame to frame; they start at 0.
(function (root) {
  'use strict';
  const FXVM = root.FXVM || (typeof require !== 'undefined' ? require('./fxvm.js') : null);
  const { SLOT, byName, PURE, ARRAY } = FXVM;

  class CompileError extends Error {
    constructor(msg, pos) { super(msg); this.pos = pos || { line: 1, col: 1 }; }
  }

  // ---- lexer ----
  const PUNCT = ['>>>', '<<=', '>>=', '==', '!=', '<=', '>=', '&&', '||', '<<', '>>', '+=', '-=', '*=', '/=', '%=',
    '&=', '|=', '^=', '..', '+', '-', '*', '/', '%', '&', '|', '^', '~', '!', '<', '>', '=', '?', ':', ',', '(', ')',
    '[', ']', '{', '}', ';'];
  function lex(src) {
    const toks = [];
    let line = 1, col = 1, i = 0, depth = 0;
    const adv = (n) => { for (let k = 0; k < n; k++) { if (src[i] === '\n') { line++; col = 1; } else col++; i++; } };
    while (i < src.length) {
      const ch = src[i];
      if (ch === '\n') { if (depth === 0) toks.push({ t: 'nl', line, col }); adv(1); continue; }
      if (ch === ' ' || ch === '\t' || ch === '\r') { adv(1); continue; }
      if (src.startsWith('//', i)) { while (i < src.length && src[i] !== '\n') adv(1); continue; }
      if (src.startsWith('/*', i)) {
        const end = src.indexOf('*/', i + 2);
        if (end < 0) throw new CompileError('the comment is not closed (*/)', { line, col });
        adv(end + 2 - i); continue;
      }
      const pos = { line, col };
      let m = /^(0[xX][0-9a-fA-F]+|[0-9]+)/.exec(src.slice(i, i + 20));
      if (m) {
        const v = Number(m[1]);
        if (!(v <= 0xFFFFFFFF)) throw new CompileError(`number too large: ${m[1]}`, pos);
        toks.push({ t: 'num', v: v | 0, raw: m[1], ...pos });
        adv(m[1].length); continue;
      }
      m = /^[A-Za-z_][A-Za-z0-9_]*/.exec(src.slice(i, i + 64));
      if (m) { toks.push({ t: 'id', v: m[0], ...pos }); adv(m[0].length); continue; }
      const p = PUNCT.find((x) => src.startsWith(x, i));
      if (!p) throw new CompileError(`unexpected character '${ch}'`, pos);
      if (p === '(' || p === '[') depth++;
      if ((p === ')' || p === ']') && depth > 0) depth--;
      toks.push({ t: 'op', v: p, ...pos });
      adv(p.length);
    }
    toks.push({ t: 'eof', line, col });
    return toks;
  }

  // ---- parser ----
  const BIN = [   // lowest precedence first
    ['||'], ['&&'], ['|'], ['^'], ['&'], ['==', '!='], ['<', '<=', '>', '>='], ['<<', '>>', '>>>'], ['+', '-'], ['*', '/', '%'],
  ];
  const COMPOUND = { '+=': '+', '-=': '-', '*=': '*', '/=': '/', '%=': '%', '&=': '&', '|=': '|', '^=': '^', '<<=': '<<', '>>=': '>>' };

  function parse(toks) {
    let p = 0;
    const peek = (o = 0) => toks[p + o];
    const at = (v, o = 0) => { const t = toks[p + o]; return (t.t === 'op' || t.t === 'id') && t.v === v; };
    const next = () => toks[p++];
    let noIndex = false;   // a param default: K [0..10] is the range, not an index
    const fail = (msg, t = peek()) => { throw new CompileError(msg, t); };
    const what = (t) => (t.t === 'eof' ? 'the end' : t.t === 'nl' ? 'the end of the line' : `'${t.raw || t.v}'`);
    const expect = (v) => { if (!at(v)) fail(`'${v}' expected, found ${what(peek())}`); return next(); };
    const ident = (kind) => { const t = peek(); if (t.t !== 'id') fail(`${kind} expected, found ${what(t)}`); return next(); };
    const skipNl = () => { while (peek().t === 'nl' || at(';')) next(); };
    const endStmt = () => {
      if (peek().t === 'nl' || at(';')) { next(); return; }
      if (at('}') || peek().t === 'eof') return;
      fail(`end of the statement expected, found ${what(peek())}`);
    };

    function expr() { return ternary(); }
    function ternary() {
      const c = binary(0);
      if (at('?')) {
        const t = next();
        const a = expr(); expect(':'); const b = expr();
        return { k: 'tern', c, a, b, pos: t };
      }
      return c;
    }
    function binary(level) {
      if (level >= BIN.length) return unary();
      let a = binary(level + 1);
      while (peek().t === 'op' && BIN[level].includes(peek().v)) {
        const t = next();
        a = { k: 'bin', op: t.v, a, b: binary(level + 1), pos: t };
      }
      return a;
    }
    function unary() {
      if (at('-') || at('!') || at('~') || at('+')) { const t = next(); const a = unary(); return t.v === '+' ? a : { k: 'un', op: t.v, a, pos: t }; }
      return postfix();
    }
    function postfix() {
      const t = peek();
      if (t.t === 'num') { next(); return { k: 'num', v: t.v, pos: t }; }
      if (at('(')) { next(); const e = expr(); expect(')'); return e; }
      if (t.t === 'id') {
        next();
        if (at('(')) {
          next();
          const args = [];
          if (!at(')')) { do { args.push(expr()); } while (at(',') && next()); }
          expect(')');
          return { k: 'call', name: t.v, args, pos: t };
        }
        if (at('[') && !noIndex) { next(); const index = expr(); expect(']'); return { k: 'idx', name: t.v, index, pos: t }; }
        return { k: 'id', name: t.v, pos: t };
      }
      fail(`a value expected, found ${what(t)}`);
    }

    function block() {
      expect('{');
      const stmts = [];
      skipNl();
      while (!at('}')) {
        if (peek().t === 'eof') fail("'}' expected, found the end");
        stmts.push(statement());
        skipNl();
      }
      next();
      return stmts;
    }
    function statement() {
      const start = peek();
      const e = expr();
      if (at(',')) {   // a, b, c = f(...)
        const targets = [e];
        while (at(',')) { next(); targets.push(expr()); }
        for (const x of targets) if (x.k !== 'id') fail('only names can be on the left of a multiple assignment', x.pos);
        expect('=');
        const value = expr();
        endStmt();
        return { k: 'multi', targets, value, pos: start };
      }
      if (at('=') || (peek().t === 'op' && COMPOUND[peek().v])) {
        const t = next();
        if (e.k !== 'id' && e.k !== 'idx') fail('a name or an array element expected on the left of =', e.pos);
        let value = expr();
        if (t.v !== '=') value = { k: 'bin', op: COMPOUND[t.v], a: e, b: value, pos: t };
        endStmt();
        return { k: 'assign', target: e, value, pos: start };
      }
      endStmt();
      return { k: 'expr', value: e, pos: start };
    }

    const prog = { name: null, params: [], consts: [], states: [], order: 'forward', minLeds: 1, fps: null, frame: [], pixel: [] };
    skipNl();
    while (peek().t !== 'eof') {
      const t = ident('fx, param, const, state, order, minleds, fps, frame or pixel');
      switch (t.v) {
        case 'fx': prog.name = { v: ident('the effect name').v, pos: t }; break;
        case 'param': {
          const n = ident('the param name');
          expect('=');
          noIndex = true;
          const def = expr();
          noIndex = false;
          expect('[');
          const min = expr(); expect('..'); const max = expr();
          expect(']');
          prog.params.push({ name: n.v, def, min, max, pos: n });
          break;
        }
        case 'const': { const n = ident('the name'); expect('='); prog.consts.push({ name: n.v, value: expr(), pos: n }); break; }
        case 'state': {
          const n = ident('the array name');
          expect(':');
          const ty = ident('u8, u16 or i32');
          if (!['u8', 'u16', 'i32'].includes(ty.v)) fail('u8, u16 or i32 expected', ty);
          expect('[');
          const len = expr();
          expect(']');
          let data = null;
          if (at('=')) {
            next(); expect('{');
            data = [];
            const skip = () => { while (peek().t === 'nl') next(); };
            skip();
            while (!at('}')) { data.push(expr()); skip(); if (!at('}')) { expect(','); skip(); } }
            next();
          }
          prog.states.push({ name: n.v, type: ty.v, len, data, pos: n });
          break;
        }
        case 'order': {
          const o = ident('reverse or forward');
          if (o.v !== 'reverse' && o.v !== 'forward') fail('reverse or forward expected', o);
          prog.order = o.v;
          break;
        }
        case 'minleds': prog.minLeds = { e: expr(), pos: t }; break;
        case 'fps': prog.fps = { e: expr(), pos: t }; break;   // set on the device when the effect is loaded
        case 'frame': prog.frame.push(...block()); break;
        case 'pixel': prog.pixel.push(...block()); break;
        default: fail(`unknown keyword '${t.v}' (fx, param, const, state, order, minleds, fps, frame, pixel)`, t);
      }
      endStmt();
      skipNl();
    }
    return prog;
  }

  // ---- code generation ----
  const BINOP = { '+': 'add', '-': 'sub', '*': 'mul', '/': 'div', '%': 'mod', '<<': 'shl', '>>': 'shr', '>>>': 'shru',
    '&': 'and', '|': 'or', '^': 'xor', '<': 'lt', '<=': 'le', '>': 'gt', '>=': 'ge', '==': 'eq', '!=': 'ne' };
  const RUNTIME = { i: SLOT.I, n: SLOT.N, c: SLOT.C, nc: SLOT.NC, t: SLOT.T, dt: SLOT.DT, f: SLOT.F };
  const OUTPUTS = { r: SLOT.R, g: SLOT.G, b: SLOT.B, w: SLOT.W };
  const NAME_RE = /^[A-Za-z0-9_]{1,31}$/;

  function generate(prog) {
    const warnings = [];
    let nextSlot = FXVM.FIRST_FREE;
    const params = new Map(), consts = new Map(), states = new Map(), vars = new Map();
    const constSlots = new Map(), constRecords = [];
    const used = new Set();
    const code = { frame: [], pixel: [] };
    let tempFree = [], tempsNow = [];
    let section = 'frame';

    const fail = (msg, pos) => { throw new CompileError(msg, pos); };
    const perm = () => nextSlot++;
    const temp = () => { const s = tempFree.length ? tempFree.pop() : nextSlot++; tempsNow.push(s); return s; };
    const endStatement = () => { tempFree.push(...tempsNow); tempsNow = []; };
    const constSlot = (v) => {
      v |= 0;
      if (!constSlots.has(v)) { const s = perm(); constSlots.set(v, s); constRecords.push([s, v]); }
      return constSlots.get(v);
    };
    const emit = (name, operands) => {
      const op = byName[name];
      used.add(op.index);
      code[section].push([op.index, operands]);
    };

    let constOnly = false;   // inside a param default, a const, a length: no code may be emitted
    // compile-time values: { c } a constant, { s } a slot
    function constValue(e, what) {
      const v = value(e, true);
      if (v.c === undefined) fail(`${what} must be a constant`, e.pos);
      return v.c;
    }
    const slotOf = (v) => (v.c !== undefined ? constSlot(v.c) : v.s);

    // an op with one result: folded when it is pure and all inputs are constants
    function op1(name, args, dest, pos) {
      const op = byName[name];
      if (args.every((a) => a.c !== undefined) && (op.flags & PURE) && !(op.flags & ARRAY)) {
        return { c: FXVM.evalPure(name, args.map((a) => a.c))[0] | 0 };
      }
      if (constOnly) fail('not a constant', pos);
      const out = dest !== undefined ? dest : temp();
      emit(name, [out, ...args.map((a, k) => operand(a, op.read[k]))]);
      return { s: out };
    }
    function value(e, onlyConst = false, dest) {
      const prev = constOnly;
      constOnly = onlyConst || prev;
      try {
        if (!constOnly && section === 'pixel' && !hoisting && COMPOSITE[e.k] && invariant(e)) return hoist(e);
        return valueOf(e, dest);
      } finally { constOnly = prev; }
    }

    // ---- hoisting: a pixel expression that is the same for every LED runs once per frame, at the end of frame ----
    // (FX_VM_SPEC.md 2.2 PURE). Invariant: numbers, consts, params, t dt f n nc, variables never assigned in pixel,
    // and pure ops of those. The result gets its own slot; the same expression twice uses it once.
    const COMPOSITE = { un: 1, bin: 1, tern: 1, call: 1 };
    const VARYING = new Set(['i', 'c', 'led', 'r', 'g', 'b', 'w', '_']);
    let hoisting = false;
    const hoisted = new Map();
    function invariant(e) {
      switch (e.k) {
        case 'num': return true;
        case 'id':
          if (VARYING.has(e.name)) return false;
          if (consts.has(e.name) || params.has(e.name) || e.name in RUNTIME) return true;
          return vars.has(e.name) && !pixelAssigned.has(e.name);
        case 'un': return invariant(e.a);
        case 'bin': return invariant(e.a) && invariant(e.b);
        case 'tern': return invariant(e.c) && invariant(e.a) && invariant(e.b);
        case 'call': {
          const op = byName[e.name];
          return !!op && (op.flags & PURE) && !(op.flags & ARRAY) && op.written.length === 1 && !op.read.includes('a')
            && e.args.length === op.read.length && e.args.every(invariant);
        }
        default: return false;
      }
    }
    const keyOf = (e) => JSON.stringify(e, (k, v) => (k === 'pos' ? undefined : v));
    function hoist(e) {
      const key = keyOf(e);
      if (hoisted.has(key)) return { s: hoisted.get(key) };
      let c;
      try { c = value(e, true).c; } catch (err) { if (!(err instanceof CompileError)) throw err; }
      if (c !== undefined) return { c };   // a constant: nothing to run
      hoisting = true;
      section = 'frame';
      try {
        const slot = perm();
        const v = valueOf(e, slot);
        if (v.c !== undefined) emit('mov', [slot, constSlot(v.c)]);
        else if (v.s !== slot) emit('mov', [slot, v.s]);
        hoisted.set(key, slot);
        return { s: slot };
      } finally { section = 'pixel'; hoisting = false; }
    }

    function valueOf(e, dest) {
      switch (e.k) {
        case 'num': return { c: e.v };
        case 'id': {
          const n = e.name;
          if (consts.has(n)) return { c: consts.get(n) };
          if (constOnly) fail(`'${n}' is not a constant`, e.pos);
          if (n in RUNTIME) return { s: RUNTIME[n] };
          if (n in OUTPUTS) { if (section === 'frame') fail(`${n} is a pixel output, not used in frame`, e.pos); return { s: OUTPUTS[n] }; }
          if (n === 'led') { if (section !== 'pixel') fail('led (= c * n + i) is only known in pixel', e.pos); return { s: ledSlot() }; }
          if (params.has(n)) return { s: params.get(n) };
          if (vars.has(n)) return { s: vars.get(n) };
          if (states.has(n)) fail(`'${n}' is an array: ${n}[index]`, e.pos);
          if (n === 'leds') fail('leds is only used in the length of a state', e.pos);
          fail(`unknown name '${n}'`, e.pos);
        }
        // fallthrough not reached
        case 'un': {
          const a = value(e.a);
          if (e.op === '-') return op1('neg', [a], dest, e.pos);
          if (e.op === '~') return op1('not', [a], dest, e.pos);
          return op1('eq', [a, { c: 0 }], dest, e.pos);   // !
        }
        case 'bin': {
          if (e.op === '&&' || e.op === '||') {
            const a = value(e.a), b = value(e.b);
            const bb = op1('ne', [b, { c: 0 }], undefined, e.pos);
            return e.op === '&&' ? op1('select', [a, bb, { c: 0 }], dest, e.pos) : op1('select', [a, { c: 1 }, bb], dest, e.pos);
          }
          return op1(BINOP[e.op], [value(e.a), value(e.b)], dest, e.pos);
        }
        case 'tern': return op1('select', [value(e.c), value(e.a), value(e.b)], dest, e.pos);
        case 'idx': {
          const st = state(e.name, e.pos);
          if (constOnly) fail('an array element is not a constant', e.pos);
          const k = value(e.index);
          const out = dest !== undefined ? dest : temp();
          emit('rd', [out, st.id, slotOf(k)]);
          return { s: out };
        }
        case 'call': {
          const op = callable(e);
          if (op.written.length !== 1) {
            fail(op.written.length === 0 ? `${e.name}(...) has no result: use it as a statement`
              : `${e.name}(...) has ${op.written.length} results: ${(op.written.length === 3 ? ["r", "g", "b"] : op.written.length === 4 ? ["r", "g", "b", "w"] : ["x", "y"]).join(", ")} = ${e.name}(...)`, e.pos);
          }
          const args = callArgs(op, e);
          if (op.read.includes('a')) {
            if (constOnly) fail('not a constant', e.pos);
            const out = dest !== undefined ? dest : temp();
            emit(op.name, [out, ...args.map((a, k) => operand(a, op.read[k]))]);
            return { s: out };
          }
          return op1(op.name, args, dest, e.pos);
        }
      }
      fail('cannot compile this expression', e.pos);
    }

    function callable(e) {
      const op = byName[e.name];
      if (!op || e.name === 'mov' || e.name === 'ldi') {
        fail(states.has(e.name) ? `'${e.name}' is an array: ${e.name}[index]` : `unknown function '${e.name}'`, e.pos);
      }
      if (e.args.length !== op.read.length) fail(`${e.name} takes ${op.read.length} argument${op.read.length === 1 ? "" : "s"}, not ${e.args.length}`, e.pos);
      return op;
    }
    // the arguments: 'i' -> { c } or { s }, 'a' -> { arr: array id }, 'c' -> { c } (a constant 0..65535)
    function callArgs(op, e) {
      return e.args.map((a, k) => {
        const kind = op.read[k];
        if (kind === 'a') {
          if (a.k !== 'id' || !states.has(a.name)) fail(`argument ${k + 1} of ${e.name} must be an array (state)`, a.pos);
          return { arr: states.get(a.name).id };
        }
        if (kind === 'c') {
          const v = constValue(a, `argument ${k + 1} of ${e.name}`);
          if (v < 0 || v > 65535) fail(`argument ${k + 1} of ${e.name} must be 0..65535`, a.pos);
          return { c: v };
        }
        return value(a);
      });
    }
    // an argument as an instruction operand of its kind
    const operand = (a, kind) => (kind === 'a' ? a.arr : kind === 'c' ? a.c : slotOf(a));
    function state(name, pos) {
      if (!states.has(name)) fail(`'${name}' is not an array (state)`, pos);
      return states.get(name);
    }

    let led = null;
    function ledSlot() {
      if (led === null) led = perm();
      return led;
    }

    function targetSlot(t, pos) {
      const n = t.name;
      if (n === '_') return temp();
      if (n in RUNTIME) fail(`${n} is set by the runtime and cannot be written`, pos);
      if (n in OUTPUTS) { if (section === 'frame') fail(`${n} is a pixel output, not set in frame`, pos); return OUTPUTS[n]; }
      if (params.has(n)) fail(`'${n}' is a param and cannot be written (set it from the GUI or with #param)`, pos);
      if (consts.has(n)) fail(`'${n}' is a const`, pos);
      if (states.has(n)) fail(`'${n}' is an array: ${n}[index] = ...`, pos);
      if (n === 'led' || n === 'leds') fail(`${n} cannot be written`, pos);
      if (!vars.has(n)) vars.set(n, perm());
      return vars.get(n);
    }

    function statement(st) {
      if (st.k === 'assign' && st.target.k === 'idx') {
        const s = state(st.target.name, st.target.pos);
        const k = value(st.target.index), v = value(st.value);
        emit('wr', [s.id, slotOf(k), slotOf(v)]);
      } else if (st.k === 'assign') {
        const dest = targetSlot(st.target, st.target.pos);
        const v = value(st.value, false, dest);
        if (v.c !== undefined) emit('mov', [dest, constSlot(v.c)]);
        else if (v.s !== dest) emit('mov', [dest, v.s]);
      } else if (st.k === 'multi') {
        const e = st.value;
        if (e.k !== 'call') fail('a function with several results expected on the right', e.pos);
        const op = callable(e);
        if (op.written.length !== st.targets.length) {
          fail(`${e.name}(...) has ${op.written.length} result${op.written.length === 1 ? '' : 's'}, not ${st.targets.length}`, e.pos);
        }
        const args = callArgs(op, e);
        const outs = st.targets.map((t) => targetSlot(t, t.pos));
        if (args.every((a) => a.c !== undefined) && (op.flags & PURE) && !(op.flags & ARRAY)) {
          FXVM.evalPure(op.name, args.map((a) => a.c)).forEach((r, k) => emit('mov', [outs[k], constSlot(r)]));
        } else {
          emit(op.name, [...outs, ...args.map((a, k) => operand(a, op.read[k]))]);
        }
      } else {   // f(...) as a statement
        const e = st.value;
        if (e.k !== 'call') fail('an assignment or a call expected', st.pos);
        const op = callable(e);
        if (op.written.length) fail(`the result of ${e.name}(...) is not used (write _ = ${e.name}(...) to drop it)`, e.pos);
        const args = callArgs(op, e);
        emit(op.name, args.map((a, k) => operand(a, op.read[k])));
      }
      endStatement();
    }

    // ---- declarations ----
    const name = prog.name ? prog.name.v : 'effect';
    if (!NAME_RE.test(name)) fail('the effect name must be 1..31 of A-Z a-z 0-9 _', prog.name && prog.name.pos);
    const taken = (n, pos) => {
      if (n in RUNTIME || n in OUTPUTS || n === 'led' || n === 'leds' || n === '_') fail(`'${n}' is a built in name`, pos);
      if (params.has(n) || consts.has(n) || states.has(n)) fail(`'${n}' is declared twice`, pos);
    };
    for (const c of prog.consts) { taken(c.name, c.pos); consts.set(c.name, constValue(c.value, 'a const')); }
    const paramRecs = [];
    for (const p of prog.params) {
      taken(p.name, p.pos);
      if (!NAME_RE.test(p.name)) fail('a param name is 1..31 of A-Z a-z 0-9 _', p.pos);
      const def = constValue(p.def, 'the default'), min = constValue(p.min, 'the minimum'), max = constValue(p.max, 'the maximum');
      if (min > max) fail('the minimum is above the maximum', p.min.pos);
      if (def < min || def > max) fail(`the default ${def} is outside ${min}..${max}`, p.def.pos);
      const slot = perm();
      params.set(p.name, slot);
      paramRecs.push({ name: p.name, slot, def, min, max });
    }
    if (paramRecs.length > 255) fail('more than 255 params');
    const arrRecs = [];
    const TYPE = { u8: 0, u16: 1, i32: 2 };
    for (const s of prog.states) {
      taken(s.name, s.pos);
      const len = linear(s.len);
      if (len.mul < 0 || len.mul > 65535 || len.add < 0 || len.add > 65535 || (len.mul === 0 && len.add === 0)) {
        fail('the length must be k * leds + m with k, m 0..65535, not 0', s.len.pos);
      }
      let data = null;
      if (s.data) {
        if (len.mul !== 0) fail('initial data needs a fixed length (not leds)', s.pos);
        if (s.data.length > len.add) fail(`${s.data.length} values for ${len.add} entries`, s.pos);
        const vals = s.data.map((d) => constValue(d, 'an initial value'));
        const T = [Uint8Array, Uint16Array, Int32Array][TYPE[s.type]];
        const arr = new T(len.add);
        arr.set(vals.map((v) => v | 0));
        data = new Uint8Array(arr.buffer);
      }
      if (arrRecs.length >= FXVM.MAX_ARRAYS) fail(`more than ${FXVM.MAX_ARRAYS} arrays`, s.pos);
      states.set(s.name, { id: arrRecs.length, type: s.type });
      arrRecs.push({ type: TYPE[s.type], lenMul: len.mul, lenAdd: len.add, data });
    }
    function linear(e) {   // k * leds + m
      if (e.k === 'id' && e.name === 'leds') return { mul: 1, add: 0 };
      if (e.k === 'bin' && (e.op === '+' || e.op === '*')) {
        const a = linear(e.a), b = linear(e.b);
        if (e.op === '+') return { mul: a.mul + b.mul, add: a.add + b.add };
        if (a.mul && b.mul) fail('leds * leds is not a length', e.pos);
        return { mul: a.mul * b.add + b.mul * a.add, add: a.add * b.add };
      }
      return { mul: 0, add: constValue(e, 'the length') };
    }
    const minLeds = prog.minLeds && prog.minLeds.e ? constValue(prog.minLeds.e, 'minleds') : 1;
    if (minLeds < 1 || minLeds > 255) fail('minleds must be 1..255', prog.minLeds.pos);
    const fps = prog.fps ? constValue(prog.fps.e, 'fps') : 0;   // 0 = not set: the fps of the device
    if (prog.fps && (fps < 1 || fps > 100)) fail('fps must be 1..100', prog.fps.pos);

    // variables: every name assigned somewhere (frame and pixel share them)
    const scan = (st) => {
      const ts = st.k === 'multi' ? st.targets : st.k === 'assign' && st.target.k === 'id' ? [st.target] : [];
      for (const t of ts) if (!(t.name in OUTPUTS) && t.name !== '_' && !params.has(t.name) && !consts.has(t.name)
        && !states.has(t.name) && !(t.name in RUNTIME) && !vars.has(t.name) && t.name !== 'led' && t.name !== 'leds') vars.set(t.name, perm());
    };
    prog.frame.forEach(scan);
    prog.pixel.forEach(scan);
    const pixelAssigned = new Set();
    for (const st of prog.pixel) {
      const ts = st.k === 'multi' ? st.targets : st.k === 'assign' && st.target.k === 'id' ? [st.target] : [];
      for (const t of ts) pixelAssigned.add(t.name);
    }

    // ---- code ----
    section = 'frame';
    for (const st of prog.frame) statement(st);
    section = 'pixel';
    for (const st of prog.pixel) statement(st);
    if (led !== null) {   // led = c * n + i at the start of pixel
      const t = nextSlot++;
      code.pixel.unshift([byName.add.index, [led, t, SLOT.I]]);
      code.pixel.unshift([byName.mul.index, [t, SLOT.C, SLOT.N]]);
      used.add(byName.add.index); used.add(byName.mul.index);
    }
    if (!code.pixel.length) warnings.push('pixel is empty: every LED stays dark');
    const iSlots = nextSlot;
    if (iSlots > 65535) fail('too many slots');

    // ---- the container (FX_VM_SPEC.md 4) ----
    const bytes = [];
    const u8 = (v) => bytes.push(v & 255);
    const u16 = (v) => { u8(v); u8(v >>> 8); };
    const u32 = (v) => { u16(v & 0xFFFF); u16(v >>> 16); };
    for (let k = 0; k < FXVM.HEADER; k++) u8(0);
    const usedOps = [...used].sort((a, b) => a - b);
    for (const i of usedOps) { const op = FXVM.OPS[i]; u8(i); u8(op.arity); u16(op.fp); }
    let dataBytes = 0;
    for (const a of arrRecs) { u8(a.type); u8(a.data ? 1 : 0); u16(a.lenMul); u16(a.lenAdd); if (a.data) dataBytes += a.data.length; }
    for (const [s, v] of constRecords) { u16(s); u32(v); }
    for (const p of paramRecs) { u16(p.slot); u32(p.def); u32(p.min); u32(p.max); }
    const nameStart = bytes.length;
    for (const n of [name, ...paramRecs.map((p) => p.name)]) { u8(n.length); for (const ch of n) u8(ch.charCodeAt(0)); }
    const nameBytes = bytes.length - nameStart;
    const codeStart = bytes.length;
    for (const sec of ['frame', 'pixel']) for (const [op, ops] of code[sec]) { u8(op); u8(ops.length); ops.forEach(u16); }
    const codeBytes = bytes.length - codeStart;
    for (const a of arrRecs) if (a.data) for (const b of a.data) u8(b);
    const out = new Uint8Array(bytes);
    const h = (o, v, n) => { for (let k = 0; k < n; k++) out[o + k] = (v >>> (8 * k)) & 255; };
    out.set([0x46, 0x58, 0x42, 0, FXVM.VERSION], 0);
    out[5] = (dataBytes ? 1 : 0) | (prog.order === 'reverse' ? 2 : 0);
    h(6, FXVM.HEADER, 2); h(8, FXVM.OP_COUNT, 2); h(10, iSlots, 2);
    out[12] = arrRecs.length; out[13] = usedOps.length;
    h(14, constRecords.length, 2); out[16] = paramRecs.length; out[17] = minLeds;
    h(18, code.frame.length, 2); h(20, code.pixel.length, 2); h(22, nameBytes, 2);
    h(24, codeBytes, 4); h(28, dataBytes, 4);
    out[32] = fps;   // the fps of the effect, 0 = not set (FX_VM_SPEC.md 4)
    if (code.frame.length > 65535 || code.pixel.length > 65535) fail('too many instructions');
    h(36, FXVM.crc32(out.subarray(FXVM.HEADER)), 4);

    return {
      bytes: out,
      warnings,
      info: { name, params: paramRecs.map(({ name: n, def, min, max }) => ({ name: n, def, min, max })), slots: iSlots,
        consts: constRecords.length, arrays: arrRecs.length, frameInstr: code.frame.length, pixelInstr: code.pixel.length,
        fps, size: out.length, crc: FXVM.crc32(out) },
    };
  }

  function compile(source) {
    try {
      const prog = parse(lex(String(source)));
      const r = generate(prog);
      return { ok: true, ...r };
    } catch (e) {
      if (e instanceof CompileError) return { ok: false, errors: [{ line: e.pos.line, col: e.pos.col, msg: e.message }] };
      throw e;
    }
  }

  const api = { compile, lex, parse };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.FXC = api;
})(typeof window !== 'undefined' ? window : globalThis);

# FXB: LED effect bytecode (version 1)

**Status:** the loader, the ops and the runtime are built (`fxvm.c`, plain C) and run in the RP2040 firmware and
in the pc_sim model of the RP2040 (`src/DALHAL/FX`, the same files). They run on the RP2040 hardware (rainbow ≈ 3 ms,
sparkle ≈ 7 ms per frame for 1600 LEDs at 125 MHz). The compiler and the verifier VM of the web UI are built
(`APIFrontendFiles/ext/fx`: `fxc.js`, `fxvm.js`, bit exact against `fxvm.c`, tested with `tools/fxtest`); the language is in
[FX_EFFECTS.md](FX_EFFECTS.md). The op table query is built for the FX_RP2040 (`#ops`, section 3). Not built yet:
the WS2812 device.
"FXB" is a working name.

FXB is a compact binary format for LED strip effects that DALHAL loads from LittleFS at runtime. A compiler in
the web UI turns an effect source into FXB. The firmware checks the FXB and loads it into a chain of `{fn, ptrs}`
steps that run without interpretation.

There are two targets:

- **A DALHAL strip:** the `WS2812` device runs the FXB itself (section 9).
- **An RP2040 LED driver:** a separate RP2040 drives up to 16 strips in parallel (PIO + DMA). It gets the FXB from
  an ESP32 that runs DALHAL, over a UART link ([FX_LINK_PROTOCOL.md](FX_LINK_PROTOCOL.md)), and only loads and runs
  it (section 9.1). The first use is a multicolour flagpole Christmas tree: 16 strands from the top of the pole.

Both run the same loader, program and ops (plain C/C++, no DALHAL or Arduino dependencies).

The design follows FPB, the float patch bytecode of the Teensy Audio Design Tool++
(`specs/fpb-bytecode.md` in that project). It keeps how FPB runs and only changes what is different for LEDs:

| | FPB (audio) | FXB (LEDs) |
|---|---|---|
| numbers | float32 slots (+ int slots) | int32 slots only, fixed point (C3, C6 and ESP8266 have no FPU) |
| sections | `blk` once per block, `smp` per sample | `frame` once per frame, `pixel` per LED |
| inputs / outputs | audio channels | pixel index, count, channel, time / r, g, b, w |
| arrays | delay lines, tables | effect state (heat, sparks), palettes, the previous frame |
| array length | fixed in the container | fixed, or a multiple of the total LED count |
| parameters | by index, float | by index and by name, int with a range |
| run guard | CPU percent of an audio block | time per frame |

```
effect source (.fxs) ─► compiler (web UI, JS) ─► FXB (.fxb) ─► loader (firmware) ─► steps
                                   └─► verifier VM (JS): live preview in the browser, bit exact
```

## 1. Rules

1. **The firmware owns the op table.** An opcode is the position of the op in a fixed list. The compiler reads the
   table from the device (section 3), or from `DALHAL_FX_oplist.h` when it compiles offline.
2. **An index that has once held a real op never changes its meaning.** Reserved slots may be filled later. An op
   that is taken out becomes `REMOVED` and keeps its index.
3. **FXB never contains pointers**, only indices. The loader resolves them every time it loads, so a stored FXB
   keeps working after an OTA update as long as the checks in section 6 pass.
4. **FXB is a cache.** The source of an effect is its `.fxs` file. When the firmware rejects a stored FXB, the web
   UI compiles the source again.
5. **One pass, one allocation.** The loader reads the header, makes one allocation and streams the rest into place.
6. **An effect can never crash the device.** Every op is total: array indices are checked, division by zero gives 0,
   shifts are masked. A bad or slow effect stops that strip (dark, logged), never the rest of the configuration.
7. **Integer results are exact.** All ops are defined on int32 with two's complement wrap-around. The JS verifier VM
   computes the same bits, so the browser preview is what the strip shows.

## 2. Op table (firmware)

As FPB: one list, `DALHAL_FX_oplist.h`, with one `FX_OP(index, name, sig, flags)`, `FX_RES(index)` or
`FX_DEL(index, name, sig)` per entry. The firmware builds its table from it, and the web UI can parse the same file.

```cpp
struct FX_OpDef {
    char      name[12];   // "sin8", for the compiler only
    char      sig[8];     // operand signature, see 2.1
    uint8_t   flags;      // see 2.2
    FX_StepFn fn;
};
const FX_OpDef FX_OPS[] = { FX_OP_LIST };   // index = opcode, at most 255 entries
```

Index 0 is always reserved, so memory that is all zeros is never a valid program.

### 2.1 Signature

`<written operands>=<read operands>`. One character per operand:

| char | kind | on the wire | resolved to |
|---|---|---|---|
| `i` | int slot | u16 slot index | `int32_t*` |
| `a` | array | u16 array id | `const FX_ArrayRef*` |
| `c` | immediate | u16 value | the value itself, cast to `void*` |

There is no float kind in version 1 (see section 10). The arity is the number of characters without the `=`; the
maximum is 10 (`blend`: 3 written, 7 read).

### 2.2 Flags

| bit | name | meaning |
|---|---|---|
| 0 | `PURE` | no side effects; the compiler may move the op from `pixel` to `frame` when its inputs allow it |
| 1 | `STATEFUL` | reads or writes state that is kept between frames (arrays, the random generator) |
| 2 | `ARRAY` | has array operands |
| 6 | `RESERVED` | placeholder; the loader rejects it |
| 7 | `REMOVED` | taken out; the loader rejects it with its own error |

### 2.3 Fingerprint

16 bit, the same as FPB, so the JS code can be shared:
`h = FNV-1a 32 over name, 0x00, sig; fp = (h >> 16) ^ (h & 0xFFFF)`.

The **op hash** of a whole table (`PING`, [FX_LINK_PROTOCOL.md](FX_LINK_PROTOCOL.md)) is FNV-1a 32 over
`index u8, fp u16 little-endian` of every op that is not reserved, in index order.

### 2.4 Value conventions

The ops work on int32, but most values follow these ranges, as in FastLED:

| kind | range | used for |
|---|---|---|
| u8 | 0..255 | color channels, brightness, `scale8` factors, 8-bit angles (256 = one turn) |
| u16 | 0..65535 | 16-bit angles and phases, `speed` |
| Q8 | value × 256 | fractions in the frame section (`t * speed >> 8` ...) |

## 3. Op table query

`hal/read/string/<uid>#ops` of the device that runs the VM. On the FX_RP2040 it answers `{"ops":"pending"}` at once
and then streams the table as the block `fx/ops`, with the request id of the command ([API.md](API.md)), while it
reads it from the RP2040 (`OPS_GET`, page by page):

```
{"fw":..., "fxbVersion":1, "opCount":135, "opHash":"0xBA6B610C",
 "ops":[{"index":1,"name":"mov","sig":"i=i","flags":1,"fp":20077}, ...]}    reserved rows are left out
```

`opHash` (FNV-1a over all fingerprints, also in the status) says whether the table is the one the compiler knows;
the FX tab reads the table only when it differs, and shows which ops differ.

## 4. Container layout

Little-endian, byte packed, no alignment. The loader reads it byte by byte (push parser, any piece size), so a file
is read from LittleFS in small chunks.

### 4.1 Header (40 bytes)

| off | size | field | notes |
|---|---|---|---|
| 0 | 4 | magic | `'F','X','B',0` |
| 4 | 1 | version | 1 |
| 5 | 1 | flags | bit 0: a data section follows; bit 1: the pixel pass runs from n-1 down to 0 (see 5.2) |
| 6 | 2 | headerSize | 40; a newer version may grow it, the loader skips the extra bytes |
| 8 | 2 | opCount | size of the op table the compiler used |
| 10 | 2 | iSlots | int slots, the fixed input and output slots included (5.3) |
| 12 | 1 | nArr | arrays |
| 13 | 1 | nUsedOps | entries in the used-ops section |
| 14 | 2 | nConst | int constants |
| 16 | 1 | nParam | parameters |
| 17 | 1 | minLeds | smallest LED count per channel the effect works with (1 = any) |
| 18 | 2 | nFrameInstr | instructions in `frame` |
| 20 | 2 | nPixelInstr | instructions in `pixel` |
| 22 | 2 | nameBytes | bytes in the names section |
| 24 | 4 | codeBytes | bytes in `frame` plus `pixel` |
| 28 | 4 | dataBytes | bytes in the data section |
| 32 | 1 | fps | the frames per second the effect is made for (1..100), 0 = not set. Not used by the loader or the VM: the device sets it when it loads the effect (FX_RP2040.md, *fps*). A loader that does not know it ignores it |
| 33 | 3 | — | reserved, 0 |
| 36 | 4 | crc32 | IEEE CRC-32 over every byte after the header |

### 4.2 Sections, in order

| section | record | bytes |
|---|---|---|
| used ops | `op u8, arity u8, fp u16` | 4 × nUsedOps |
| arrays | `type u8, flags u8, lenMul u16, lenAdd u16` | 6 × nArr |
| constants | `slot u16, value i32` | 6 × nConst |
| params | `slot u16, default i32, min i32, max i32` | 14 × nParam |
| names | `len u8, bytes` per name: the effect name, then one per param | nameBytes |
| code `frame` | instructions | |
| code `pixel` | instructions | codeBytes in total |
| data | initial array contents | dataBytes |

**Arrays:**
- **type:** 0 = u8, 1 = u16, 2 = i32 (state is often one byte per LED: heat, spark age).
- **flags:** bit 0 = initial contents come from the data section, else zeros.
- **length:** `lenMul × N × NC + lenAdd` (LEDs per channel × channels, 5.3). `lenMul` 0 gives a fixed length (a
  palette, a table); `lenMul` 1 gives one entry per LED, indexed `C × N + I`. The loader computes the length from
  the target's LED count, so one `.fxb` works on every strip and on the RP2040. An array with initial data must have
  `lenMul` 0.

**Params:** the default and the range are checked by the loader and by the cfg validation. Their names come from
the names section, so the cfg and the WebSocket commands set a param by name (`"params": {"speed": 2000}`), and
the GUI can show them without knowing the effect. This is the one place where the firmware sees text; it is only
compared, never parsed.

### 4.3 Instruction

```
op u8 | n u8 | operand u16 × n
```

## 5. Runtime

### 5.1 Steps

The same as FPB:

```cpp
struct FX_Step { FX_StepFn fn; void* p[]; };

#define I(k)    (*(int32_t*)s->p[k])
#define NEXT(n) return (const FX_Step*)&s->p[n]
OPFN(add)  { I(0) = (int32_t)((uint32_t)I(1) + (uint32_t)I(2)); NEXT(3); }   // wraps, no UB

for (const FX_Step* s = first; s; s = s->fn(s)) {}
```

One step is `4 + 4 × arity` bytes on the ESP chips (8 + 8 × arity on a 64-bit pc_sim). The loader adds an `end`
step after `frame` and after `pixel`.

### 5.2 One frame

```
slot[T]  = ms since the effect started (wraps after 49 days)
slot[DT] = ms since the last frame
slot[F]  = frame counter
run frame
for c in 0 .. nc-1:
    slot[C] = c
    for i in 0 .. n-1  (or n-1 .. 0 when header bit 1 is set):
        slot[I] = i
        slot[R] = slot[G] = slot[B] = slot[W] = 0
        run pixel
        pixel (c, i) = clamp255(slot[R]), clamp255(slot[G]), clamp255(slot[B]), clamp255(slot[W])
slot[F] += 1
show
```

Before `frame`, `I` and `C` are 0. All other slots keep their values from frame to frame; constants and params are
written by the loader only (params also by `PARAM_SET`).

The reverse order is for effects that move state along the strip in place (heat rising in a fire, for example).
It applies within each channel.

A DALHAL strip is one channel (`NC` = 1, `C` = 0). On the RP2040 every channel is one strand, so one effect covers
the whole tree: `C` is the angle around the pole and `I` the distance from the top. An effect that does not use `C`
shows the same picture on every strand (mirrored); `+ C * 65536 / NC` in a phase makes it rotate.

### 5.3 Fixed slots

There are no `in` or `out` ops. The first slots have fixed meanings:

| slot | name | set by | meaning |
|---|---|---|---|
| 0 | `I` | runtime | pixel index within the channel (pixel pass) |
| 1 | `N` | runtime | LED count per channel |
| 2 | `C` | runtime | channel (pixel pass), 0 on a DALHAL strip |
| 3 | `NC` | runtime | channel count, 1 on a DALHAL strip |
| 4 | `T` | runtime | ms since start |
| 5 | `DT` | runtime | ms since the last frame |
| 6 | `F` | runtime | frame counter |
| 7..10 | `R G B W` | the effect | output of the pixel pass, clamped to 0..255; `W` is ignored on RGB strips |
| 11.. | | compiler | params, constants, temporaries |

The loader rejects an instruction that writes slots 0..6.

### 5.4 Previous frame

The runtime keeps the last shown frame: 3 or 4 bytes per LED, before brightness. The `prev` op reads it, so fades,
trails and "darken everything a little each frame" need no array of their own. Its index is the LED index over
all channels, `C × N + I`.

### 5.5 Memory

One allocation after the arrays section is read:

```
[int slots][ArrayRef × nArr][frame steps][pixel steps][arrays]
```

The size is known from the header plus the LED count before anything is allocated (check 5). The previous frame
belongs to the strip, not to the effect, so it survives an effect switch.

### 5.6 Parameters and switching

- **Parameters:** a 32-bit store into the param's slot, clamped to its range; used from the next frame. They can be
  set from the cfg, a WebSocket command and the script engine.
- **Random numbers:** one xorshift32 generator per program (`x ^= x << 13; x ^= x >> 17; x ^= x << 5`), seeded
  with `0x2545F491` when the program is loaded, so the browser preview gives the same numbers.
- **Switching effect:** the new FXB is loaded into a new program in full. The strip swaps it in between two frames
  and frees the old one. If the load fails, the old effect keeps running and the error is logged.

### 5.7 Run guard

The strip measures the time of `frame` + `pixel` (not `show`). When it is above the frame budget (default 50 % of
the frame interval) for 8 frames in a row, the effect is stopped, the strip goes dark and the reason is logged and
reported to the GUI. A new effect, or a reload, starts it again.

## 6. Checks when loading

In this order; the first failure stops the load and is reported with the section and the record index (as FPB).

1. Magic, version, `headerSize ≥ 40`.
2. `opCount ≤` the firmware's table. (Also in the header: `nArr` above 32 fails check 4, `iSlots` below 11 check
   6.)
3. Each used op: index in range, not `RESERVED` or `REMOVED`, the arity and the fingerprint match.
4. Each array: a known type; `lenMul == 0` when it has initial data; the computed length is > 0 and below the limit.
5. `N ≥ minLeds`, and the memory fits (slots, steps, arrays) before any allocation.
6. Each constant and param slot is in range and is not a fixed slot (0..10); each param default is within its range.
7. The names section: exactly 1 + nParam names, each 1..31 bytes of `[A-Za-z0-9_]`.
8. Each instruction: the op is in the used-ops set, `n` equals its arity, every operand is in range for its kind,
   it does not write a runtime slot (0..6).
9. The CRC matches, checked at the end of the stream before the program can be used.
10. (`fxvm.c`) The stream is longer than the container, or ended before it was complete.

The record index of an error counts within its section; for check 6 the constants come first, then the params. For
check 8 it is the instruction index, `frame` first, then `pixel`. A runtime slot may be read by any op.

## 7. Op table, version 1

135 entries (`opCount`). The indices not listed are reserved. `fxvm.c` is the reference; this is what the JS
verifier must compute.

| group | index: op `signature` |
|---|---|
| core | 1 `mov i=i`, 2 `add i=ii`, 3 `sub i=ii`, 4 `mul i=ii`, 5 `div i=ii`, 6 `mod i=ii`, 7 `neg i=i`, 8 `abs i=i`, 9 `min i=ii`, 10 `max i=ii`, 11 `clamp i=iii`, 12 `select i=iii`, 13 `lt`, 14 `le`, 15 `gt`, 16 `ge`, 17 `eq`, 18 `ne`, 19 `and`, 20 `or`, 21 `xor` (13–21 `i=ii`), 22 `not i=i`, 23 `shl i=ii`, 24 `shr i=ii`, 25 `shru i=ii`, 26 `mulshr i=iic`, 27 `ldi i=c` |
| led math | 32 `sin8`, 33 `cos8`, 34 `sin16`, 35 `cos16`, 36 `tri8`, 37 `quad8`, 38 `cubic8` (32–38 `i=i`), 39 `scale8 i=ii`, 40 `scale16 i=ii`, 41 `lerp8 i=iii`, 42 `qadd8 i=ii`, 43 `qsub8 i=ii`, 44 `sqrt16 i=i`, 45 `beat8 i=ii`, 46 `beat16 i=ii` |
| color | 64 `hsv iii=iii`, 65 `hsv16 iii=iii`, 66 `wheel iii=i`, 67 `blend iii=iiiiiii`, 68 `pack i=iii`, 69 `unpack iii=i`, 70 `gamma8 i=i`, 71 `prev iiii=i` |
| random | 96 `random8 i=`, 97 `random16 i=`, 98 `randrange i=ii`, 99 `hash i=ii`, 100 `noise8 i=ii` |
| arrays | 128 `rd i=ai`, 129 `wr =aii`, 130 `rdw i=ai`, 131 `wrw =aii`, 132 `fill =ai`, 133 `shift =ai`, 134 `len i=a` |
| fused | 160 and up: reserved for super-instructions found by measuring real effects |

Flags: `prev`, the random ops (except `hash`, `noise8`) and the array ops (except `len`) are `STATEFUL`; the array
ops are `ARRAY`; all others are `PURE`.

### 7.1 Definitions

`a`, `b`, `c` are the read operands in order, `x` the first; results are int32. "Wraps" = two's complement
(through uint32). Every op reads all its inputs before it writes, so an output may be the same slot as an input.

- **core:** `add sub mul neg` wrap. `div`: 0 when `b` is 0, `-a` (wrapping) when `b` is -1, else C division
  (rounds toward 0). `mod`: 0 when `b` is 0 or -1, else C `%` (the sign of `a`). `abs`: `INT32_MIN` stays.
  `clamp(x, lo, hi)` = `x < lo ? lo : x > hi ? hi : x`. `select(c, a, b)` = `c != 0 ? a : b`. `lt … ne` give 1 or 0.
  `and or xor not` are bitwise. Shift counts are masked with 31: `shl` and `shru` are logical, `shr` arithmetic.
  `mulshr(a, b, k)` = `(a × b) >> (k & 63)` with a 64-bit product and an arithmetic shift. `ldi` loads the
  immediate (0..65535).
- **8-bit values** are taken as `& 255`; `scale8(i, s)` = `(i × (1 + s)) >> 8`.
- **led math:** `sin8(x)` = `SIN8[x & 255]`, `cos8(x)` = `SIN8[(x + 64) & 255]`. `sin16(x)`: `k = (x >> 8) & 255`,
  `f = x & 255`, `SIN16[k] + floor((SIN16[k+1 & 255] - SIN16[k]) × f / 256)`; `cos16(x)` = `sin16(x + 16384)`.
  The tables are in `fxvm_tables.h` (`SIN8` 0..255, `SIN16` ±32767, `GAMMA8` with γ 2.6). `tri8(x)` = `(x ≥ 128 ?
  255 - x : x) << 1`. `quad8` and `cubic8` are FastLED's `ease8InOutQuad` / `ease8InOutCubic` of `tri8(x)`.
  `scale16(i, s)` = `((i & 65535) × (1 + (s & 65535))) >> 16`. `lerp8(a, b, f)` = `a + floor((b - a) × f / 256)`.
  `qadd8` = `min(a + b, 255)`, `qsub8` = `max(a - b, 0)`. `sqrt16(x)` = floor of the square root, 0 for x ≤ 0.
  `beat8(t, speed)` / `beat16(t, speed)` = `trunc(t × speed / 1000)` (64 bit) `& 255` / `& 65535`: with `t` =
  slot `T`, `speed` is the step per second (65536 = one turn of a 16-bit angle).
- **color:** `hsv16(h, s, v)` with `h` 0..65535 = one turn (`s`, `v` & 255) is the integer formula of `fxvm.c`
  (the same as the built-in rainbow); `hsv(h, s, v)` = `hsv16((h & 255) << 8, s, v)`. `wheel(x)`: red → green →
  blue → red over 0..255 (the Adafruit wheel). `blend(r1, g1, b1, r2, g2, b2, f)` = `lerp8` per channel.
  `pack(r, g, b)` = `r << 16 | g << 8 | b` (each & 255), `unpack` the reverse. `gamma8(x)` = `GAMMA8[x & 255]`.
  `prev(idx)` = r, g, b of the last shown frame at LED `idx` = `C × N + I` (before brightness), `w` = 0; all 0 when
  `idx` is out of range.
- **random:** `random8` = `next() >> 24`, `random16` = `next() >> 16`, `randrange(lo, hi)` = `lo + ((next() >> 16)
  × (hi - lo)) >> 16` (`lo` when `hi ≤ lo`). `hash(x, seed)` = `mix32(x ^ seed × 0x9E3779B9) & 65535` with `mix32`
  = lowbias32. `noise8(x, y)`: value noise with `x`, `y` in Q8 (256 = one cell); the corners are
  `mix32(cx × 0x8DA6B343 ^ cy × 0xD8163841) & 255`, blended with `lerp8` at the smoothstep `f² (768 - 2f) >> 16`.
- **arrays:** `rd` out of range gives 0, `wr` out of range does nothing; `rdw` / `wrw` wrap the index (always
  positive); a store keeps the low 8 / 16 bits of a u8 / u16 array. `fill(a, v)` sets every entry. `shift(a, k)`:
  `a[i] = a[i - k]`, the places that open up become 0 (`k` > 0 moves towards higher indices). `len(a)` = its
  length.

The cost: the RP2040 render loop runs `frame` once and `pixel` 1600 times per frame. A typical effect has 5–15
steps per pixel. Measured on the RP2040 at 125 MHz: about 0.35 µs per step per LED, so 5 steps ≈ 3 ms and 15 steps
≈ 7 ms per frame for 1600 LEDs. In pc_sim (a PC, `-O0`) the rainbow takes about 0.1 ms per frame.

## 8. Source language

Built: the FX tab (`APIFrontendFiles/ext/fx/fxc.js`) compiles `.fxs` text to FXB. The language, the GUI and the speed of the
examples are in [FX_EFFECTS.md](FX_EFFECTS.md). In short:

```
fx rainbow
param speed = 2000 [10..65535]
state heat : u8[leds]                  // lenMul 1: one entry per LED over all channels
frame {
    base = beat16(t, speed)            // once per frame
}
pixel {
    r, g, b = hsv16(base + i * 256, 255, 255)
}
```

Every op of section 7 is a function, operators map to the core ops, `&& || ?:` to `select`. Invariant pixel
expressions are moved to the end of `frame` (`PURE`, 2.2).

## 9. Integration in DALHAL

- **Code:** `src/DALHAL/FX/` holds the loader, the program and the ops (`fxvm.h`, `fxvm.c`, `fxvm_tables.h`,
  plain C, the same files as in the RP2040 firmware; today only the pc_sim model of the RP2040 uses them). The
  ESP-IDF RMT output (`Drivers/WS2812`) and the Arduino NeoPixel output stay as they are.
- **WS2812 device:** a new optional field `fx` (a path in LittleFS, e.g. `/fx/rainbow.fxb`) and `params`. With
  `fx` the strip runs the FXB; without it the WS2812FX `mode` runs as today. Brightness, the color order, 400/800
  kHz and `ledcount` stay strip fields. Frame interval: a new field `fps` (default 50).
- **Files:** sources in `/fx/*.fxs`, compiled files next to them as `/fx/*.fxb`. The web UI compiles when a source
  is saved. A source edited in the raw Files tab is not compiled; the strip then reports that its FXB is older than
  its source.
- **Commands:** `hal/read/string/<uid>#ops` (3); `hal/write/string/<uid>#fx/<path>`, `#param/<name>/<value>`; `#status`
  reads the effect name, the params, the frame time and the last error.
- **Checks:** a device side check of an `.fxb` without loading it on a strip, as `hal/scripts/check` does for
  scripts (`hal/fx/check/<path>`), so the GUI shows the firmware's verdict before it saves.
- **Leaving WS2812FX:** when the effects people use exist as `.fxs` files, WS2812FX (~14.5 KB on ESP-IDF, plus its
  1.3 KB of RAM data) can be built out with a define and later removed.

### 9.1 RP2040 LED driver

The RP2040 project (pico-pio-multichannel-addressable-led) drives 16 strands of 100 LEDs each in parallel: one PIO state machine
puts out 16 bits per WS28xx bit time, fed by DMA from a bitplane buffer (16-bit words, one bit per channel), double
buffered.

- **Cores:**
  - **core1** is the render loop: `frame` + `pixel` for all channels into an RGB buffer, brightness and the
    current limit, the bit rotation (RGB to bitplanes), and the buffer swap. Its code and data run from RAM, so
    nothing it does waits for flash.
  - **core0** runs the link: UART RX/TX by DMA, frame decoding, the FXB push loader, params, status. A new
    program is loaded beside the running one and swapped in by core1 between two frames (5.6).
- **It only loads and runs.** The ESP32 (DALHAL) stores the `.fxs`/`.fxb` files, the GUI extension compiles, and
  the ESP32 sends the FXB over the link. The RP2040 still runs every check in section 6: a broken transfer or an
  FXB made for another op table must never stop it.
- **Op table:** the RP2040 firmware owns its own table. The GUI reads it through the ESP32 (`#ops` of the RP2040
  device; the ESP32 asks the RP2040 with `OPS_GET` and streams the answers on).
- **No storage of its own:** after a power cycle the RP2040 runs a built-in default effect (a rainbow) and reports
  "no effect loaded"; the ESP32 then sends the stored FXB again. The RP2040 flash is only written by a firmware
  update.
- **Firmware update in the field:** the ESP32 flashes the RP2040 over SWD (SWDIO, SWCLK and RUN wired to ESP32
  pins), so a new RP2040 firmware can be sent over WiFi and the RP2040 can never lock itself out.
- **Brightness cap:** one strand of 100 LEDs at full white is ~6 A, the tree runs on three 5 V 6.5 A supplies. The
  first version caps the brightness in software, as the original controller does, with a built-in safe cap from the
  boot. A dynamic limit (estimated current per supply, current sensors) can come later
  ([FX_LINK_PROTOCOL.md](FX_LINK_PROTOCOL.md) 5.5).
- **Run guard:** as 5.7; when it trips the RP2040 falls back to the default effect at low brightness instead of
  going dark (a tree that is dark looks broken), and reports it in the status.

## 10. Open questions

- A float group for chips with an FPU (ESP32, S3): useful for smooth easing, but the effects would then differ
  between chips. Version 1 stays integer only.
- Branches: version 1 only has `select`, which evaluates both sides (as FPB). Do effects need real `if` blocks to
  save time, e.g. to skip the work for dark pixels?
- Segments (several effects on parts of one strip, as WS2812FX has): one program per segment with its own `I` / `N`
  offset, or left out?
- RP2040: if one core is too slow, split the channels between the cores (0–7 / 8–15). Each core writes its own byte
  of every 16-bit bitplane word, so the bit rotation needs no lock either. Arrays with `lenMul` 1 are then shared,
  which is fine as long as an effect only touches its own channel's part.
- Should `frame` run more often than the strip is shown (fixed time step physics), or is `DT` enough?
- Can the step layout, the loader skeleton and the JS verifier be one shared library with FPB, with only the op
  tables different?

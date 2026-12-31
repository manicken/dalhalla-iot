# FX effects: the language and the FX tab

An FX effect is a small program that computes the colour of every LED, frame by frame. You write it as text (`.fxs`)
in the **FX** tab of the web UI. The tab compiles it to FXB bytecode (`.fxb`,
[FX_VM_SPEC.md](FX_VM_SPEC.md)), shows it live in the browser and runs it on an
[FX_RP2040](FX_RP2040.md) LED driver.

## The FX tab

The tab is an extension: `APIextensions/fx.zip`. Install it with the Extensions tab ([EXTENSIONS.md](EXTENSIONS.md)).

- **Files:** the effects in `/fx/*.fxs` on the device. The examples (rainbow, sparkle, fire, spiral, twinkle, fireworks, and
  colortest / rgbtest for the LED order) come with the extension. New starts from a template. Save writes both
  `/fx/<name>.fxs` and `/fx/<name>.fxb`.
- **LED type:** below the device, the bit timing of all strands (WS2812, or APA106 / PT9823 for the 5/8 mm LEDs,
  `#timing`) and the colour byte order of every strand (GRB = WS2812, RGB, RBG, GBR, BRG, BGR, `#order`), set on the
  device at once. Run colortest: every LED shows white → red → green → blue → white …; when the
  sequence is wrong, change the order until it is right, then "keep in cfg" stores it as `colorOrder`.
- **Compile:** the editor compiles while you type. Errors are marked on their line. The line under the editor shows
  the size, the steps per LED and per frame, the RAM, and an estimate of the time per frame on the RP2040. The
  estimate is about 0.35 µs per step per LED (measured at 125 MHz) and is compared with half the frame period. The
  line turns yellow when the effect is too slow for its fps (`fps` in the effect, else the fps of the device), because the RP2040 stops an effect that
  takes more than half the frame period 8 frames in a row (FX_VM_SPEC.md 5.7).
- **Preview:** the same VM as the RP2040, in JavaScript, bit for bit. "Tree 3D" (the default) draws the flagpole tree
  as a cone: every strand runs from the pole top (i = 0) straight down to the ground. Drag to turn it, use the wheel
  to zoom, double click for the start view. Its settings (kept in the browser): `width` = radius at the ground and
  `top` = radius at the pole top, both in % of the height, `spacing` = cm between the LEDs (0 = spread over the whole
  strand) with `height` = the pole in m (a strand shorter than the slope stops part way down, a longer one goes on along
  the ground), and `rotate` (off by default: turning the tree changes how
  an effect that moves around the pole looks, such as spiral).
  "Tree from above" draws the strands as rays; "strands side by side" draws them as columns. N (LEDs per strand) and NC (strands) can be
  set; when a device is selected its size is used.
- **Params:** a slider per param. The values are kept by name when the effect is compiled again.
- **Device:** select an FX_RP2040. Its status is read every 3 s. A warning is shown when the op table of the
  device is not the one the compiler was built for (`opHash` in the status).
  - **▶ send to device:** save, `#fx/fx/<name>.fxb`, wait until it runs, then send the params that are not at
    their default.
  - **live:** every slider change is sent at once (`#param/<name>/<value>`), only while the device runs this effect.
  - **built-in:** back to the built-in effect of the RP2040 (`#fxdefault`).
  - **keep in cfg:** sets `fx` of the device in `/hal/cfg.json`, so the effect starts after a reboot.

## A first effect

```
// A rainbow that turns slowly.
fx rainbow
param speed  = 2000 [10..65535]   // hue steps per second (65536 = one turn)
param spread = 256  [0..4096]     // how much of the hue circle one strand shows, of 256

frame {
    base = beat16(t, speed)       // once per frame
}
pixel {
    r, g, b = hsv16(base + i * spread * 256 / n, 255, 255)   // once per LED
}
```

`frame` runs once per frame, `pixel` once per LED. The pixel block reads where it is (`i`, `c`, `led`) and writes
the colour (`r`, `g`, `b`, and `w` for RGBW strips).

## The source

The top level is a list of declarations, one per line. `//` starts a comment.

| declaration | |
|---|---|
| `fx <name>` | the effect name: `[A-Za-z0-9_]`, 1..31 characters |
| `param <name> = <def> [<min>..<max>]` | a value that can be set from the GUI, the cfg or `#param/<name>/<value>`; it is clamped to the range |
| `const <name> = <expr>` | a name for a constant number |
| `state <name> : u8\|u16\|i32 [<len>]` | an array that keeps its values from frame to frame; it starts at 0 |
| `state <name> : u8 [4] = { 1, 2, 3, 4 }` | an array with initial data (only with a fixed length) |
| `order reverse` | the pixel pass runs from `n - 1` down to `0`, e.g. to move a state array upwards in place |
| `minleds <expr>` | the device must have at least this many LEDs per strand |
| `fps <expr>` | the frames per second the effect is made for (1..100). The device sets it when the effect is loaded; without it the device uses its cfg `fps`. Use it for effects that change per frame (fire) and effects too heavy for 50 fps |
| `frame { ... }` | statements run once per frame |
| `pixel { ... }` | statements run once per LED |

The length of a state is a constant, `leds` (one entry per LED over all strands), or `k * leds + m`.

### Built-in names

| name | |
|---|---|
| `i` | the LED in the strand, 0..n-1 (pixel only) |
| `c` | the strand, 0..nc-1 (pixel only) |
| `led` | `c * n + i`, the LED over all strands (pixel only), the index for `prev` and `leds` arrays |
| `n`, `nc` | LEDs per strand, strands |
| `t` | time in ms since the effect started |
| `dt` | ms since the last frame |
| `f` | frame number |
| `r`, `g`, `b`, `w` | the colour of this LED, 0..255 (written in pixel) |

These cannot be written, except `r g b w`.

### Statements

```
x = e
x += e                  // also -= *= /= %= &= |= ^= <<= >>=
r, g, b = hsv(h, s, v)  // ops with several results; _ drops one: pr, pg, pb, _ = prev(led)
heat[k] = e             // array store (out of range does nothing)
fill(heat, 0)           // ops without a result: wr, wrw, fill, shift
```

A new name on the left is a variable. Variables are 32-bit integers, start at 0 and keep their value from frame to
frame (and from LED to LED).

### Expressions

Integers only (32 bit, wrapping). Numbers are decimal or `0x..`.

- Operators with C precedence: `* / % + - << >> >>> & ^ | < <= > >= == != && || ?:` and unary `- ~ !`.
  `>>` is arithmetic, `>>>` logical. `/` and `%` by 0 give 0.
- `&&`, `||` and `?:` evaluate both sides (they become `select`): no side effects should depend on them.
- `heat[k]` reads an array; out of range gives 0.
- Every op of the table is a function: `sin8(x)`, `beat16(t, speed)`, `scale8(v, s)`, `random8()`, `noise8(x, y)`,
  ... The list and the exact definitions are in [FX_VM_SPEC.md](FX_VM_SPEC.md) section 7.
- `prev(led)` gives r, g, b, w of the last shown frame at that LED: the way to fade things out.

### What the compiler does for you

- Constant expressions are computed when compiling.
- A pixel expression that is the same for every LED (numbers, consts, params, `t dt f n nc`, variables not written
  in pixel) is moved to the end of frame and runs once per frame. `hsv16(hue, 255, 40)` in pixel, with `hue` set
  in frame, costs nothing per LED.
- `led` is only computed when it is used.

## Speed

The cost is the number of steps in `pixel` × the number of LEDs. On the RP2040 at 125 MHz one step takes about
0.35 µs per LED:

| effect | steps per LED | 1600 LEDs |
|---|---|---|
| twinkle | 9 | ≈ 5 ms |
| rainbow | 5 | ≈ 3 ms |
| spiral | 15 | ≈ 8 ms |
| sparkle | 15 | ≈ 7 ms (measured) |
| fire | 36 | ≈ 20 ms: needs ≤ 30 fps (`fps 30` in the file) |
| fireworks | 30 | ≈ 17 ms: `fps 25` in the file |

The limit is half the frame period: 10 ms at 50 fps, 16 ms at 30 fps. Ways to make an effect cheaper: work in frame
instead of pixel, use `hsv` / `sin8` (one step) instead of own formulas, use a `u8` state array instead of
recomputing, a lower fps (`fps` in the effect).

## Tests

`node tools/fxtest/fxtest.js <fxrun> <files> [--n 100 --nc 16 --frames 60 --dt 20]` compiles `.fxs` files (or takes `.fxb`) and runs them in the JS VM and in
the C VM (`fxvm.c`, through `tools/fxtest/fxrun.c`), frame by frame, and compares the CRC of every frame. Build
the C runner first:

```
gcc -O2 -Isrc/DALHAL/FX -o fxrun tools/fxtest/fxrun.c src/DALHAL/FX/fxvm.c
```

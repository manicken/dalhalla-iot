# FX example effects

FXB programs for the FX VM ([docs/FX_VM_SPEC.md](../docs/FX_VM_SPEC.md)), used by the
[FX_RP2040](../docs/FX_RP2040.md) device.

| file | |
|---|---|
| `rainbow.fxb` | the built-in rainbow of the RP2040 as an FXB program (params `speed`, `spread`, `rotate`, `sat`, `val`) |
| `sparkle.fxb` | white sparkles that fade out over a dim moving hue (params `density`, `fade`, `huespeed`) |
| `bad.fxb` | writes a runtime slot: the RP2040 must reject it (check 8), a test of the error path |

**Install:** unpack `fx-examples.zip` in the root of LittleFS (Files tab, select `/`, `⇪ unzip`). Its entries are
`fx/<file>.fxb`, so the folder `/fx` is made by the unzip.

The sources of the effects are in `APIFrontendFiles/ext/fx/examples/*.fxs`: the FX tab of the web UI compiles them
([FX_EFFECTS.md](../docs/FX_EFFECTS.md)), and `rainbow.fxs` / `sparkle.fxs` give exactly these files. `bad.fxb` is
written by `test/mkfxb.c` in the RP2040 firmware repo. After a change, `python tools/pack_fs_zips.py` builds the zip
again.

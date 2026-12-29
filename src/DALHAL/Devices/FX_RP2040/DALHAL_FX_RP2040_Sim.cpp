/*
  Dalhalla IoT — JSON-configured HAL/DAL + Script Engine
  HAL = Hardware Abstraction Layer
  DAL = Device Abstraction Layer

  Provides IoT firmware building blocks for home automation and smart sensors.

  Copyright (C) 2026 Jannik Svensson

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program. If not, see <https://www.gnu.org/licenses/>.
*/

#include "DALHAL_FX_RP2040_Sim.h"

#if defined(DALHAL_DEVICE_FX_RP2040) && defined(DALHAL_BACKEND_PC)

#include <Arduino.h> // millis
#include <chrono>
#include <cstdlib>
#include <cstring>

namespace DALHAL {

    namespace L = Drivers::FX_Link;

    struct SimParam { const char* name; int32_t def, min, max; };
    static const SimParam simParams[] = {   // fx_core.c of the RP2040 firmware
        { "speed",  6554, -65535, 65535 },
        { "spread", 655,  -32768, 32767 },
        { "rotate", 0,    -32768, 32767 },
        { "sat",    255,  0,      255   },
        { "val",    255,  0,      255   },
    };

    FX_RP2040_Sim::FX_RP2040_Sim(FX_RP2040* owner) {
        (void)owner;
        rgb = (uint8_t*)calloc(2, (size_t)CHANNELS * LEDS * 3);
        Reboot();
        resetReason = 0; // power-on
    }

    FX_RP2040_Sim::~FX_RP2040_Sim() {
        if (xferActive) fxvm_loader_abort(&loader);
        fxvm_free(prog);
        free(rgb);
    }

    void FX_RP2040_Sim::Reboot() {
        bootId = (uint16_t)(rand() & 0xFFFF);
        resetReason = 2; // RUN pin
        bootMs = millis();
        brightness = 255; maxBrightness = 32; fps = 50; flags = 1; settingsSet = 0; skip = 0;
        for (int i = 0; i < PARAMS; i++) params[i] = simParams[i].def;
        lastSeq = lastType = -1;
        lastTxLen = 0;
        outHead = outTail = 0;
        // no storage: after a boot the built-in rainbow runs and no FXB is loaded
        if (xferActive) { fxvm_loader_abort(&loader); xferActive = false; }
        fxvm_free(prog);
        prog = nullptr;
        effectLoaded = 0; effectCrc = 0;
        frameUsAvg = frameUsMax = 0;
        memset(lastErr, 0, sizeof(lastErr));
    }

    /** renders the loaded program at fps (the built-in rainbow is not rendered: its answers are enough) */
    void FX_RP2040_Sim::Loop() {
        if (prog == nullptr || rgb == nullptr) return;
        const uint32_t now = millis();
        if ((uint32_t)(now - lastFrameMs) < 1000u / (fps ? fps : 1)) return;
        const uint32_t dt = now - lastFrameMs;
        lastFrameMs = now;
        uint8_t* bufCur = rgb + (size_t)cur * CHANNELS * LEDS * 3;
        uint8_t* bufPrev = rgb + (size_t)(cur ^ 1) * CHANNELS * LEDS * 3;
        const auto t0 = std::chrono::steady_clock::now();
        fxvm_render(prog, LEDS - skip, CHANNELS, (int32_t)(now - startMs), (int32_t)dt, bufPrev, bufCur);
        const uint32_t us = (uint32_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
        cur ^= 1;
        frameUsAvg = (uint16_t)(frameUsAvg ? (frameUsAvg * 15u + (us > 0xFFFF ? 0xFFFF : us)) / 16u : (us > 0xFFFF ? 0xFFFF : us));
        if (us > frameUsMax) frameUsMax = (uint16_t)(us > 0xFFFF ? 0xFFFF : us);
    }

    void FX_RP2040_Sim::put(const uint8_t* data, int len) {
        for (int i = 0; i < len; i++) {
            const size_t next = (outHead + 1) % OUT_SIZE;
            if (next == outTail) return;
            out[outHead] = data[i];
            outHead = next;
        }
    }

    size_t FX_RP2040_Sim::Read(uint8_t* buf, size_t len) {
        size_t n = 0;
        while (n < len && outTail != outHead) { buf[n++] = out[outTail]; outTail = (outTail + 1) % OUT_SIZE; }
        return n;
    }

    void FX_RP2040_Sim::Receive(const uint8_t* data, size_t len) {
        if (!connected) return;
        for (size_t i = 0; i < len; i++) {
            if (!rx.Push(data[i])) continue;
            const uint8_t type = rx.Type(), seq = rx.Seq();
            if (seq == lastSeq && type == lastType && lastTxLen > 0) { put(lastTx, lastTxLen); continue; }
            handle(type, seq, rx.Payload(), rx.PayloadLen());
            lastSeq = seq;
            lastType = type;
        }
    }

    void FX_RP2040_Sim::answer(uint8_t type, uint8_t seq, const L::Writer& w) {
        lastTxLen = L::BuildFrame(type, seq, w.buf, w.len, lastTx);
        put(lastTx, lastTxLen);
    }

    static void putStr(L::Writer& w, const char* s) {
        const size_t n = strlen(s);
        w.u8((uint32_t)n);
        for (size_t i = 0; i < n; i++) w.u8((uint8_t)s[i]);
    }

    void FX_RP2040_Sim::handle(uint8_t type, uint8_t seq, const uint8_t* p, int n) {
        L::Writer w;
        L::Reader r(p, n);
        const uint8_t ans = (uint8_t)(type | L::ANSWER);
        auto nak = [&](uint8_t code, uint8_t section, uint16_t record) {
            L::Writer e; e.u8(code); e.u8(section); e.u16(record);
            lastErr[0] = code; lastErr[1] = section; lastErr[2] = (uint8_t)record; lastErr[3] = (uint8_t)(record >> 8);
            answer(L::NAK, seq, e);
        };
        switch (type) {
            case L::PING:
                if (n != 0) break;
                w.u8(1); w.u8(FXVM_VERSION); w.u8(CHANNELS); w.u16(LEDS);
                w.u16(fxvm_op_count()); w.u32(fxvm_op_hash()); w.u32(0x00000200u);
                putStr(w, "dalhal-fx-rp2040 (sim)");
                answer(ans, seq, w);
                return;
            case L::OPS_GET: {
                if (n != 2) break;
                const uint32_t first = r.u16(), count = fxvm_op_count();
                if (first >= count) { nak(L::NAK_BAD_INDEX, 0, (uint16_t)first); return; }
                w.u16(count);
                const int rowsAt = w.len;
                w.u8(0);
                uint8_t rows = 0;
                for (uint32_t i = first; i < count; i++) {
                    const fxvm_opdef_t* d = fxvm_op(i);
                    if (!d) continue;
                    if (w.len + 6 + (int)strlen(d->name) + (int)strlen(d->sig) > L::MAX_PAYLOAD) break;
                    w.u8(i); w.u8(d->flags); w.u16(fxvm_op_fp(d->name, d->sig)); putStr(w, d->name); putStr(w, d->sig);
                    rows++;
                }
                w.buf[rowsAt] = rows;
                answer(ans, seq, w);
                return;
            }
            case L::FX_BEGIN: {
                if (n != 8) break;
                const uint32_t size = r.u32();
                if (xferActive) { fxvm_loader_abort(&loader); xferActive = false; }
                if (size == 0 || size > FXB_MAX) { nak(L::NAK_TOO_BIG, 0, 0); return; }
                fxvm_loader_begin(&loader, LEDS, CHANNELS, MAX_ALLOC);
                xferActive = true; xferSize = size; xferCrc = r.u32(); xferNext = 0;
                w.u32(FXB_MAX);
                answer(ans, seq, w);
                return;
            }
            case L::FX_DATA: {
                if (n < 4) break;
                if (!xferActive) { nak(L::NAK_NO_TRANSFER, 0, 0); return; }
                const uint32_t off = r.u32(), len = (uint32_t)n - 4;
                if (off != xferNext) { nak(L::NAK_BAD_OFFSET, 0, (uint16_t)xferNext); return; }
                if (off + len > xferSize) { nak(L::NAK_BAD_LENGTH, 0, (uint16_t)n); return; }
                const uint8_t e = fxvm_loader_feed(&loader, p + 4, len);
                if (e) { xferActive = false; nak(L::NAK_FXB_REJECTED, e, loader.errRecord); return; }
                xferNext += len;
                w.u32(xferNext);
                answer(ans, seq, w);
                return;
            }
            case L::FX_END: {
                if (n != 0) break;
                if (!xferActive) { nak(L::NAK_NO_TRANSFER, 0, 0); return; }
                xferActive = false;
                if (xferNext != xferSize) { fxvm_loader_abort(&loader); nak(L::NAK_BAD_LENGTH, 0, (uint16_t)xferNext); return; }
                fxvm_prog_t* np = fxvm_loader_end(&loader);
                if (!np) { nak(L::NAK_FXB_REJECTED, loader.err, loader.errRecord); return; }
                if (np->fileCrc != xferCrc) { fxvm_free(np); nak(L::NAK_CRC, 0, 0); return; }
                fxvm_free(prog);
                prog = np;
                effectLoaded = 1; effectCrc = np->fileCrc;
                startMs = lastFrameMs = millis();
                frameUsAvg = frameUsMax = 0;
                w.u8(np->nParam); putStr(w, np->name);
                answer(ans, seq, w);
                return;
            }
            case L::FX_DEFAULT:
                if (n != 0) break;
                if (xferActive) { fxvm_loader_abort(&loader); xferActive = false; }
                fxvm_free(prog);
                prog = nullptr;
                effectLoaded = 0; effectCrc = 0;
                answer(ans, seq, w);
                return;
            case L::PARAM_SET: {
                if (n != 5) break;
                const uint8_t idx = (uint8_t)r.u8();
                int32_t v = (int32_t)r.u32();
                if (prog) {
                    if (idx >= prog->nParam) { nak(L::NAK_BAD_INDEX, 0, idx); return; }
                    v = fxvm_param_set(prog, idx, v);
                } else {
                    if (idx >= PARAMS) { nak(L::NAK_BAD_INDEX, 0, idx); return; }
                    if (v < simParams[idx].min) v = simParams[idx].min;
                    if (v > simParams[idx].max) v = simParams[idx].max;
                    params[idx] = v;
                }
                w.u32((uint32_t)v);
                answer(ans, seq, w);
                return;
            }
            case L::PARAM_GET: {
                if (n != 1) break;
                const uint8_t idx = (uint8_t)r.u8();
                if (prog) {
                    if (idx >= prog->nParam) { nak(L::NAK_BAD_INDEX, 0, idx); return; }
                    const fxvm_param_t& d = prog->params[idx];
                    w.u32((uint32_t)fxvm_param_get(prog, idx)); w.u32((uint32_t)d.min); w.u32((uint32_t)d.max);
                    putStr(w, d.name);
                } else {
                    if (idx >= PARAMS) { nak(L::NAK_BAD_INDEX, 0, idx); return; }
                    w.u32((uint32_t)params[idx]); w.u32((uint32_t)simParams[idx].min); w.u32((uint32_t)simParams[idx].max);
                    putStr(w, simParams[idx].name);
                }
                answer(ans, seq, w);
                return;
            }
            case L::SETTINGS: {
                if (n != 4 && (n < 6 || n > 22)) break; // 6+k: + skip u16 + k colour orders (flags bit 1 = reverse), as the RP2040 firmware
                brightness = (uint8_t)r.u8();
                const uint8_t m = (uint8_t)r.u8();
                maxBrightness = m > HARD_MAX ? HARD_MAX : m;
                const uint8_t f = (uint8_t)r.u8();
                fps = f < 1 ? 1 : (f > 100 ? 100 : f);
                flags = (uint8_t)(r.u8() & 7); // bit 2: APA106 timing (only the PIO program on the RP2040)
                skip = n >= 6 ? (uint16_t)r.u16() : 0;
                if (skip > LEDS - 1) skip = LEDS - 1;
                settingsSet = 1;
                w.u8(brightness); w.u8(maxBrightness); w.u8(fps); w.u8(flags);
                if (n >= 6) {
                    w.u16(skip);
                    for (uint8_t c = 0; 6 + c < n; c++) { const uint8_t o = (uint8_t)r.u8(); w.u8(o < 6 ? o : 0); } // the orders as applied (no LED bytes here)
                }
                answer(ans, seq, w);
                return;
            }
            case L::STATUS:
                if (n != 0) break;
                w.u16(bootId); w.u8(resetReason); w.u8(prog ? 1 : 0); w.u8(effectLoaded); w.u32(effectCrc);
                w.u16(prog ? frameUsAvg : 1800); w.u16(prog ? frameUsMax : 2100); w.u8(fps); w.u8(0); w.u8(settingsSet);
                w.u16(0); for (int i = 0; i < 4; i++) w.u8(lastErr[i]);
                w.u32((millis() - bootMs) / 1000);
                w.u32(0); w.u32((millis() - bootMs) / 3); // pioStalls, framesOut (~3.3 ms per frame on the RP2040)
                answer(ans, seq, w);
                return;
            case L::STATS_RESET:
                if (n != 0) break;
                frameUsMax = 0;
                memset(lastErr, 0, sizeof(lastErr));
                answer(ans, seq, w);
                return;
            default:
                nak(L::NAK_UNKNOWN_TYPE, 0, 0);
                return;
        }
        nak(L::NAK_BAD_LENGTH, 0, (uint16_t)n);
    }

}

#endif

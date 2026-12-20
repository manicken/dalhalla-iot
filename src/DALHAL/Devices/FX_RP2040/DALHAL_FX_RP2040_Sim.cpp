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
        Reboot();
        resetReason = 0; // power-on
    }

    void FX_RP2040_Sim::Reboot() {
        bootId = (uint16_t)(rand() & 0xFFFF);
        resetReason = 2; // RUN pin
        bootMs = millis();
        brightness = 255; maxBrightness = 32; fps = 50; flags = 1; settingsSet = 0;
        for (int i = 0; i < PARAMS; i++) params[i] = simParams[i].def;
        lastSeq = lastType = -1;
        lastTxLen = 0;
        outHead = outTail = 0;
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
        auto nak = [&](uint8_t code, uint16_t record) {
            L::Writer e; e.u8(code); e.u8(0); e.u16(record);
            answer(L::NAK, seq, e);
        };
        switch (type) {
            case L::PING:
                if (n != 0) break;
                w.u8(1); w.u8(0); w.u8(16); w.u16(100); w.u16(0); w.u32(0); w.u32(0x00000100u);
                putStr(w, "dalhal-fx-rp2040 (sim)");
                answer(ans, seq, w);
                return;
            case L::PARAM_SET: {
                if (n != 5) break;
                const uint8_t idx = (uint8_t)r.u8();
                if (idx >= PARAMS) { nak(L::NAK_BAD_INDEX, idx); return; }
                int32_t v = (int32_t)r.u32();
                if (v < simParams[idx].min) v = simParams[idx].min;
                if (v > simParams[idx].max) v = simParams[idx].max;
                params[idx] = v;
                w.u32((uint32_t)v);
                answer(ans, seq, w);
                return;
            }
            case L::PARAM_GET: {
                if (n != 1) break;
                const uint8_t idx = (uint8_t)r.u8();
                if (idx >= PARAMS) { nak(L::NAK_BAD_INDEX, idx); return; }
                w.u32((uint32_t)params[idx]); w.u32((uint32_t)simParams[idx].min); w.u32((uint32_t)simParams[idx].max);
                putStr(w, simParams[idx].name);
                answer(ans, seq, w);
                return;
            }
            case L::SETTINGS: {
                if (n != 4) break;
                brightness = (uint8_t)r.u8();
                const uint8_t m = (uint8_t)r.u8();
                maxBrightness = m > HARD_MAX ? HARD_MAX : m;
                const uint8_t f = (uint8_t)r.u8();
                fps = f < 1 ? 1 : (f > 100 ? 100 : f);
                flags = (uint8_t)(r.u8() & 1);
                settingsSet = 1;
                w.u8(brightness); w.u8(maxBrightness); w.u8(fps); w.u8(flags);
                answer(ans, seq, w);
                return;
            }
            case L::STATUS:
                if (n != 0) break;
                w.u16(bootId); w.u8(resetReason); w.u8(0); w.u8(0); w.u32(0);
                w.u16(1800); w.u16(2100); w.u8(fps); w.u8(0); w.u8(settingsSet);
                w.u16(0); w.u8(0); w.u8(0); w.u16(0);
                w.u32((millis() - bootMs) / 1000);
                answer(ans, seq, w);
                return;
            case L::STATS_RESET:
                if (n != 0) break;
                answer(ans, seq, w);
                return;
            default:
                nak(L::NAK_UNKNOWN_TYPE, 0);
                return;
        }
        nak(L::NAK_BAD_LENGTH, (uint16_t)n);
    }

}

#endif

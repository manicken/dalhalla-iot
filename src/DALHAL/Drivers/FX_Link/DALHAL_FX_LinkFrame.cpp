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

#include "DALHAL_FX_LinkFrame.h"

namespace Drivers { namespace FX_Link {

    uint16_t Crc16(const uint8_t* data, uint32_t len) {
        uint16_t crc = 0xFFFF;
        for (uint32_t i = 0; i < len; i++) {
            crc ^= (uint16_t)(data[i] << 8);
            for (int b = 0; b < 8; b++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
        return crc;
    }

    int CobsEncode(const uint8_t* in, int len, uint8_t* out) {
        int o = 1, codeIdx = 0;
        uint8_t code = 1;
        for (int i = 0; i < len; i++) {
            if (in[i] == 0) {
                out[codeIdx] = code; codeIdx = o++; code = 1;
            } else {
                out[o++] = in[i];
                if (++code == 0xFF) { out[codeIdx] = code; codeIdx = o++; code = 1; }
            }
        }
        out[codeIdx] = code;
        return o;
    }

    int CobsDecode(const uint8_t* in, int len, uint8_t* out, int outMax) {
        int i = 0, o = 0;
        while (i < len) {
            const uint8_t code = in[i++];
            if (code == 0) return -1;
            for (int k = 1; k < code; k++) {
                if (i >= len || o >= outMax) return -1;
                out[o++] = in[i++];
            }
            if (code != 0xFF && i < len) {
                if (o >= outMax) return -1;
                out[o++] = 0;
            }
        }
        return o;
    }

    int BuildFrame(uint8_t type, uint8_t seq, const uint8_t* payload, int len, uint8_t* out) {
        uint8_t raw[MAX_FRAME];
        if (len < 0 || len > MAX_PAYLOAD) return 0;
        raw[0] = type;
        raw[1] = seq;
        for (int i = 0; i < len; i++) raw[2 + i] = payload[i];
        const uint16_t crc = Crc16(raw, (uint32_t)(2 + len));
        raw[2 + len] = (uint8_t)crc;
        raw[3 + len] = (uint8_t)(crc >> 8);
        int n = CobsEncode(raw, 4 + len, out);
        out[n++] = 0;
        return n;
    }

    bool FrameReceiver::Push(uint8_t b) {
        if (b != 0) {
            if (encLen < MAX_ENCODED) enc[encLen++] = b;
            else overflow = true; // too long: dropped up to the next 0x00
            return false;
        }
        const int n = (overflow || encLen == 0) ? -1 : CobsDecode(enc, encLen, raw, MAX_FRAME);
        const bool hadData = encLen > 0 || overflow;
        encLen = 0;
        overflow = false;
        if (n < 4) { if (hadData) crcErrors++; return false; }
        const uint16_t crc = (uint16_t)(raw[n - 2] | (raw[n - 1] << 8));
        if (Crc16(raw, (uint32_t)(n - 2)) != crc) { crcErrors++; return false; }
        rawLen = n;
        return true;
    }

} }

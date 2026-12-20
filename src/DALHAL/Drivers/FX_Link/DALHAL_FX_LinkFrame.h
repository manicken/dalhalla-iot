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

/*
  Framing and message numbers of the FX link to the RP2040 LED driver (docs/FX_LINK_PROTOCOL.md):
  COBS + a 0x00 delimiter, CRC-16/CCITT-FALSE. The same code as link_frame.c of the RP2040 firmware
  (pico-pio-multichannel-addressable-led), keep both the same.
*/

#pragma once

#include <cstdint>

namespace Drivers { namespace FX_Link {

    constexpr int MAX_PAYLOAD = 512;
    constexpr int MAX_FRAME = MAX_PAYLOAD + 4;                  // type, seq, payload, crc16
    constexpr int MAX_ENCODED = MAX_FRAME + MAX_FRAME / 254 + 2; // COBS overhead + the 0x00

    enum Msg : uint8_t {
        PING = 0x01, OPS_GET = 0x02,
        FX_BEGIN = 0x10, FX_DATA = 0x11, FX_END = 0x12, FX_DEFAULT = 0x13,
        PARAM_SET = 0x20, PARAM_GET = 0x21, SETTINGS = 0x22, POWER = 0x23, TEST = 0x24,
        STATUS = 0x30, STATS_RESET = 0x31,
        ANSWER = 0x80, // bit 7 of the type of an answer
        NAK = 0xFF,
    };
    enum Nak : uint8_t {
        NAK_UNKNOWN_TYPE = 1, NAK_BAD_LENGTH = 2, NAK_TOO_BIG = 3, NAK_BAD_OFFSET = 4, NAK_NO_TRANSFER = 5,
        NAK_FXB_REJECTED = 6, NAK_CRC = 7, NAK_BAD_INDEX = 8,
    };

    uint16_t Crc16(const uint8_t* data, uint32_t len);
    /** COBS without the 0x00 delimiter; returns the output length */
    int CobsEncode(const uint8_t* in, int len, uint8_t* out);
    /** returns the output length, -1 on a bad encoding or a too small out */
    int CobsDecode(const uint8_t* in, int len, uint8_t* out, int outMax);
    /** type, seq, payload -> crc appended, COBS encoded, 0x00 appended; returns the bytes to send (0 = too long) */
    int BuildFrame(uint8_t type, uint8_t seq, const uint8_t* payload, int len, uint8_t* out);

    /** collects received bytes into frames: Push returns true when a frame with a good CRC is complete */
    class FrameReceiver {
    public:
        bool Push(uint8_t b);
        uint8_t Type() const { return raw[0]; }
        uint8_t Seq() const { return raw[1]; }
        const uint8_t* Payload() const { return raw + 2; }
        int PayloadLen() const { return rawLen - 4; }
        uint32_t CrcErrors() const { return crcErrors; }
    private:
        uint8_t enc[MAX_ENCODED];
        int encLen = 0;
        bool overflow = false;
        uint8_t raw[MAX_FRAME];
        int rawLen = 0;
        uint32_t crcErrors = 0;
    };

    /** little-endian payload helpers */
    struct Writer {
        uint8_t buf[MAX_PAYLOAD];
        int len = 0;
        void u8(uint32_t v) { if (len < MAX_PAYLOAD) buf[len++] = (uint8_t)v; }
        void u16(uint32_t v) { u8(v); u8(v >> 8); }
        void u32(uint32_t v) { u16(v); u16(v >> 16); }
    };
    struct Reader {
        const uint8_t* p;
        int len;
        int pos = 0;
        bool ok = true;
        Reader(const uint8_t* p, int len) : p(p), len(len) {}
        uint32_t u8() { if (pos + 1 > len) { ok = false; return 0; } return p[pos++]; }
        uint32_t u16() { uint32_t a = u8(); return a | (u8() << 8); }
        uint32_t u32() { uint32_t a = u16(); return a | (u16() << 16); }
        /** a str (len u8 + bytes) into out (zero terminated, cut to outSize - 1) */
        void str(char* out, int outSize) {
            int n = (int)u8();
            for (int i = 0; i < n; i++) { char c = (char)u8(); if (i < outSize - 1) out[i] = c; }
            out[n < outSize - 1 ? n : outSize - 1] = 0;
        }
    };

} }

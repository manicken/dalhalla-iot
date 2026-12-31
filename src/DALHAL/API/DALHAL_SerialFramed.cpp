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

#include "DALHAL_SerialFramed.h"

#if DALHAL_SERIAL_FRAMED

#include <Arduino.h> // Serial
#include <stdio.h>
#include <stdlib.h> // malloc
#include <string>

#include <DALHAL/API/DALHAL_CommandExecutor.h> // g_pending
#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>

namespace DALHAL {
namespace SerialFramed {

    static constexpr uint8_t SLIP_END = 0xC0, SLIP_ESC = 0xDB, SLIP_ESC_END = 0xDC, SLIP_ESC_ESC = 0xDD;

    // ---- the port: Serial of the Arduino core (Teensy: USB, binary safe as it is), or the binary path of ESP-IDF ----
#if defined(DALHAL_BACKEND_ESPIDF)
    static bool PortBegin(uint32_t baud) { return Serial.binaryBegin(baud); }
    static void PortEnd() { Serial.binaryEnd(); }
    static int PortRead(uint8_t* buf, size_t max) { return Serial.binaryRead(buf, max); }
    static void PortWrite(const uint8_t* data, size_t len) { Serial.binaryWrite(data, len); }
#else
    static bool PortBegin(uint32_t baud) { (void)baud; return true; } // USB (Teensy, Pico: raw stdio): the speed does not matter

    static void PortEnd() {}
    static int PortRead(uint8_t* buf, size_t max) {
        size_t n = 0;
        while (n < max && Serial.available() > 0) {
            const int c = Serial.read();
            if (c < 0) break;
            buf[n++] = (uint8_t)c;
        }
        return (int)n;
    }
    static void PortWrite(const uint8_t* data, size_t len) { Serial.write(data, len); }
#endif

    static bool s_active = false;
    static bool s_startRequest = false;
    static uint32_t s_startBaud = 0;
    static uint8_t s_rx[DALHAL_SERIAL_FRAMED_MAX + 3]; // type + payload + crc16
    static uint32_t s_rxLen = 0;
    static bool s_rxEsc = false;
    static bool s_rxOverflow = false;
    static uint32_t s_lastFrameMs = 0;

    /** CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF (the init is the crc argument of the first call) */
    static uint16_t Crc16(uint16_t crc, const uint8_t* data, size_t len) {
        for (size_t i = 0; i < len; i++) {
            crc ^= (uint16_t)data[i] << 8;
            for (uint32_t b = 0; b < 8; b++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
        return crc;
    }

    /** SLIP encoded bytes: the whole frame in one buffer, written at once (ESP32: other tasks print to the same port,
        one write is never split by them); without memory in pieces of a small buffer */
    struct FrameWriter {
        uint8_t small[64];
        uint8_t* buf = small;
        size_t cap = sizeof(small);
        size_t n = 0;
        explicit FrameWriter(size_t payloadLen) {
            const size_t worst = 2 * (payloadLen + 3) + 2; // everything escaped + two END
            if (worst > cap) {
                uint8_t* p = static_cast<uint8_t*>(malloc(worst));
                if (p != nullptr) { buf = p; cap = worst; }
            }
        }
        ~FrameWriter() { if (buf != small) free(buf); }
        void Flush() { if (n) PortWrite(buf, n); n = 0; }
        void Raw(uint8_t b) { if (n + 1 > cap) Flush(); buf[n++] = b; }
        void Put(uint8_t b) {
            if (n + 2 > cap) Flush();
            if (b == SLIP_END) { buf[n++] = SLIP_ESC; buf[n++] = SLIP_ESC_END; }
            else if (b == SLIP_ESC) { buf[n++] = SLIP_ESC; buf[n++] = SLIP_ESC_ESC; }
            else buf[n++] = b;
        }
    };

    static void SendFrame(uint8_t type, const uint8_t* payload, size_t len) {
        uint16_t crc = Crc16(0xFFFF, &type, 1);
        crc = Crc16(crc, payload, len);
        FrameWriter w(len);
        w.Raw(SLIP_END); // ends anything printed before (the host drops it as a frame with a wrong CRC)
        w.Put(type);
        for (size_t i = 0; i < len; i++) w.Put(payload[i]);
        w.Put((uint8_t)(crc >> 8));
        w.Put((uint8_t)(crc & 0xFF));
        w.Raw(SLIP_END);
        w.Flush();
    }

    /** back to text lines (after 'X' or the idle time) */
    static void Stop() {
        s_active = false;
        PortEnd();
    }

    /** the CommandCallback of the queued messages: the answers go back as frames, as over the WebSocket */
    static bool SessionCb(const ZeroCopyString& zc, CmdCbType type) {
        if (!s_active) return false; // the host left the framed mode: nobody reads it any more
        SendFrame(type == CmdCbType::Data ? 'B' : 'T', reinterpret_cast<const uint8_t*>(zc.start), zc.Length());
        return true;
    }

    static void OnFrame() {
        if (s_rxLen < 3) return; // empty (two END in a row) or noise
        const uint16_t crc = Crc16(0xFFFF, s_rx, s_rxLen - 2);
        if (crc != (uint16_t)((s_rx[s_rxLen - 2] << 8) | s_rx[s_rxLen - 1])) return; // noise, or a broken frame
        s_lastFrameMs = millis();
        const uint8_t type = s_rx[0];
        const uint8_t* payload = s_rx + 1;
        const size_t len = s_rxLen - 3;
        switch (type) {
            case 'T':
            case 'B': {
                PendingRequest pr;
                pr.command.assign(reinterpret_cast<const char*>(payload), len);
                pr.cb = SessionCb;
                pr.binary = (type == 'B');
                CommandExecutor_LOCK_QUEUE();
                CommandExecutor::g_pending.push(std::move(pr));
                CommandExecutor_UNLOCK_QUEUE();
                break;
            }
            case 'P': SendFrame('P', payload, len); break;
            case 'X': SendFrame('X', nullptr, 0); Stop(); break;
            default: break; // unknown type: ignored (a newer host)
        }
    }

    bool Active() { return s_active; }

    void RequestStart(uint32_t baud) { s_startRequest = true; s_startBaud = baud; }

    bool TakeStartRequest() {
        const bool r = s_startRequest;
        s_startRequest = false;
        return r;
    }

    void Start() {
        if (!PortBegin(s_startBaud)) {
            printf("SerialAPI: the framed mode could not start (no memory for the driver?), text lines stay\r\n");
            return;
        }
        s_rxLen = 0;
        s_rxEsc = false;
        s_rxOverflow = false;
        s_lastFrameMs = millis();
        s_active = true;
    }

    /** one received byte (SLIP decoding) */
    static void OnByte(uint8_t b) {
        if (b == SLIP_END) {
            if (!s_rxOverflow) OnFrame();
            s_rxLen = 0;
            s_rxEsc = false;
            s_rxOverflow = false;
            return;
        }
        if (s_rxEsc) {
            s_rxEsc = false;
            if (b == SLIP_ESC_END) b = SLIP_END;
            else if (b == SLIP_ESC_ESC) b = SLIP_ESC;
        } else if (b == SLIP_ESC) {
            s_rxEsc = true;
            return;
        }
        if (s_rxLen < sizeof(s_rx)) s_rx[s_rxLen++] = b;
        else s_rxOverflow = true; // too long: dropped at its END
    }

    void Poll() {
        if (!s_active) return;
        // at most this many bytes per call, the main loop goes on; the host waits for the ack of each fs/put part
        uint8_t in[256];
        for (uint32_t budget = 2 * (DALHAL_SERIAL_FRAMED_MAX + 8); budget > 0; ) {
            const int got = PortRead(in, sizeof(in));
            if (got <= 0) break;
            budget = ((uint32_t)got >= budget) ? 0 : budget - (uint32_t)got;
            for (int i = 0; i < got; i++) {
                OnByte(in[i]);
                if (!s_active) return; // 'X': text lines again (the host waits for the 'X' before it sends any)
            }
        }
        if ((uint32_t)(millis() - s_lastFrameMs) > DALHAL_SERIAL_FRAMED_IDLE_MS) {
            Stop();
            printf("SerialAPI: no frame for %u s, the framed mode is off (text lines again)\r\n",
                   (unsigned)(DALHAL_SERIAL_FRAMED_IDLE_MS / 1000));
        }
    }

    void Broadcast(const char* msg, size_t len, CmdCbType type) {
        if (!s_active || msg == nullptr) return;
        SendFrame(type == CmdCbType::Data ? 'B' : 'T', reinterpret_cast<const uint8_t*>(msg), len);
    }

}
}

#endif

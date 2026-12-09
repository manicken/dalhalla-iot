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

// P1 telegram parser, see DALHAL_HAN_P1Parser.h

#include "DALHAL_HAN_P1Parser.h"

#include <cstdlib>
#include <cstring>

namespace Drivers {

    namespace HAN {

        const ObisDef ObisTable[OBIS_COUNT] = {
            {"1.8.0",  "energy",     "kWh"},
            {"2.8.0",  "energyexp",  "kWh"},
            {"3.8.0",  "renergy",    "kvarh"},
            {"4.8.0",  "renergyexp", "kvarh"},
            {"1.7.0",  "power",      "kW"},
            {"2.7.0",  "powerexp",   "kW"},
            {"3.7.0",  "rpower",     "kvar"},
            {"4.7.0",  "rpowerexp",  "kvar"},
            {"21.7.0", "p1",         "kW"},
            {"22.7.0", "p1exp",      "kW"},
            {"41.7.0", "p2",         "kW"},
            {"42.7.0", "p2exp",      "kW"},
            {"61.7.0", "p3",         "kW"},
            {"62.7.0", "p3exp",      "kW"},
            {"32.7.0", "u1",         "V"},
            {"52.7.0", "u2",         "V"},
            {"72.7.0", "u3",         "V"},
            {"31.7.0", "i1",         "A"},
            {"51.7.0", "i2",         "A"},
            {"71.7.0", "i3",         "A"},
        };

        uint16_t P1Parser::Crc16(uint16_t crc, uint8_t c) {
            crc ^= c;
            for (int i = 0; i < 8; i++) crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0xA001u) : (uint16_t)(crc >> 1);
            return crc;
        }

        void P1Parser::startTelegram() {
            state = State::Body;
            crc = Crc16(0, '/');
            lineLen = 0;
            lineOverflow = false;
            pendingMask = 0;
        }

        bool P1Parser::Feed(uint8_t c) {
            switch (state) {
            case State::Idle:
                if (c == '/') startTelegram();
                return false;

            case State::Body:
                if (c == '/') { crcErrors++; startTelegram(); return false; } // the end was lost
                crc = Crc16(crc, c);
                if (c == '!') {
                    state = State::Crc;
                    crcRead = 0;
                    crcDigits = 0;
                    return false;
                }
                if (c == '\n') {
                    if (!lineOverflow) parseLine();
                    lineLen = 0;
                    lineOverflow = false;
                } else if (c != '\r') {
                    if (lineLen < MAX_LINE_LENGTH - 1) line[lineLen++] = (char)c;
                    else lineOverflow = true;
                }
                return false;

            case State::Crc: {
                uint8_t digit;
                if (c >= '0' && c <= '9') digit = (uint8_t)(c - '0');
                else if (c >= 'A' && c <= 'F') digit = (uint8_t)(c - 'A' + 10);
                else if (c >= 'a' && c <= 'f') digit = (uint8_t)(c - 'a' + 10);
                else { // not a hex digit before all 4: broken
                    crcErrors++;
                    state = State::Idle;
                    if (c == '/') startTelegram();
                    return false;
                }
                crcRead = (uint16_t)((crcRead << 4) | digit);
                if (++crcDigits < 4) return false;
                state = State::Idle;
                if (crcRead != crc) { crcErrors++; return false; }
                memcpy(value, pending, sizeof(value));
                presentMask = pendingMask;
                telegrams++;
                return true;
            }
            }
            return false;
        }

        void P1Parser::parseLine() {
            // 1-0:<code>(<number>[*<unit>])
            line[lineLen] = '\0';
            if (lineLen < 6 || strncmp(line, "1-0:", 4) != 0) return;
            const char* code = line + 4;
            const char* open = strchr(code, '(');
            if (open == nullptr) return;
            const size_t codeLen = (size_t)(open - code);
            for (uint32_t i = 0; i < OBIS_COUNT; i++) {
                const char* def = ObisTable[i].code;
                if (strlen(def) != codeLen || strncmp(def, code, codeLen) != 0) continue;
                char* end = nullptr;
                const float v = strtof(open + 1, &end);
                if (end == open + 1 || (*end != '*' && *end != ')')) return; // not a number
                pending[i] = v;
                pendingMask |= (1u << i);
                return;
            }
        }

    }

}

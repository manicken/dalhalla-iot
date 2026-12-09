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

/**
  P1 telegram parser for the HAN port of Swedish electricity meters (SS-EN 62056-21, the branch recommendation
  of Energiföretagen; the same text format as the Dutch DSMR 5 P1 port):

    /ELL5\253833635_A          <- header, starts the telegram
                               <- empty line
    0-0:1.0.0(210217184019W)
    1-0:1.8.0(00006678.394*kWh)
    1-0:1.7.0(0001.727*kW)
    1-0:32.7.0(240.3*V)
    ...
    !7945                      <- end, CRC16 (ARC: poly 0xA001 reflected, init 0) over '/' .. '!' as 4 hex digits

  Bytes are fed one by one (no buffering of the whole telegram, no heap): each line is parsed when it ends, the
  values go to a pending set that becomes the current one only when the CRC is right.
*/

#pragma once

#include <cstdint>
#include <cstddef>

namespace Drivers {

    namespace HAN {

        /** the values of the Swedish HAN port (energy kWh/kvarh, power kW/kvar, voltage V, current A) */
        enum class Obis : uint8_t {
            EnergyImport,           // 1-0:1.8.0  active energy import, kWh
            EnergyExport,           // 1-0:2.8.0  active energy export, kWh
            ReactiveEnergyImport,   // 1-0:3.8.0  kvarh
            ReactiveEnergyExport,   // 1-0:4.8.0  kvarh
            PowerImport,            // 1-0:1.7.0  active power import, kW
            PowerExport,            // 1-0:2.7.0  active power export, kW
            ReactivePowerImport,    // 1-0:3.7.0  kvar
            ReactivePowerExport,    // 1-0:4.7.0  kvar
            L1PowerImport,          // 1-0:21.7.0 kW
            L1PowerExport,          // 1-0:22.7.0 kW
            L2PowerImport,          // 1-0:41.7.0 kW
            L2PowerExport,          // 1-0:42.7.0 kW
            L3PowerImport,          // 1-0:61.7.0 kW
            L3PowerExport,          // 1-0:62.7.0 kW
            L1Voltage,              // 1-0:32.7.0 V
            L2Voltage,              // 1-0:52.7.0 V
            L3Voltage,              // 1-0:72.7.0 V
            L1Current,              // 1-0:31.7.0 A
            L2Current,              // 1-0:51.7.0 A
            L3Current,              // 1-0:71.7.0 A
            Count
        };
        static constexpr uint32_t OBIS_COUNT = (uint32_t)Obis::Count;
        static_assert(OBIS_COUNT <= 32, "presentMask is 32 bits");

        struct ObisDef {
            const char* code; // the part after "1-0:", e.g. "1.8.0"
            const char* name; // the DALHAL function name, e.g. "energy"
            const char* unit;
        };
        /** in the order of Obis */
        extern const ObisDef ObisTable[OBIS_COUNT];

        class P1Parser {
        public:
            static constexpr uint32_t MAX_LINE_LENGTH = 64; // longer lines (text messages) are only part of the CRC

            /** feeds one byte; true when it ended a telegram with a right CRC (value/presentMask are then updated) */
            bool Feed(uint8_t c);

            /** the values of the last valid telegram, only the ones in presentMask (bit = Obis index) */
            float value[OBIS_COUNT] = {};
            uint32_t presentMask = 0;
            bool Present(Obis o) const { return (presentMask >> (uint32_t)o) & 1u; }

            uint32_t telegrams = 0; // valid telegrams
            uint32_t crcErrors = 0; // telegrams with a wrong CRC or broken off (a new '/' before the '!')

            static uint16_t Crc16(uint16_t crc, uint8_t c);

        private:
            enum class State : uint8_t { Idle, Body, Crc };
            State state = State::Idle;
            uint16_t crc = 0;
            char line[MAX_LINE_LENGTH];
            uint32_t lineLen = 0;
            bool lineOverflow = false;
            uint16_t crcRead = 0;
            uint32_t crcDigits = 0;
            float pending[OBIS_COUNT] = {};
            uint32_t pendingMask = 0;

            void startTelegram();
            void parseLine();
        };

    }

}

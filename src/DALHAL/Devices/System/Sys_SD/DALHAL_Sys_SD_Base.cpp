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

#include "DALHAL_Sys_SD_Base.h"

#if defined(DALHAL_SD_CARD)

#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

namespace DALHAL {

    void Sys_SD_Base::Mount() {
        if (configOk) mounted = Drivers::SD_Card::Begin(config);
    }

    void Sys_SD_Base::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        // the state now (system/sd/mount and unmount change it while running)
        const bool isMounted = Drivers::SD_Card::BusName()[0] != '\0';
        sbs.write_json_value_separator(); sbs.write_jsonString(F("bus"), Drivers::SD_Card::BusName());
        sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), isMounted ? F("mounted") : (mounted ? F("unmounted") : F("no card")));
        if (isMounted) {
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("totalMB"), (uint32_t)(Drivers::SD_Card::TotalBytes() / (1024 * 1024)));
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("usedMB"), (uint32_t)(Drivers::SD_Card::UsedBytes() / (1024 * 1024)));
        }
    }

}

#endif

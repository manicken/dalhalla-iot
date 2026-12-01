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

// OTA migration from the old two-OTA layout (app0/app1) to the recovery layout (factory + one app), no serial
// flashing: DALHAL OTA-uploads recovery.bin as a normal firmware, it lands in app0 or app1 and starts.
//   - the table at the partition table offset is the embedded one (this build's CSV): nothing to do
//   - the flash is smaller than the embedded table needs: nothing is touched, error on the console
//   - running somewhere else than the factory address (old app1): copy this image to the factory address,
//     boot it (otadata) and restart
//   - running at the factory address (old app0): erase otadata, write the table, read it back, restart
//     -> the bootloader starts factory = the recovery, which then receives DALHAL as usual
// Power loss is safe at every step except the ~50 ms the table sector is erased and written.
// nvs/coredump/spiffs keep their contents when their offsets are the same in both tables.
#pragma once

namespace Recovery {
namespace Migrate {
    /** first thing in app_main: returns when the table is right (or can not be migrated), else restarts */
    void Run();
}
}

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

// espota (UDP 3232, as ArduinoOTA): pio run -t upload --upload-port <ip> keeps working. The same protocol as
// ports/esp-idf/ArduinoOTA, without Arduino: invitation, optional MD5 challenge, then the device connects back
// to the host and receives the image.
#pragma once

namespace Recovery {
namespace EspOta {
    void Begin();
    /** polls the UDP socket; an accepted invitation runs the whole transfer here (blocking) */
    void Loop();
}
}

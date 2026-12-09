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

// WiFi settings over the serial port, the same commands and answers as DALHAL (InitialCfgGui works with both):
//   wifi/scan                         -> {"type":"start_chunked"} [ {ssid (base64url),ch,freq,rssi,encryption} ]
//                                        {"type":"end_chunked","tag":"wifi/scan","dataType":"json"}
//   wifi/set_b64/<ssid>:<password>    (both base64url) -> wifi/set_b64/OK | FAIL | error/...
// Read from the console UART (stdin) and, on the C3/C6, from the USB-Serial/JTAG port too.
#pragma once

namespace Recovery {
namespace SerialCmd {
    /** every loop: takes what has arrived, runs a command when its line is complete */
    void Loop();
}
}

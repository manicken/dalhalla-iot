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
  The HTTP server of the updater, port 80, one request at a time (the same routes as the ESP32 recovery,
  targets/recovery):
    GET  /        a page: state, upload of a firmware.hex, start the app
    GET  /info    JSON {"recovery":"teensy41", ...} (tools/teensy_http_upload.py, dalhal_target_check.py)
    POST /update  the body is DALHAL's firmware.hex (or the full image: the other areas are skipped); written
                  into the app area, then a restart into the new app (it runs as a trial until it confirms)
    POST /boot    start the app (when it is valid)
*/

#pragma once

namespace Http {
    void Begin();
    void Poll();
}

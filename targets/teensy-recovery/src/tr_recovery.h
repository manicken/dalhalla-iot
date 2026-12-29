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

// the state of the updater (tr_main.cpp), used by the HTTP server

#pragma once

#include <stdint.h>

#define TR_VERSION "1.3"

namespace Recovery {

    enum class Reason { Manual, Requested, AppFailed, NoApp };

    Reason Why();
    const char* ReasonText();
    const char* Hostname();
    bool AppValid();
    /** an HTTP request came (the idle time back to the app starts again) */
    void Activity();
    /** restarts after ms (the answer is sent first); the boot selector then picks the app or the updater */
    void RebootLater(uint32_t ms);
}

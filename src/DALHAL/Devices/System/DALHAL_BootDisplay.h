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
  The boot display (docs/SYSTEM_CONFIG.md "Boot display"): an SSD1306 of /sys/cfg.json (item "BootDisplay") that
  shows the boot: the network and its IP, the load of /hal/cfg.json, and every warning/error logged meanwhile
  (GlobalLogger.onEntry). Right before the devices of /hal/cfg.json are created (DeviceManager::BeforeCreateDevices)
  it lets go: the driver is removed and its own I2C pins become inputs, so the cfg may use them. The panel keeps
  the last text ("onBootEnd": "keep", default), or is cleared / turned off. When /hal/cfg.json is not valid no
  devices are created: the display stays and shows the errors (also later ones) until a valid cfg is loaded.
  Without a boot display (none in /sys/cfg.json, other platforms) Print does nothing.
*/

#pragma once

#include <System/Platform/Platform.h>

namespace DALHAL {
    namespace BootDisplay {
#if defined(DALHAL_PLATFORM_ESP32)
        /** a line of boot progress (long text wraps, old lines scroll out); nothing without a boot display */
        void Print(const char* text);
        /** is a boot display showing the boot now */
        bool Active();
#else
        inline void Print(const char*) {}
        inline bool Active() { return false; }
#endif
    }
}

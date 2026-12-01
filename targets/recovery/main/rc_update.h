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

// Writing an image (HTTP and espota use the same writer, one at a time): the app (ota_0, made the boot
// partition when it is complete and valid) or the filesystem (the "spiffs" partition, LittleFS image).
#pragma once

#include <cstdint>
#include <cstddef>

namespace Recovery {
namespace Update {

    enum class Target { App, FS };

    /** false (LastError) when busy, there is no such partition or size does not fit */
    bool Begin(Target target, uint32_t size);
    bool Write(const uint8_t* data, size_t len);
    /** App: validates the image and makes it the boot partition */
    bool End();
    void Abort();
    const char* LastError();

    /** the app partition has an image that is valid and not marked invalid by a rollback */
    bool AppValid();
    /** makes the app the boot partition and restarts after delayMs (from the main loop) */
    void BootAppLater(uint32_t delayMs);
    /** restart after delayMs (from the main loop), the boot partition stays as it is */
    void RestartLater(uint32_t delayMs);
    /** called from the main loop */
    void Loop(uint32_t nowMs);

    /** an update request or upload was seen (the idle timeout starts again) */
    void Touch();
    uint32_t LastActivityMs();
}
}

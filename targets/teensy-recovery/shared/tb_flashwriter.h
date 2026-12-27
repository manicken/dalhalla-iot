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
  Writes an Intel HEX image (the firmware.hex of a build) into one flash area while it arrives, used by the updater
  (into the app area) and by DALHAL (into the updater area: an update of the updater). The area is not the one the
  caller runs from, so nothing is copied afterwards:
  - Begin erases the two first sectors of the area at once: from then on the area holds no valid image (the boot
    selector starts the updater instead), until End has checked the whole image and written them.
  - the first 8 KB of the image (FlexSPI config block + IVT) are kept in RAM and written last, by End, after the
    checks: HEX checksums, the end record, the headers linked for this area, the id string (TB_APP_ID /
    TB_UPDATER_ID: only a firmware that can take the next update).
  - data in the other areas of the layout (a full image: boot selector + updater + app) is skipped, data outside
    the layout is an error.
*/

#pragma once

#include <stdint.h>
#include <stddef.h>

namespace TbFlashWriter {

    /** starts an image for the area [off, off + size); requiredId must be found in it. false: Error() */
    bool Begin(uint32_t off, uint32_t size, const char* requiredId);
    /** erases the area up to image offset bytes now (the expected image size): Feed then only writes pages, so
        the receive loop is not stopped by erases (~40 ms a sector, ~150 ms a block) while data arrives */
    void EraseAhead(uint32_t bytes);
    /** a part of the HEX text (any split) */
    void Feed(const uint8_t* data, size_t len);
    /** after the last part: checks and writes the headers. false: Error() (the area stays invalid) */
    bool End();
    /** stops an image (connection lost): the area stays invalid */
    void Abort(const char* why);

    bool Active();
    bool Failed();
    const char* Error();
    uint32_t ImageBytes();     // highest offset written + 1
    uint32_t SkippedBytes();   // data for the other areas (a full image)
    uint32_t FlashMicros();    // time in erase + write
}

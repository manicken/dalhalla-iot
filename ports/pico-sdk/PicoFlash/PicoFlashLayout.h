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
  The flash layout of DALHAL on the Pico (pico-sdk backend), one place for the firmware, LittleFS and the updater.
    0                          the firmware (XIP from 0x10000000), at most DALHAL_PICO_APP_MAX_BYTES
    FLASH - FS_BYTES           LittleFS (/hal/cfg.json, scripts ...) at the top: a firmware update never touches it
  The recovery updater (step 3 of the port) will take the first DALHAL_PICO_RECOVERY_BYTES and the firmware moves
  up behind it; LittleFS stays where it is, so cfg and scripts survive that change.
*/

#pragma once

#include <stdint.h>

#ifndef PICO_FLASH_SIZE_BYTES
#define PICO_FLASH_SIZE_BYTES (2u * 1024u * 1024u)
#endif
#ifndef DALHAL_PICO_FS_BYTES
#define DALHAL_PICO_FS_BYTES (768u * 1024u)
#endif
#ifndef DALHAL_PICO_RECOVERY_BYTES
#define DALHAL_PICO_RECOVERY_BYTES (256u * 1024u)
#endif

/** offset of LittleFS in the flash (from its start, not the XIP address) */
#define DALHAL_PICO_FS_OFFSET (PICO_FLASH_SIZE_BYTES - DALHAL_PICO_FS_BYTES)
/** the largest firmware: what is left below LittleFS once the recovery updater is in front of it */
#define DALHAL_PICO_APP_MAX_BYTES (DALHAL_PICO_FS_OFFSET - DALHAL_PICO_RECOVERY_BYTES)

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
  DALHAL's side of the recovery updater (targets/recovery, the factory partition, docs: targets/recovery/README.md).
  With that layout the app does not receive firmware itself: an update request (system/update, an espota
  invitation) sets NVS "recovery"/"req" = 1, makes factory the boot partition and restarts; the updater receives
  the image and boots the new app. Without a factory partition (the old two app layout) nothing here is active.
  Teensy 4 (targets/teensy-recovery/README.md): the boot selector starts the updater when the state word
  (a block in OCRAM) says REQ; a new firmware runs as a trial until ConfirmApp. SyncSettings copies the Ethernet hardware (W5500
  wiring) into the EEPROM emulation (shared/tb_netcfg.h).
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_PLATFORM_ESP32) || defined(DALHAL_PLATFORM_TEENSY4)
#define DALHAL_RECOVERY_UPDATER
#endif

#if defined(DALHAL_RECOVERY_UPDATER)

namespace RecoveryUpdater {

    /** the device has the updater (ESP32: a factory partition and runs from another partition; Teensy: a valid
        image in the updater area) */
    bool Available();

    /** at boot: copies what the updater needs into NVS "recovery" (W5500 wiring + static address; Teensy: the
        Ethernet hardware + W5500 wiring into the EEPROM emulation); neither writes a value that did not change, so
        this costs no flash wear */
    void SyncSettings();

    /** sets the request + factory as boot partition; the caller restarts. false (logged) when not available */
    bool Request();

    /** an update image that runs for the first time is confirmed (rollback off): call when the device is
        reachable again (network up). Without it the next restart goes back to the updater. */
    void ConfirmApp();

#if defined(DALHAL_PLATFORM_TEENSY4)
    /** the updater's "<version>|<date>|<time>" (in flash, up to the end of the string), nullptr when the updater
        has none (no updater, or one older than the text) */
    const char* Description();
#endif
}

#endif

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

// The pico-sdk entry point: the firmware itself is src/App/App.cpp, the same for every target.

#include <App/App.h>
#include <System/Platform/Platform.h>
#include <pico/stdlib.h>

// the hardware watchdog timeout in seconds, 0 = off (the RP2040 watchdog takes at most ~8.3 s)
#ifndef DALHAL_WATCHDOG_S
#define DALHAL_WATCHDOG_S 8
#endif

int main() {
    stdio_init_all(); // USB CDC (tinyusb, serviced from an interrupt)
    Platform::WatchdogStart(DALHAL_WATCHDOG_S);
    const uint32_t start = to_ms_since_boot(get_absolute_time());
    while (!stdio_usb_connected() && to_ms_since_boot(get_absolute_time()) - start < 1500) {
        Platform::WatchdogFeed(); // the first lines when a monitor is already open
    }
    App::Setup();
    while (true) {
        Platform::WatchdogFeed();
        App::Loop();
    }
}

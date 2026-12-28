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

// the Teensy 4 entry point (src/main.cpp is the ESP one): everything else is App (src/App/App.cpp)
#include <System/Platform/Platform.h>
#if defined(DALHAL_PLATFORM_TEENSY4)

#include <Arduino.h>
#include <App/App.h>

// the hardware watchdog timeout in seconds (WDOG1), 0 = off. Started first in setup, fed every loop
#ifndef DALHAL_WATCHDOG_S
#define DALHAL_WATCHDOG_S 16
#endif

void setup() {
    Platform::WatchdogStart(DALHAL_WATCHDOG_S);
    Serial.begin(115200);
    const uint32_t start = millis();
    while (!Serial && millis() - start < 1500) {} // USB serial: the first lines when a monitor is open
    App::Setup();
}

void loop() {
    Platform::WatchdogFeed();
    App::Loop();
}

#endif

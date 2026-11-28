/*
  Dalhalla IoT — JSON-configured HAL/DAL + Script Engine
  Copyright (C) 2026 Jannik Svensson
  GNU General Public License v3 or later, see <https://www.gnu.org/licenses/>.
*/

// Placeholder for Adafruit BusIO on ESP-IDF: Adafruit_GFX.h includes this header, but neither Adafruit_GFX.cpp
// nor Adafruit_SSD1306 uses Adafruit_I2CDevice (only GrayOLED/SPITFT do, they are not built). Replace with the
// real BusIO (on ports/esp-idf/Wire) when a library that needs it is ported.
#pragma once

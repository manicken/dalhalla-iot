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

// Adafruit_GFX + Adafruit_SSD1306, the way DALHAL includes them (never include them directly).
//
// Arduino / pc_sim: just the two headers.
// ESP-IDF: the libraries are built as they are, on the ports, but they assume an Arduino core:
//  - they need the Arduino >= 1.0 API (#if ARDUINO >= 100: size_t write, Wire write, ...), so ARDUINO is defined
//    while their headers are read. Platform.h and the ports' Arduino.h come first, so the backend stays ESP-IDF.
//  - the ports make __FlashStringHelper plain char (flash strings are const char*), Adafruit_GFX has overloads for
//    both, so while its headers are read __FlashStringHelper is a class of its own.
// In DALHAL code both are undone after the headers. The library sources (Adafruit_GFX.cpp, Adafruit_SSD1306.cpp)
// get this header forced in with DALHAL_ADAFRUIT_LIB_SOURCE (targets/esp-idf), they keep both for the whole file.
// The headers are read with the same ARDUINO and __FlashStringHelper everywhere, so the classes are the same.
#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_BACKEND_ESPIDF)

#include <Arduino.h> // the ports, before ARDUINO is defined
#include <Wire.h>    // ports/esp-idf/Wire (TwoWire on Drivers::I2C_Bus)

#undef __FlashStringHelper
class __FlashStringHelper; // a type of its own for the Adafruit_GFX overloads (never defined, as in the Arduino cores)
#if !defined(ARDUINO)
#define ARDUINO 10819      // the Arduino 1.8.19 API, as the libraries expect
#define DALHAL_ADAFRUIT_DEFINED_ARDUINO
#endif

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#if !defined(DALHAL_ADAFRUIT_LIB_SOURCE)
#if defined(DALHAL_ADAFRUIT_DEFINED_ARDUINO)
#undef ARDUINO
#undef DALHAL_ADAFRUIT_DEFINED_ARDUINO
#endif
#define __FlashStringHelper char // the ports again (WString.h)
#endif

#else

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#endif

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

// The Arduino SPI API on ESP-IDF, only as far as Arduino libraries refer to it (the SPI constructors of
// Adafruit_SSD1306). There is no SPI driver yet (Drivers/SPI comes with the first SPI device): begin() logs an
// error and nothing is sent, so a library that tries SPI fails visibly instead of silently.
#pragma once

#include <cstdint>

#ifndef LSBFIRST
#define LSBFIRST 0
#endif
#ifndef MSBFIRST
#define MSBFIRST 1
#endif
#define SPI_MODE0 0x00
#define SPI_MODE1 0x01
#define SPI_MODE2 0x02
#define SPI_MODE3 0x03

class SPISettings {
public:
    SPISettings() {}
    SPISettings(uint32_t clock, uint8_t bitOrder, uint8_t dataMode) : clock(clock), bitOrder(bitOrder), dataMode(dataMode) {}
    uint32_t clock = 1000000;
    uint8_t bitOrder = MSBFIRST;
    uint8_t dataMode = SPI_MODE0;
};

class SPIClass {
public:
    /** logs that SPI is not ported to ESP-IDF yet */
    void begin();
    void end() {}
    void beginTransaction(SPISettings) {}
    void endTransaction() {}
    /** nothing is sent, returns 0 */
    uint8_t transfer(uint8_t) { return 0; }
};

extern SPIClass SPI;

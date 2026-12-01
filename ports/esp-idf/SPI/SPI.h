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

// The Arduino SPI API on ESP-IDF, as far as Arduino libraries use it (Adafruit_SSD1306 / Adafruit BusIO in SPI mode).
// A SPIClass is attached to a bus opened by Drivers::SPI_Bus (the spi_host_device_t): it adds one spi_master device
// without a hardware CS on it, the library drives CS (and DC) itself with digitalWrite. beginTransaction() takes the
// bus (spi_device_acquire_bus), so other devices on it (W5500, SD card) wait until endTransaction().
// The global SPI is not attached to a bus: its begin() logs an error and nothing is sent.
#pragma once

#include <cstdint>
#include <cstddef>

// Adafruit_SSD1306: with this its SPI writes are inside beginTransaction/endTransaction (the bus lock)
#define SPI_HAS_TRANSACTION 1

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
    /** not attached to a bus: begin() logs an error, nothing is sent */
    SPIClass() = default;
    /** attached to a bus opened by Drivers::SPI_Bus (host = the spi_host_device_t it returned) */
    explicit SPIClass(int host) : host(host) {}
    ~SPIClass() { end(); }
    SPIClass(const SPIClass&) = delete;
    SPIClass& operator=(const SPIClass&) = delete;

    void begin();
    /** removes the device from the bus (the bus itself stays open, Drivers::SPI_Bus owns it) */
    void end();
    /** sets clock/mode (the device is added or changed when they differ) and takes the bus */
    void beginTransaction(SPISettings settings);
    void endTransaction();
    uint8_t transfer(uint8_t data);
    /** sends len bytes and puts the received ones in the same buffer */
    void transfer(void* buf, size_t len);
    /** as arduino-esp32: out or in may be nullptr */
    void transferBytes(const uint8_t* out, uint8_t* in, uint32_t len);

private:
    bool ensureDevice();
    int host = -1;
    void* dev = nullptr; // spi_device_handle_t
    uint32_t clock = 0;
    uint8_t mode = 0;
    bool acquired = false;
    SPISettings wanted;
};

extern SPIClass SPI;

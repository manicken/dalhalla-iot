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

// The Arduino TwoWire subset on ESP-IDF, only for Arduino libraries that take a TwoWire* (Adafruit_SSD1306):
// a thin adapter on an opened Drivers::I2C_Bus (Drivers::I2C_Bus::Wire()), the DALHAL devices use the bus itself.
// The bus is opened and owned by the I2C_Master device, so begin() does not open anything.
#pragma once

#include <cstdint>
#include <cstddef>

namespace Drivers { class I2C_Bus; }

#define I2C_BUFFER_LENGTH 128 // as the Arduino ESP32 core (Adafruit_SSD1306 sizes its chunks from it)

class TwoWire {
public:
    /** not attached to a bus: every transfer fails (the global Wire, only there because libraries refer to it) */
    TwoWire() {}
    explicit TwoWire(Drivers::I2C_Bus* bus) : bus(bus) {}

    /** the bus is already open (I2C_Master), true when attached */
    bool begin() { return bus != nullptr; }
    void setClock(uint32_t hz);

    void beginTransmission(uint8_t address);
    size_t write(uint8_t data);
    size_t write(const uint8_t* data, size_t len);
    /** the pre Arduino 1.0 name of write, Adafruit_SSD1306 uses it when ARDUINO is not defined */
    size_t send(uint8_t data) { return write(data); }
    /** 0 = OK, 1 = more than I2C_BUFFER_LENGTH bytes, 2 = no ACK, 4 = not attached;
     *  sendStop false: the bytes are sent by the next requestFrom with a repeated start */
    uint8_t endTransmission(bool sendStop = true);

    /** reads up to len bytes into the receive buffer, returns how many */
    uint8_t requestFrom(uint8_t address, uint8_t len, bool sendStop = true);
    int available();
    int read();

private:
    Drivers::I2C_Bus* bus = nullptr;
    uint8_t txAddress = 0;
    uint8_t txBuffer[I2C_BUFFER_LENGTH];
    size_t txLength = 0;
    bool txOverflow = false;
    bool txPending = false; // endTransmission(false): kept for the repeated start of requestFrom
    uint8_t rxBuffer[I2C_BUFFER_LENGTH];
    size_t rxLength = 0;
    size_t rxIndex = 0;
};

extern TwoWire Wire;

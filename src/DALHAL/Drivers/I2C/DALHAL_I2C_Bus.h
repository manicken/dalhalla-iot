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

#pragma once

#include <cstdint>
#include <cstddef>
#include <System/Platform/Platform.h>

class TwoWire; // the Arduino I2C class, only for Arduino libraries (see I2C_Bus::Wire)

namespace Drivers { // global, as Drivers::REGO600

    /**
     * One I2C master bus on a hardware I2C port, the only thing the I2C devices use (no Wire.h in the devices).
     * One implementation per backend:
     *   DALHAL_I2C_Bus_Arduino.cpp  Arduino (Wire/Wire1) and pc_sim (the Wire stub)
     *   DALHAL_I2C_Bus_ESPIDF.cpp   ESP-IDF (driver/i2c_master.h)
     * The ports are a limited resource (ESP32: 2, C3/C6: 1, ESP8266: 1 in software): Open takes one, deleting
     * the bus gives it back, so two buses can never use the same port.
     * All addresses are 7 bit.
     */
    class I2C_Bus {
    public:
        /** how many I2C ports this chip/backend has */
        static int PortCount();
        /** is the port free (not opened by a bus) */
        static bool PortFree(int port);

        /** the other users of the ports (I2C_Slave) take a port from the same pool: false when the port does not
            exist or is in use (the reason is logged); ReleasePort gives it back */
        static bool ClaimPort(int port);
        static void ReleasePort(int port);

        /**
         * opens the port (0..PortCount()-1) on the pins with the clock freq (Hz);
         * nullptr when the port does not exist, is in use, or the driver could not start (the reason is logged)
         */
        static I2C_Bus* Open(int port, uint8_t sdaPin, uint8_t sclPin, uint32_t freq);

        /** closes the bus, gives the port back, the pins become inputs */
        ~I2C_Bus();

        I2C_Bus(const I2C_Bus&) = delete;
        I2C_Bus& operator=(const I2C_Bus&) = delete;

        int Port() const { return port; }
        uint32_t Freq() const { return freq; }

        /** changes the clock (Hz) */
        bool SetFreq(uint32_t hz);

        /** does a device answer (ACK) on the address */
        bool Probe(uint8_t addr);

        /** writes len bytes to the device (one transaction with stop) */
        bool Write(uint8_t addr, const uint8_t* data, size_t len);

        /** reads len bytes from the device; returns how many were read, 0 = failed / no answer */
        size_t Read(uint8_t addr, uint8_t* buf, size_t len);

        /** writes then reads with a repeated start (e.g. a register address, then its value) */
        bool WriteRead(uint8_t addr, const uint8_t* wdata, size_t wlen, uint8_t* rbuf, size_t rlen);

        /**
         * the Arduino TwoWire of the port, only for Arduino libraries that need it (Adafruit_SSD1306):
         * Arduino/pc the Wire/Wire1 object, ESP-IDF an adapter on this bus (ports/esp-idf/Wire, owned by the bus)
         */
        TwoWire* Wire() const;

    private:
        I2C_Bus(int port, uint8_t sdaPin, uint8_t sclPin, uint32_t freq) : port(port), sdaPin(sdaPin), sclPin(sclPin), freq(freq) {}

        int port;
        uint8_t sdaPin;
        uint8_t sclPin;
        uint32_t freq;
        void* handle = nullptr; // the backend object: TwoWire* or i2c_master_bus_handle_t
        void* devices = nullptr; // ESP-IDF: the device handles per address (created when first used)
        mutable TwoWire* wireAdapter = nullptr; // ESP-IDF: the TwoWire of Wire(), created when first asked for
    };

}

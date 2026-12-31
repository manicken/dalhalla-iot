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

// I2C_Bus on the pico-sdk I2C (hardware/i2c.h): i2c0/i2c1 on their fixed pin choices (SDA even, SCL odd, the
// port of a pin is (pin/2)%2), blocking transfers with a timeout. There is no Arduino TwoWire on pico-sdk, so
// Wire() is nullptr (the devices that need it, SSD1306, are not built here).
#include "DALHAL_I2C_Bus.h"
#if defined(DALHAL_BACKEND_PICOSDK)

#include <hardware/i2c.h>
#include <hardware/gpio.h>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>

namespace Drivers {

    static constexpr int PORT_COUNT = 2;
    static bool portUsed[PORT_COUNT] = {};

    static constexpr uint32_t TIMEOUT_US = 50000; // one transfer; a missing device answers NACK at once, this is for a stuck bus

    static i2c_inst_t* i2cOf(int port) { return port == 0 ? i2c0 : i2c1; }

    /** the I2C port of a pin for SDA (even pins) or SCL (odd pins), -1 = the pin has no such function */
    static int i2cOfPin(uint8_t pin, bool sda) {
        if (pin > 29 || (pin & 1) != (sda ? 0 : 1)) return -1;
        return (pin >> 1) & 1;
    }

    int I2C_Bus::PortCount() { return PORT_COUNT; }

    bool I2C_Bus::PortFree(int port) { return port >= 0 && port < PORT_COUNT && !portUsed[port]; }

    bool I2C_Bus::ClaimPort(int port) {
        if (port < 0 || port >= PORT_COUNT) {
            GlobalLogger.Error(F("I2C port does not exist on this chip: "), std::to_string(port).c_str());
            return false;
        }
        if (portUsed[port]) {
            GlobalLogger.Error(F("I2C port is already used by another bus: "), std::to_string(port).c_str());
            return false;
        }
        portUsed[port] = true;
        return true;
    }

    void I2C_Bus::ReleasePort(int port) {
        if (port >= 0 && port < PORT_COUNT) portUsed[port] = false;
    }

    I2C_Bus* I2C_Bus::Open(int port, uint8_t sdaPin, uint8_t sclPin, uint32_t freq) {
        if (!ClaimPort(port)) return nullptr;
        if (i2cOfPin(sdaPin, true) != port || i2cOfPin(sclPin, false) != port) {
            GlobalLogger.Error(F("I2C pins can not be used with port: "), std::to_string(port).c_str());
            ReleasePort(port);
            return nullptr;
        }
        i2c_init(i2cOf(port), freq);
        gpio_set_function(sdaPin, GPIO_FUNC_I2C);
        gpio_set_function(sclPin, GPIO_FUNC_I2C);
        gpio_pull_up(sdaPin); // weak (~50k), external pull ups are still needed for real buses
        gpio_pull_up(sclPin);
        return new I2C_Bus(port, sdaPin, sclPin, freq);
    }

    I2C_Bus::~I2C_Bus() {
        i2c_deinit(i2cOf(port));
        gpio_init(sdaPin); // SIO input
        gpio_init(sclPin);
        gpio_disable_pulls(sdaPin);
        gpio_disable_pulls(sclPin);
        portUsed[port] = false;
    }

    TwoWire* I2C_Bus::Wire() const { return nullptr; }

    bool I2C_Bus::SetFreq(uint32_t hz) {
        if (hz == 0) return false;
        if (hz == freq) return true;
        i2c_set_baudrate(i2cOf(port), hz);
        freq = hz;
        return true;
    }

    bool I2C_Bus::Probe(uint8_t addr) {
        // the RP2040 I2C can not send an address without data: a one byte read answers the same (ACK or not)
        uint8_t dummy;
        return i2c_read_timeout_us(i2cOf(port), addr, &dummy, 1, false, TIMEOUT_US) >= 0;
    }

    bool I2C_Bus::Write(uint8_t addr, const uint8_t* data, size_t len) {
        if (len == 0) return Probe(addr);
        return i2c_write_timeout_us(i2cOf(port), addr, data, len, false, TIMEOUT_US) == (int)len;
    }

    size_t I2C_Bus::Read(uint8_t addr, uint8_t* buf, size_t len) {
        if (len == 0) return 0;
        int n = i2c_read_timeout_us(i2cOf(port), addr, buf, len, false, TIMEOUT_US);
        return n < 0 ? 0 : (size_t)n;
    }

    bool I2C_Bus::WriteRead(uint8_t addr, const uint8_t* wdata, size_t wlen, uint8_t* rbuf, size_t rlen) {
        if (rlen == 0) return false;
        if (wlen > 0 && i2c_write_timeout_us(i2cOf(port), addr, wdata, wlen, true, TIMEOUT_US) != (int)wlen) return false; // no stop: repeated start
        return i2c_read_timeout_us(i2cOf(port), addr, rbuf, rlen, false, TIMEOUT_US) == (int)rlen;
    }

}

#endif

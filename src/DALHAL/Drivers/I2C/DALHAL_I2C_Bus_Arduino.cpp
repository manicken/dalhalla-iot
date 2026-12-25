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

// I2C_Bus on the Arduino Wire library (ESP32: Wire/Wire1 on the hardware ports, ESP8266: Wire in software),
// and on the Wire stub of pc_sim
#include "DALHAL_I2C_Bus.h"
#if defined(DALHAL_BACKEND_ARDUINO) || defined(DALHAL_BACKEND_PC)

#include <Arduino.h> // pinMode
#include <Wire.h>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>

namespace Drivers { // global, as Drivers::REGO600

#if (defined(ESP32) && SOC_I2C_NUM > 1) || defined(DALHAL_BACKEND_PC) // pc_sim: two ports as the classic ESP32
    static TwoWire* const wires[] = { &::Wire, &::Wire1 };
#elif defined(DALHAL_PLATFORM_TEENSY4)
    static TwoWire* const wires[] = { &::Wire, &::Wire1, &::Wire2 }; // fixed pins: 18/19, 17/16, 25/24
#else
    static TwoWire* const wires[] = { &::Wire };
#endif
    static constexpr int WIRE_COUNT = sizeof(wires) / sizeof(wires[0]);
    static bool portUsed[WIRE_COUNT] = {};

    // the Arduino Wire buffer (ESP32 128, ESP8266 32 bytes): longer transfers are refused instead of cut
#if defined(ESP32) || defined(DALHAL_PLATFORM_TEENSY4)
    static constexpr size_t MAX_TRANSFER = 128; // Teensy 4: 136
#else
    static constexpr size_t MAX_TRANSFER = 32;
#endif

    int I2C_Bus::PortCount() { return WIRE_COUNT; }

    bool I2C_Bus::PortFree(int port) { return port >= 0 && port < WIRE_COUNT && !portUsed[port]; }

    bool I2C_Bus::ClaimPort(int port) {
        if (port < 0 || port >= WIRE_COUNT) {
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
        if (port >= 0 && port < WIRE_COUNT) portUsed[port] = false;
    }

    I2C_Bus* I2C_Bus::Open(int port, uint8_t sdaPin, uint8_t sclPin, uint32_t freq) {
        if (port < 0 || port >= WIRE_COUNT) {
            GlobalLogger.Error(F("I2C port does not exist on this chip: "), std::to_string(port).c_str());
            return nullptr;
        }
        if (portUsed[port]) {
            GlobalLogger.Error(F("I2C port is already used by another bus: "), std::to_string(port).c_str());
            return nullptr;
        }
        TwoWire* w = wires[port];
#if defined(ESP32)
        if (!w->begin(sdaPin, sclPin, freq)) {
            GlobalLogger.Error(F("I2C port could not start: "), std::to_string(port).c_str());
            return nullptr;
        }
#elif defined(ESP8266)
        w->begin(sdaPin, sclPin);
        w->setClock(freq);
#elif defined(DALHAL_PLATFORM_TEENSY4)
        w->setSDA(sdaPin); // a pin that is not one of the port's (or its alternates) is ignored by the core
        w->setSCL(sclPin);
        w->begin();
        w->setClock(freq);
#else
        w->begin(sdaPin, sclPin, freq);
#endif
        portUsed[port] = true;
        I2C_Bus* bus = new I2C_Bus(port, sdaPin, sclPin, freq);
        bus->handle = w;
        return bus;
    }

    I2C_Bus::~I2C_Bus() {
#if defined(ESP32)
        static_cast<TwoWire*>(handle)->end();
#endif
        pinMode(sclPin, INPUT);
        pinMode(sdaPin, INPUT);
        portUsed[port] = false;
    }

    TwoWire* I2C_Bus::Wire() const { return static_cast<TwoWire*>(handle); }

    bool I2C_Bus::SetFreq(uint32_t hz) {
#if defined(ESP32)
        if (!static_cast<TwoWire*>(handle)->setClock(hz)) return false;
#else
        static_cast<TwoWire*>(handle)->setClock(hz);
#endif
        freq = hz;
        return true;
    }

    bool I2C_Bus::Probe(uint8_t addr) {
        TwoWire* w = static_cast<TwoWire*>(handle);
        w->beginTransmission(addr);
        return w->endTransmission(true) == 0;
    }

    bool I2C_Bus::Write(uint8_t addr, const uint8_t* data, size_t len) {
        if (len > MAX_TRANSFER) return false;
        TwoWire* w = static_cast<TwoWire*>(handle);
        w->beginTransmission(addr);
        if (len) w->write(data, len);
        return w->endTransmission(true) == 0;
    }

    size_t I2C_Bus::Read(uint8_t addr, uint8_t* buf, size_t len) {
        if (len == 0 || len > MAX_TRANSFER) return 0;
        TwoWire* w = static_cast<TwoWire*>(handle);
        size_t got = w->requestFrom(addr, (uint8_t)len);
        if (got > len) got = len;
        for (size_t i = 0; i < got; i++) buf[i] = (uint8_t)w->read();
        return got;
    }

    bool I2C_Bus::WriteRead(uint8_t addr, const uint8_t* wdata, size_t wlen, uint8_t* rbuf, size_t rlen) {
        if (wlen > MAX_TRANSFER || rlen == 0 || rlen > MAX_TRANSFER) return false;
        TwoWire* w = static_cast<TwoWire*>(handle);
        w->beginTransmission(addr);
        if (wlen) w->write(wdata, wlen);
        if (w->endTransmission(false) != 0) return false; // no stop: repeated start
        size_t got = w->requestFrom(addr, (uint8_t)rlen);
        if (got != rlen) { for (size_t i = 0; i < got; i++) w->read(); return false; }
        for (size_t i = 0; i < rlen; i++) rbuf[i] = (uint8_t)w->read();
        return true;
    }

}

#endif

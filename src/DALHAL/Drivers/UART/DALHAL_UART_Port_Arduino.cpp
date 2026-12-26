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

// UART_Port on the Arduino HardwareSerial objects (ESP32: Serial/Serial0, Serial1, Serial2, ESP8266: Serial),
// and on the Serial stubs of pc_sim
#include "DALHAL_UART_Port.h"
#if defined(DALHAL_BACKEND_ARDUINO) || defined(DALHAL_BACKEND_PC)

#include <Arduino.h>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>

namespace Drivers { // global, as Drivers::REGO600

#if defined(DALHAL_BACKEND_PC)
    using SerialType = SerialStub;
    static SerialType* const serials[] = { &::Serial, &::Serial1, &::Serial2 };
    static constexpr int CONSOLE_PORT = 0; // as esp32dev
#elif defined(ESP32)
    using SerialType = HardwareSerial;
#if ARDUINO_USB_CDC_ON_BOOT
    static SerialType* const serials[] = { &::Serial0
#else
    static SerialType* const serials[] = { &::Serial
#endif
#if SOC_UART_NUM > 1
        , &::Serial1
#endif
#if SOC_UART_NUM > 2
        , &::Serial2
#endif
    };
#if ARDUINO_USB_CDC_ON_BOOT
    static constexpr int CONSOLE_PORT = -1; // Serial is USB CDC, UART0 (Serial0) is free
#else
    static constexpr int CONSOLE_PORT = 0;  // Serial = UART0 = the console (SerialAPI, logger)
#endif
#elif defined(ESP8266)
    using SerialType = HardwareSerial;
    static SerialType* const serials[] = { &::Serial }; // Serial1 is TX only
    static constexpr int CONSOLE_PORT = -1; // the only full port, the devices may take it
#elif defined(DALHAL_PLATFORM_TEENSY4)
    // Teensy 4: Serial is USB (another class, the console), port n = Serialn on its fixed pins (alternate pins with
    // setRX/setTX, e.g. Serial1 rx 52 / tx 53 on the 4.1; a pin that is not one of the port's is ignored by the core)
    using SerialType = HardwareSerialIMXRT;
    static SerialType* const serials[] = { nullptr, &::Serial1, &::Serial2, &::Serial3, &::Serial4, &::Serial5, &::Serial6, &::Serial7
#if defined(ARDUINO_TEENSY41)
        , &::Serial8
#endif
    };
    static constexpr int CONSOLE_PORT = 0;
#endif
    static constexpr int SERIAL_COUNT = sizeof(serials) / sizeof(serials[0]);
    static bool portUsed[SERIAL_COUNT] = {};

    static SerialType* serialOf(void* handle) { return static_cast<SerialType*>(handle); }

    int UART_Port::PortCount() { return SERIAL_COUNT; }

    bool UART_Port::PortFree(int port) { return port >= 0 && port < SERIAL_COUNT && port != CONSOLE_PORT && !portUsed[port]; }

#if defined(DALHAL_PLATFORM_TEENSY4)
    // the core buffers are small (64 bytes rx, 40 tx), more memory is added per port; it is kept when the port
    // is closed (the core still points at it) and reused or grown by the next Open
    static uint8_t* rxExtra[SERIAL_COUNT] = {};
    static size_t rxExtraSize[SERIAL_COUNT] = {};
    static uint8_t* txExtra[SERIAL_COUNT] = {};
    static size_t txExtraSize[SERIAL_COUNT] = {};

    static bool growBuffer(uint8_t*& buf, size_t& size, size_t want) {
        if (want <= size) return true;
        uint8_t* b = (uint8_t*)malloc(want);
        if (b == nullptr) return false;
        free(buf); // the port is closed (end) so the core no longer uses the old one
        buf = b;
        size = want;
        return true;
    }

    UART_Port* UART_Port::Open(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud, size_t rxBufSize, size_t txBufSize) {
        if (port > 0 && port < SERIAL_COUNT && !portUsed[port]) {
            SerialType* s = serials[port];
            if (rxBufSize > 0 && growBuffer(rxExtra[port], rxExtraSize[port], rxBufSize)) s->addMemoryForRead(rxExtra[port], rxExtraSize[port]);
            if (txBufSize > 0 && growBuffer(txExtra[port], txExtraSize[port], txBufSize)) s->addMemoryForWrite(txExtra[port], txExtraSize[port]);
        }
        return Open(port, rxPin, txPin, baud);
    }
#else
    UART_Port* UART_Port::Open(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud, size_t, size_t) {
        return Open(port, rxPin, txPin, baud); // the Serial objects have their own buffers
    }
#endif

    bool UART_Port::SetBaud(uint32_t) { return false; }

#if defined(DALHAL_BACKEND_PC)
    bool UART_Port::SetRxInvert(bool) { return true; } // the stub has no signal levels
#else
    bool UART_Port::SetRxInvert(bool invert) { return !invert; }
#endif

    UART_Port* UART_Port::Open(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud) {
        if (port < 0 || port >= SERIAL_COUNT) {
            GlobalLogger.Error(F("UART port does not exist on this chip: "), std::to_string(port).c_str());
            return nullptr;
        }
        if (port == CONSOLE_PORT) {
            GlobalLogger.Error(F("UART port is the console: "), std::to_string(port).c_str());
            return nullptr;
        }
        if (portUsed[port]) {
            GlobalLogger.Error(F("UART port is already used by another device: "), std::to_string(port).c_str());
            return nullptr;
        }
        SerialType* s = serials[port];
#if defined(DALHAL_BACKEND_PC)
        s->begin((int)baud);
#elif defined(ESP32)
        s->begin(baud, SERIAL_8N1, rxPin, (txPin == NO_PIN) ? -1 : (int8_t)txPin);
#elif defined(ESP8266)
        bool swapped = (rxPin == 13 && txPin == 15);
        if (!swapped && !(rxPin == 3 && txPin == 1)) {
            GlobalLogger.Error(F("UART0 pins on ESP8266 are rx 3/tx 1 or rx 13/tx 15"));
            return nullptr;
        }
        s->begin(baud, SERIAL_8N1);
        if (swapped) s->swap();
#elif defined(DALHAL_PLATFORM_TEENSY4)
        s->setRX(rxPin);
        if (txPin != NO_PIN) s->setTX(txPin);
        s->begin(baud, SERIAL_8N1);
#endif
        portUsed[port] = true;
        UART_Port* p = new UART_Port(port, rxPin, txPin, baud);
        p->handle = s;
        return p;
    }

    UART_Port::~UART_Port() {
        SerialType* s = serialOf(handle);
        s->flush();
        s->end(); // frees the UART and its pins
        pinMode(rxPin, INPUT);
        if (txPin != NO_PIN) pinMode(txPin, INPUT);
        portUsed[port] = false;
    }

    size_t UART_Port::Available() { return (size_t)serialOf(handle)->available(); }

    int UART_Port::Read() {
        SerialType* s = serialOf(handle);
        if (!s->available()) return -1;
        return (int)s->read();
    }

    size_t UART_Port::Read(uint8_t* buf, size_t len) {
        SerialType* s = serialOf(handle);
        size_t n = 0;
        while (n < len && s->available()) buf[n++] = (uint8_t)s->read();
        return n;
    }

    size_t UART_Port::Write(const uint8_t* data, size_t len) { return serialOf(handle)->write(data, len); }

    void UART_Port::Flush() { serialOf(handle)->flush(); }

    void UART_Port::DiscardInput() {
        SerialType* s = serialOf(handle);
        size_t guard = 4096; // a stuck line can not keep this loop going
        while (s->available() && guard--) s->read();
    }

}

#endif

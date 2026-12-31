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

// how many full duplex UART ports the chip has, and the default port for devices (the last one, it is never
// the console): ESP32 3 (default 2, as Serial2 before), C3/C6 2 (default 1), ESP8266 1 (UART1 is TX only),
// pc_sim 3 as esp32dev
#if defined(DALHAL_PLATFORM_ESP32)
#include <soc/soc_caps.h>
#if defined(SOC_UART_HP_NUM)
#define DALHAL_UART_PORT_COUNT SOC_UART_HP_NUM // the LP UART (C6) has fixed pins, not used here
#else
#define DALHAL_UART_PORT_COUNT SOC_UART_NUM
#endif
#elif defined(DALHAL_PLATFORM_ESP8266)
#define DALHAL_UART_PORT_COUNT 1
#elif defined(DALHAL_PLATFORM_TEENSY4)
#define DALHAL_UART_PORT_COUNT 9  // port n = Serialn (1-8), port 0 = Serial = USB, the console
#elif defined(DALHAL_PLATFORM_RP2040)
#define DALHAL_UART_PORT_COUNT 2  // uart0/uart1, the console is USB so both are free

#else
#define DALHAL_UART_PORT_COUNT 3
#endif
#define DALHAL_UART_DEFAULT_PORT (DALHAL_UART_PORT_COUNT - 1)

namespace Drivers { // global, as Drivers::REGO600

    /**
     * One UART port (8N1) on a hardware UART, the only thing the UART devices use (no HardwareSerial in the devices).
     * One implementation per backend:
     *   DALHAL_UART_Port_Arduino.cpp  Arduino (Serial/Serial1/Serial2) and pc_sim (the Serial stubs)
     *   DALHAL_UART_Port_ESPIDF.cpp   ESP-IDF (driver/uart.h)
     * The ports are a limited resource: Open takes one, deleting the port gives it back, so two devices can never
     * use the same port. The port of the console (Serial / the ESP-IDF console) is taken from the start,
     * except on ESP8266 where UART0 is the only full port.
     */
    class UART_Port {
    public:
        /** as txPin: a receive only port (no TX pin is routed or touched) */
        static constexpr uint8_t NO_PIN = 0xFF;

        /** how many UART ports this chip/backend has (the console port included) */
        static int PortCount();
        /** is the port free (not opened, not the console) */
        static bool PortFree(int port);

        /**
         * opens the port (0..PortCount()-1) on the pins with baud, 8N1;
         * nullptr when the port does not exist, is in use, or the driver could not start (the reason is logged)
         * ESP8266: the pins are fixed, rx 3 / tx 1, or rx 13 / tx 15 (swapped)
         */
        static UART_Port* Open(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud);
        /**
         * as above with the driver buffer sizes (ESP-IDF, bytes, 0 = the defaults): a bigger receive buffer for
         * slow readers (e.g. a bridge to the network), a send buffer makes Write return at once (without one Write
         * waits until the bytes are in the hardware FIFO); the Arduino backends ignore them
         */
        static UART_Port* Open(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud, size_t rxBufferSize, size_t txBufferSize);

        /** changes the baud rate of the open port; false when the backend can not (Arduino) */
        bool SetBaud(uint32_t baud);
        /** inverts the received signal (idle low, e.g. an open collector optocoupler straight to the pin);
            false when the backend can not (Arduino ESP32/ESP8266), pc_sim: true (nothing to invert) */
        bool SetRxInvert(bool invert);

        /** waits until all is sent, closes the port, gives it back, the pins become inputs */
        ~UART_Port();

        UART_Port(const UART_Port&) = delete;
        UART_Port& operator=(const UART_Port&) = delete;

        int Port() const { return port; }
        uint32_t Baud() const { return baud; }

        /** how many received bytes can be read now */
        size_t Available();
        /** one received byte, -1 = none */
        int Read();
        /** up to len received bytes without waiting, returns how many */
        size_t Read(uint8_t* buf, size_t len);
        /** queues len bytes for sending, returns how many were taken */
        size_t Write(const uint8_t* data, size_t len);
        /** waits until all bytes are sent */
        void Flush();
        /** throws away all received bytes */
        void DiscardInput();

    private:
        UART_Port(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud) : port(port), rxPin(rxPin), txPin(txPin), baud(baud) {}

        int port;
        uint8_t rxPin;
        uint8_t txPin;
        uint32_t baud;
        void* handle = nullptr; // Arduino/pc: the HardwareSerial / Serial stub, ESP-IDF: not used (the port number is the handle)
    };

}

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

// UART_Port on the pico-sdk UART (hardware/uart.h): uart0/uart1 on their fixed pin choices (TX = pin%4 == 0,
// RX = pin%4 == 1, the port of a pin is ((pin+4)/8)%2), received bytes go to a ring buffer from the RX interrupt,
// reads never wait. Write waits until the bytes are in the 32 byte hardware FIFO. The console is USB, so both
// ports are free.
#include "DALHAL_UART_Port.h"
#if defined(DALHAL_BACKEND_PICOSDK)

#include <hardware/uart.h>
#include <hardware/gpio.h>
#include <hardware/irq.h>
#include <cstdlib>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>

namespace Drivers {

    static constexpr int PORT_COUNT = DALHAL_UART_PORT_COUNT;
    static constexpr size_t RX_BUFFER_SIZE = 256;

    /** the receive ring of one port: the interrupt writes head, the reader moves tail */
    struct RxRing {
        uint8_t* buf = nullptr;
        uint32_t size = 0;
        volatile uint32_t head = 0;
        volatile uint32_t tail = 0;
    };
    static RxRing rings[PORT_COUNT];
    static bool portUsed[PORT_COUNT] = {};

    static uart_inst_t* uartOf(int port) { return port == 0 ? uart0 : uart1; }

    static void rxDrain(int port) {
        uart_inst_t* u = uartOf(port);
        RxRing& r = rings[port];
        while (uart_is_readable(u)) {
            uint8_t b = (uint8_t)(uart_get_hw(u)->dr & 0xFF);
            uint32_t next = (r.head + 1) % r.size;
            if (next != r.tail) { r.buf[r.head] = b; r.head = next; } // full: the byte is dropped
        }
    }
    static void uart0Irq() { rxDrain(0); }
    static void uart1Irq() { rxDrain(1); }

    /** the UART of a pin for TX (pin%4 == 0) or RX (pin%4 == 1), -1 = the pin has no such function */
    static int uartOfPin(uint8_t pin, bool tx) {
        if (pin > 29 || (pin & 3) != (tx ? 0 : 1)) return -1;
        return ((pin + 4) >> 3) & 1;
    }

    int UART_Port::PortCount() { return PORT_COUNT; }

    bool UART_Port::PortFree(int port) { return port >= 0 && port < PORT_COUNT && !portUsed[port]; }

    UART_Port* UART_Port::Open(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud) {
        return Open(port, rxPin, txPin, baud, 0, 0);
    }

    UART_Port* UART_Port::Open(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud, size_t rxBufferSize, size_t txBufferSize) {
        (void)txBufferSize; // no send buffer: Write waits for the FIFO
        if (port < 0 || port >= PORT_COUNT) {
            GlobalLogger.Error(F("UART port does not exist on this chip: "), std::to_string(port).c_str());
            return nullptr;
        }
        if (portUsed[port]) {
            GlobalLogger.Error(F("UART port is already used by another device: "), std::to_string(port).c_str());
            return nullptr;
        }
        if (uartOfPin(rxPin, false) != port || (txPin != NO_PIN && uartOfPin(txPin, true) != port)) {
            GlobalLogger.Error(F("UART pins can not be used with port: "), std::to_string(port).c_str());
            return nullptr;
        }
        RxRing& r = rings[port];
        r.size = (uint32_t)((rxBufferSize > RX_BUFFER_SIZE) ? rxBufferSize : RX_BUFFER_SIZE);
        r.buf = static_cast<uint8_t*>(malloc(r.size));
        if (r.buf == nullptr) {
            GlobalLogger.Error(F("UART port could not start: "), "out of memory");
            return nullptr;
        }
        r.head = r.tail = 0;

        uart_inst_t* u = uartOf(port);
        uart_init(u, baud);
        uart_set_format(u, 8, 1, UART_PARITY_NONE);
        uart_set_hw_flow(u, false, false);
        uart_set_fifo_enabled(u, true);
        gpio_set_function(rxPin, GPIO_FUNC_UART);
        gpio_pull_up(rxPin); // an open line idles high instead of floating into break/garbage
        if (txPin != NO_PIN) gpio_set_function(txPin, GPIO_FUNC_UART);

        const uint irq = (port == 0) ? UART0_IRQ : UART1_IRQ;
        irq_set_exclusive_handler(irq, port == 0 ? uart0Irq : uart1Irq);
        irq_set_enabled(irq, true);
        uart_set_irq_enables(u, true, false); // RX (and RX timeout), not TX

        portUsed[port] = true;
        return new UART_Port(port, rxPin, txPin, baud);
    }

    UART_Port::~UART_Port() {
        uart_inst_t* u = uartOf(port);
        uart_tx_wait_blocking(u);
        uart_set_irq_enables(u, false, false);
        const uint irq = (port == 0) ? UART0_IRQ : UART1_IRQ;
        irq_set_enabled(irq, false);
        irq_remove_handler(irq, port == 0 ? uart0Irq : uart1Irq);
        uart_deinit(u);
        gpio_set_inover(rxPin, GPIO_OVERRIDE_NORMAL);
        gpio_init(rxPin); // SIO input
        if (txPin != NO_PIN) gpio_init(txPin);
        RxRing& r = rings[port];
        free(r.buf);
        r.buf = nullptr;
        r.size = 0;
        portUsed[port] = false;
    }

    bool UART_Port::SetBaud(uint32_t newBaud) {
        if (newBaud == 0) return false;
        uart_set_baudrate(uartOf(port), newBaud);
        baud = newBaud;
        return true;
    }

    bool UART_Port::SetRxInvert(bool invert) {
        gpio_set_inover(rxPin, invert ? GPIO_OVERRIDE_INVERT : GPIO_OVERRIDE_NORMAL);
        return true;
    }

    size_t UART_Port::Available() {
        const RxRing& r = rings[port];
        return (r.head + r.size - r.tail) % r.size;
    }

    int UART_Port::Read() {
        RxRing& r = rings[port];
        if (r.tail == r.head) return -1;
        uint8_t b = r.buf[r.tail];
        r.tail = (r.tail + 1) % r.size;
        return b;
    }

    size_t UART_Port::Read(uint8_t* buf, size_t len) {
        size_t n = 0;
        while (n < len) {
            int b = Read();
            if (b < 0) break;
            buf[n++] = (uint8_t)b;
        }
        return n;
    }

    size_t UART_Port::Write(const uint8_t* data, size_t len) {
        uart_write_blocking(uartOf(port), data, len);
        return len;
    }

    void UART_Port::Flush() { uart_tx_wait_blocking(uartOf(port)); }

    void UART_Port::DiscardInput() {
        RxRing& r = rings[port];
        r.tail = r.head;
    }

}

#endif

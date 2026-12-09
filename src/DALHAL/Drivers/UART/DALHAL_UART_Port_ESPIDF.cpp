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

// UART_Port on the ESP-IDF UART driver (driver/uart.h): the port is routed through the GPIO matrix to the
// configured pins, received bytes go to a driver ring buffer (interrupt), reads never wait.
#include "DALHAL_UART_Port.h"
#if defined(DALHAL_BACKEND_ESPIDF)

#include <driver/uart.h>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <sdkconfig.h>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>

namespace Drivers { // global, as Drivers::REGO600

    static constexpr int PORT_COUNT = DALHAL_UART_PORT_COUNT;
#if defined(CONFIG_ESP_CONSOLE_UART) && defined(CONFIG_ESP_CONSOLE_UART_NUM)
    static constexpr int CONSOLE_PORT = CONFIG_ESP_CONSOLE_UART_NUM; // Serial of ports/esp-idf (stdout/stdin)
#else
    static constexpr int CONSOLE_PORT = -1; // the console is USB (C3/C6 USB Serial/JTAG), all UARTs are free
#endif
    static bool portUsed[PORT_COUNT] = {};

    static constexpr int RX_BUFFER_SIZE = 256; // must be larger than the hardware FIFO (128)
    static constexpr int FLUSH_TIMEOUT_MS = 100;

    int UART_Port::PortCount() { return PORT_COUNT; }

    bool UART_Port::PortFree(int port) { return port >= 0 && port < PORT_COUNT && port != CONSOLE_PORT && !portUsed[port]; }

    UART_Port* UART_Port::Open(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud) {
        return Open(port, rxPin, txPin, baud, 0, 0);
    }

    bool UART_Port::SetBaud(uint32_t newBaud) {
        if (newBaud == 0 || uart_set_baudrate((uart_port_t)port, newBaud) != ESP_OK) return false;
        baud = newBaud;
        return true;
    }

    bool UART_Port::SetRxInvert(bool invert) {
        return uart_set_line_inverse((uart_port_t)port, invert ? UART_SIGNAL_RXD_INV : UART_SIGNAL_INV_DISABLE) == ESP_OK;
    }

    UART_Port* UART_Port::Open(int port, uint8_t rxPin, uint8_t txPin, uint32_t baud, size_t rxBufferSize, size_t txBufferSize) {
        // the driver wants buffers larger than the hardware FIFO (128), a send buffer of 0 = none
        const int rxSize = (rxBufferSize > (size_t)RX_BUFFER_SIZE) ? (int)rxBufferSize : RX_BUFFER_SIZE;
        const int txSize = (txBufferSize == 0) ? 0 : (txBufferSize > 256 ? (int)txBufferSize : 256);
        if (port < 0 || port >= PORT_COUNT) {
            GlobalLogger.Error(F("UART port does not exist on this chip: "), std::to_string(port).c_str());
            return nullptr;
        }
        if (port == CONSOLE_PORT) {
            GlobalLogger.Error(F("UART port is the console: "), std::to_string(port).c_str());
            return nullptr;
        }
        if (portUsed[port] || uart_is_driver_installed((uart_port_t)port)) {
            GlobalLogger.Error(F("UART port is already used by another device: "), std::to_string(port).c_str());
            return nullptr;
        }
        uart_config_t cfg = {};
        cfg.baud_rate = (int)baud;
        cfg.data_bits = UART_DATA_8_BITS;
        cfg.parity = UART_PARITY_DISABLE;
        cfg.stop_bits = UART_STOP_BITS_1;
        cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
        cfg.source_clk = UART_SCLK_DEFAULT;

        esp_err_t err = uart_driver_install((uart_port_t)port, rxSize, txSize, 0, nullptr, 0); // no TX buffer: Write waits for the FIFO
        if (err == ESP_OK) err = uart_param_config((uart_port_t)port, &cfg);
        if (err == ESP_OK) err = uart_set_pin((uart_port_t)port, (txPin == NO_PIN) ? UART_PIN_NO_CHANGE : (int)txPin, rxPin, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        if (err != ESP_OK) {
            if (uart_is_driver_installed((uart_port_t)port)) uart_driver_delete((uart_port_t)port);
            GlobalLogger.Error(F("UART port could not start: "), esp_err_to_name(err));
            return nullptr;
        }
        portUsed[port] = true;
        return new UART_Port(port, rxPin, txPin, baud);
    }

    UART_Port::~UART_Port() {
        uart_wait_tx_done((uart_port_t)port, pdMS_TO_TICKS(FLUSH_TIMEOUT_MS));
        uart_driver_delete((uart_port_t)port);
        gpio_reset_pin((gpio_num_t)rxPin);
        if (txPin != NO_PIN) gpio_reset_pin((gpio_num_t)txPin);
        portUsed[port] = false;
    }

    size_t UART_Port::Available() {
        size_t n = 0;
        if (uart_get_buffered_data_len((uart_port_t)port, &n) != ESP_OK) return 0;
        return n;
    }

    int UART_Port::Read() {
        uint8_t b = 0;
        return uart_read_bytes((uart_port_t)port, &b, 1, 0) == 1 ? (int)b : -1;
    }

    size_t UART_Port::Read(uint8_t* buf, size_t len) {
        if (len == 0) return 0;
        int n = uart_read_bytes((uart_port_t)port, buf, len, 0);
        return n < 0 ? 0 : (size_t)n;
    }

    size_t UART_Port::Write(const uint8_t* data, size_t len) {
        int n = uart_write_bytes((uart_port_t)port, data, len);
        return n < 0 ? 0 : (size_t)n;
    }

    void UART_Port::Flush() { uart_wait_tx_done((uart_port_t)port, pdMS_TO_TICKS(FLUSH_TIMEOUT_MS)); }

    void UART_Port::DiscardInput() { uart_flush_input((uart_port_t)port); }

}

#endif

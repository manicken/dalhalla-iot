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

#include "Arduino.h"

#include <cstdio>
#include <unistd.h> // fsync
#include "driver/gpio.h"
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "sdkconfig.h"
#if CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG
#include "hal/usb_serial_jtag_ll.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#endif

// ---------------- GPIO ----------------

void pinMode(uint8_t pin, uint8_t mode) {
    gpio_config_t cfg = {};
    cfg.pin_bit_mask = 1ULL << pin;
    cfg.intr_type = GPIO_INTR_DISABLE;
    cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    switch (mode) {
        case OUTPUT:         cfg.mode = GPIO_MODE_INPUT_OUTPUT; break; // INPUT_OUTPUT so digitalRead returns the output level, as on the Arduino core
        case INPUT_PULLUP:   cfg.mode = GPIO_MODE_INPUT; cfg.pull_up_en = GPIO_PULLUP_ENABLE; break;
        case INPUT_PULLDOWN: cfg.mode = GPIO_MODE_INPUT; cfg.pull_down_en = GPIO_PULLDOWN_ENABLE; break;
        case INPUT:
        default:             cfg.mode = GPIO_MODE_INPUT; break;
    }
    gpio_config(&cfg);
}

void digitalWrite(uint8_t pin, uint8_t val) {
    gpio_set_level((gpio_num_t)pin, val ? 1 : 0);
}

int digitalRead(uint8_t pin) {
    return gpio_get_level((gpio_num_t)pin);
}

int analogRead(uint8_t /*pin*/) {
    return 0;
}

// ---------------- Serial ----------------

ConsoleSerial Serial;
ConsoleSerial Serial1;

void ConsoleSerial::flush() {
    fflush(stdout);
}

int ConsoleSerial::peek() {
    if (peeked < 0) {
        int c = fgetc(stdin); // the console VFS is non blocking, EOF when nothing is received
        if (c != EOF) lastSource = 0;
        if (c == EOF) {
            clearerr(stdin);
            c = -1;
#if CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG
            // C3/C6: stdin is only the primary console (UART0), the USB-Serial/JTAG secondary console is output only
            // in ESP-IDF. Its receive FIFO is read here, so commands also work over the built in USB port (e.g.
            // InitialCfgGui with Web Serial). Polled, no driver: the console output keeps its own path. A full
            // FIFO is no loss, USB holds the host back until there is room.
            uint8_t b;
            if (usb_serial_jtag_ll_rxfifo_data_available() && usb_serial_jtag_ll_read_rxfifo(&b, 1) == 1) { c = b; lastSource = 1; }
#endif
        }
        if (c < 0) return -1;
        peeked = c;
    }
    return peeked;
}

int ConsoleSerial::available() {
    return peek() < 0 ? 0 : 1;
}

int ConsoleSerial::read() {
    int c = peek();
    peeked = -1;
    return c;
}

size_t ConsoleSerial::write(uint8_t b) {
    return fputc(b, stdout) == EOF ? 0 : 1;
}

size_t ConsoleSerial::write(const uint8_t* buffer, size_t size) {
    return fwrite(buffer, 1, size, stdout);
}

// ---------------- the binary path of the framed serial mode ----------------

#define CONSOLE_UART ((uart_port_t)CONFIG_ESP_CONSOLE_UART_NUM)
static constexpr int BIN_RX_BUF = 8192; // more than one encoded fs/put part (the host waits for its ack)
static constexpr int BIN_TX_BUF = 8192; // a frame is written at once, the main loop does not wait for the wire

bool ConsoleSerial::binaryBegin(uint32_t baud) {
    if (binarySource >= 0) return true;
    fflush(stdout); // the answer line of system/serial/framed is out before anything changes
    fsync(fileno(stdout));
#if CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG
    if (lastSource == 1) {
        if (!usb_serial_jtag_is_driver_installed()) {
            usb_serial_jtag_driver_config_t cfg = {};
            cfg.tx_buffer_size = BIN_TX_BUF;
            cfg.rx_buffer_size = BIN_RX_BUF;
            if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) return false;
        }
        usb_serial_jtag_vfs_use_driver(); // the console output (secondary) through the driver too
        binarySource = 1;
        peeked = -1;
        return true;
    }
#endif
#if defined(CONFIG_ESP_CONSOLE_UART_NUM)
    if (uart_driver_install(CONSOLE_UART, BIN_RX_BUF, BIN_TX_BUF, 0, nullptr, 0) != ESP_OK) return false;
    uart_vfs_dev_use_driver(CONFIG_ESP_CONSOLE_UART_NUM); // printf / ESP_LOG through uart_write_bytes (whole writes)
    if (baud > 0) {
        uart_wait_tx_done(CONSOLE_UART, pdMS_TO_TICKS(100));
        uart_set_baudrate(CONSOLE_UART, baud);
    }
    binarySource = 0;
    peeked = -1;
    return true;
#else
    (void)baud;
    return false; // no UART console (a USB-Serial/JTAG only console): not done
#endif
}

void ConsoleSerial::binaryEnd() {
    if (binarySource < 0) return;
#if CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG
    if (binarySource == 1) {
        usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(200));
        usb_serial_jtag_vfs_use_nonblocking();
        usb_serial_jtag_driver_uninstall();
        binarySource = -1;
        return;
    }
#endif
#if defined(CONFIG_ESP_CONSOLE_UART_NUM)
    uart_wait_tx_done(CONSOLE_UART, pdMS_TO_TICKS(500)); // the last frame ('X') is out at the old speed
    uart_set_baudrate(CONSOLE_UART, CONFIG_ESP_CONSOLE_UART_BAUDRATE);
    uart_vfs_dev_use_nonblocking(CONFIG_ESP_CONSOLE_UART_NUM);
    uart_driver_delete(CONSOLE_UART);
#endif
    binarySource = -1;
}

int ConsoleSerial::binaryRead(uint8_t* buf, size_t max) {
#if CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG
    if (binarySource == 1) {
        const int n = usb_serial_jtag_read_bytes(buf, (uint32_t)max, 0);
        return n < 0 ? 0 : n;
    }
#endif
#if defined(CONFIG_ESP_CONSOLE_UART_NUM)
    if (binarySource == 0) {
        const int n = uart_read_bytes(CONSOLE_UART, buf, (uint32_t)max, 0);
        return n < 0 ? 0 : n;
    }
#endif
    return 0;
}

bool ConsoleSerial::binaryWrite(const uint8_t* data, size_t len) {
#if CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG
    if (binarySource == 1) {
        if (!usb_serial_jtag_is_connected()) return false; // nobody reads: dropped, the host is gone
        // the ring buffer takes at most its size per write: half of it per piece (a frame is up to ~4 KB: one piece)
        for (size_t off = 0; off < len; ) {
            const size_t k = (len - off > (size_t)BIN_TX_BUF / 2) ? (size_t)BIN_TX_BUF / 2 : len - off;
            const int w = usb_serial_jtag_write_bytes(data + off, k, pdMS_TO_TICKS(200));
            if (w <= 0) return false;
            off += (size_t)w;
        }
        return true;
    }
#endif
#if defined(CONFIG_ESP_CONSOLE_UART_NUM)
    if (binarySource == 0) return uart_write_bytes(CONSOLE_UART, data, len) == (int)len; // tx_mux: one piece
#endif
    return false;
}

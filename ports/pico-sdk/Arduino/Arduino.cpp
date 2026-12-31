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

#include <pico/stdio.h>
#include <pico/stdio_usb.h>
#include <hardware/gpio.h>
#include <hardware/adc.h>

// ---------------- yield / delay ----------------

/** the network poll (PicoNet.cpp), a weak empty one when the network is not linked in */
extern "C" void dalhal_net_poll(void) __attribute__((weak));
extern "C" void dalhal_net_poll(void) {}
extern "C" void dalhal_watchdog_feed(void) __attribute__((weak));
extern "C" void dalhal_watchdog_feed(void) {}

void yield() {
    dalhal_net_poll();
}

void delay(unsigned long ms) {
    const uint32_t t0 = to_ms_since_boot(get_absolute_time());
    do {
        yield();
        dalhal_watchdog_feed(); // a long delay must not end in a watchdog reset
        sleep_us(100);
    } while (to_ms_since_boot(get_absolute_time()) - t0 < ms);
}

// ---------------- GPIO ----------------


void pinMode(uint8_t pin, uint8_t mode) {
    gpio_init(pin);
    switch (mode) {
        case OUTPUT:         gpio_set_dir(pin, GPIO_OUT); gpio_disable_pulls(pin); break;
        case INPUT_PULLUP:   gpio_set_dir(pin, GPIO_IN); gpio_pull_up(pin); break;
        case INPUT_PULLDOWN: gpio_set_dir(pin, GPIO_IN); gpio_pull_down(pin); break;
        case INPUT:
        default:             gpio_set_dir(pin, GPIO_IN); gpio_disable_pulls(pin); break;
    }
}

void digitalWrite(uint8_t pin, uint8_t val) {
    gpio_put(pin, val != 0);
}

int digitalRead(uint8_t pin) {
    // an output reads its output level, as on the Arduino cores
    return gpio_is_dir_out(pin) ? (int)((sio_hw->gpio_out >> pin) & 1u) : (gpio_get(pin) ? 1 : 0);
}

int analogRead(uint8_t pin) {
    if (pin < 26 || pin > 29) return 0;
    static bool adcOn = false;
    if (!adcOn) { adc_init(); adcOn = true; }
    adc_gpio_init(pin);
    adc_select_input(pin - 26);
    return (int)adc_read();
}

// ---------------- Serial ----------------

UsbSerial Serial;
UsbSerial Serial1;

UsbSerial::operator bool() const {
    return stdio_usb_connected();
}

void UsbSerial::flush() {
    stdio_flush();
}

int UsbSerial::peek() {
    if (peeked < 0) {
        const int c = stdio_getchar_timeout_us(0);
        if (c < 0) return -1; // PICO_ERROR_TIMEOUT: nothing received
        peeked = c & 0xFF;
    }
    return peeked;
}

int UsbSerial::available() {
    return peek() < 0 ? 0 : 1;
}

int UsbSerial::read() {
    const int c = peek();
    peeked = -1;
    return c;
}

int UsbSerial::readBytesNow(uint8_t* buf, size_t max) {
    size_t n = 0;
    if (peeked >= 0 && max > 0) { buf[n++] = (uint8_t)peeked; peeked = -1; }
    while (n < max) {
        const int c = stdio_getchar_timeout_us(0);
        if (c < 0) break;
        buf[n++] = (uint8_t)c;
    }
    return (int)n;
}

size_t UsbSerial::write(uint8_t b) {
    stdio_putchar_raw(b);
    return 1;
}

size_t UsbSerial::write(const uint8_t* buffer, size_t size) {
    // raw: no line ending changes (PICO_STDIO_ENABLE_CRLF_SUPPORT=0 too), binary frames pass unchanged; without a
    // host the USB driver drops the data after its timeout (PICO_STDIO_USB_STDOUT_TIMEOUT_US)
    stdio_put_string((const char*)buffer, (int)size, false, false);
    return size;
}

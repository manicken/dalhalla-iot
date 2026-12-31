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

/**
  pico-sdk part of the Arduino core subset (contract layer B), no Arduino core involved:
  time from the timer of the SDK, GPIO / ADC via the hardware_* libraries, Serial on the USB CDC of pico_stdio_usb
  (raw bytes both ways: the line endings and the frames of the serial API pass unchanged).
  The platform independent part is in ports/common/Arduino/ArduinoCommon.h
*/

#pragma once

#include <ArduinoCommon.h>
#include <Stream.h>

#include <pico/stdlib.h>
#include <pico/rand.h>
#include <hardware/sync.h>
#include <algorithm> // std::min/max
#include <cstdlib>   // ::random() (no arguments), the overloads below are the Arduino ones

/** the Arduino cores have it (PubSubClient uses it outside the ESP/PC builds) */
typedef bool boolean;

// ---------------- time ----------------


inline unsigned long millis() { return (unsigned long)to_ms_since_boot(get_absolute_time()); }
inline unsigned long micros() { return (unsigned long)time_us_32(); }
/** runs the network (lwIP, PicoNet::Poll) and feeds the watchdog: lwIP has no thread of its own, so everything
    that waits (delay, a loop with yield) keeps the network going, as QNEthernet does from yield() on Teensy */
void yield();
/** waits ms, with yield() all the time */
void delay(unsigned long ms);
inline void delayMicroseconds(unsigned int us) { busy_wait_us_32(us); }


// ---------------- interrupts (the command queue lock, bit-banged protocols) ----------------

inline void noInterrupts() { __asm volatile("cpsid i" ::: "memory"); }
inline void interrupts() { __asm volatile("cpsie i" ::: "memory"); }

// ---------------- math / random ----------------

using std::min;
using std::max;

/** 0 .. howbig-1, from the random generator of the SDK (pico_rand: ring oscillator + timer entropy) */
inline long random(long howbig) { return howbig <= 0 ? 0 : (long)(get_rand_32() % (uint32_t)howbig); }
/** howsmall .. howbig-1 */
inline long random(long howsmall, long howbig) { return howsmall >= howbig ? howsmall : random(howbig - howsmall) + howsmall; }
/** pico_rand has its own entropy, nothing to seed */
inline void randomSeed(unsigned long) {}

// ---------------- GPIO ----------------

void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t val);
int digitalRead(uint8_t pin);
/** GPIO 26..29 (ADC0..3), 12 bits (0..4095); other pins 0 */
int analogRead(uint8_t pin);

// ---------------- Serial ----------------

/** Serial on the USB CDC port (pico_stdio_usb) */
class UsbSerial : public Stream {
public:
    void begin(unsigned long /*baud*/) {} // USB: no speed, stdio_init_all() in main_pico.cpp starts it
    void end() {}
    /** true while a host has the port open (DTR) */
    explicit operator bool() const;
    void flush() override;
    int available() override;
    int read() override;
    int peek() override;
    size_t write(uint8_t b) override;
    size_t write(const uint8_t* buffer, size_t size) override;
    using Print::write;
    /** non blocking: what has arrived, at most max bytes (the framed serial mode) */
    int readBytesNow(uint8_t* buf, size_t max);
private:
    int peeked = -1;
};

extern UsbSerial Serial;
/** the debug channel of the Arduino target (UART1 there), here the same USB port as Serial */
extern UsbSerial Serial1;
#define HardwareSerial Stream

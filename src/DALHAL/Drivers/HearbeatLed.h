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

#include <Arduino.h>

#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

namespace HeartbeatLed
{

#if defined (ESP32WROVER_E_IE)
    #define HEARTBEATLED_PIN 0
    #define HEARTBEATLED_ACTIVESTATE LOW
    #define HEARTBEATLED_INACTIVESTATE HIGH
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#elif defined (ESP32DEV)
    #define HEARTBEATLED_PIN 2
    #define HEARTBEATLED_ACTIVESTATE HIGH
    #define HEARTBEATLED_INACTIVESTATE LOW
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#elif defined (ESP8266)
    #define HEARTBEATLED_PIN 0
    #define HEARTBEATLED_ACTIVESTATE LOW
    #define HEARTBEATLED_INACTIVESTATE HIGH
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#elif defined(seeed_xiao_esp32c3)
    #define HEARTBEATLED_PIN 2
    #define HEARTBEATLED_ACTIVESTATE LOW
    #define HEARTBEATLED_INACTIVESTATE HIGH
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#elif defined(esp32c3_wroom_02u)
    #define HEARTBEATLED_PIN -1 // the bare module has no LED: set one with the "Heartbeat" item of /sys/cfg.json
    #define HEARTBEATLED_ACTIVESTATE HIGH
    #define HEARTBEATLED_INACTIVESTATE LOW
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#elif defined(waveshare_esp32c3_zero)

    #define HEARTBEATLED_PIN 2
    #define HEARTBEATLED_ACTIVESTATE LOW
    #define HEARTBEATLED_INACTIVESTATE HIGH
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#elif defined(__IMXRT1062__)
    #define HEARTBEATLED_PIN 13 // the board LED (Teensy 4.0/4.1), shared with SPI SCK
    #define HEARTBEATLED_ACTIVESTATE HIGH
    #define HEARTBEATLED_INACTIVESTATE LOW
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#elif defined(DALHAL_PICO_SDK)
    #define HEARTBEATLED_PIN 25 // the board LED of the Raspberry Pi Pico (not Pico W: its LED is on the WiFi chip)
    #define HEARTBEATLED_ACTIVESTATE HIGH
    #define HEARTBEATLED_INACTIVESTATE LOW
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#elif defined(waveshare_esp32c6_zero)

    #define HEARTBEATLED_PIN 2
    #define HEARTBEATLED_ACTIVESTATE LOW
    #define HEARTBEATLED_INACTIVESTATE HIGH
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#else
    #define HEARTBEATLED_PIN 2
    #define HEARTBEATLED_ACTIVESTATE HIGH
    #define HEARTBEATLED_INACTIVESTATE LOW
    #define HEARTBEATLED_DEFAULT_ON_INTERVAL 100
    #define HEARTBEATLED_DEFAULT_OFF_INTERVAL 4000
#endif

    extern unsigned long HEARTBEATLED_ON_INTERVAL;
    extern unsigned long HEARTBEATLED_OFF_INTERVAL;

    /*
      The pin: HEARTBEATLED_PIN of the board by default. That default gives way: while a device of /hal/cfg.json
      (or another system item) has the pin reserved, the heartbeat does not touch it, so existing configs that use
      the pin keep working. The /sys/cfg.json item "Heartbeat" (Sys_Heartbeat) calls Configure: another pin/level/
      timing, locked as a system pin, or off (pin -1).
    */

    /** pin -1 = off; locked: the pin is reserved for the heartbeat (the system item), it never gives way */
    void Configure(int pin, bool activeHigh, unsigned long onInterval, unsigned long offInterval, bool locked);
    /** the pin in use, -1 = off */
    int Pin();
    /** false while the pin is used by something else (the default gives way) or the heartbeat is off */
    bool Driving();

    /** starts the blinking with the current settings (the board default unless Configure was called) */
    void setup();
    /** the same with other timings (crash and failsafe: fast blink on the board default) */
    void setup(unsigned long onInterval, unsigned long offInterval);
    bool parseCmd(DALHAL::ZeroCopyString& zcCmd, DALHAL::StringBuilderStreamer& sbs);
    void task(void);
    
}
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

#include "HearbeatLed.h"
#include <DALHAL/Support/ConvertHelper.h>
#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h> // IsPinReserved

namespace HeartbeatLed
{
    unsigned long HEARTBEATLED_ON_INTERVAL = HEARTBEATLED_DEFAULT_ON_INTERVAL;
    unsigned long HEARTBEATLED_OFF_INTERVAL = HEARTBEATLED_DEFAULT_OFF_INTERVAL;
    int ledState = LOW;             // ledState used to set the LED
    unsigned long previousMillis = 0;        // will store last time LED was updated
    unsigned long currentMillis = 0;
    unsigned long currentInterval = 0;
    
    bool parseCmd(DALHAL::ZeroCopyString& zcStr, DALHAL::StringBuilderStreamer& sbs)
    {
        DALHAL::ZeroCopyString zcCmd = zcStr.SplitOffHead('/');
        if (zcCmd.EqualsIC(F("set"))) {
            zcCmd = zcStr.SplitOffHead('/');
            DALHAL::ZeroCopyString zcValue = zcStr.SplitOffHead('/');
            if (zcValue.Length() == 0) {
                sbs.write(F("Error - 'set' cmd value missing: >>>")); sbs.write(zcCmd); sbs.write(F("<<<"));
                return false;
            }
            DALHAL::NumberResult numRes = zcValue.ConvertStringToNumber();
            if (numRes.type != DALHAL::NumberType::UINT32) {
                sbs.write(F("Error - 'set' cmd value is not a unsigned integer: >>>")); sbs.write(zcValue); sbs.write(F("<<<"));
                return false;
            }
            if (zcCmd.EqualsIC(F("on"))) {
                HeartbeatLed::HEARTBEATLED_ON_INTERVAL = numRes.u32;
            } else if (zcCmd.EqualsIC(F("off"))) {
                HeartbeatLed::HEARTBEATLED_OFF_INTERVAL = numRes.u32;
            } else {
                sbs.write(F("Error - 'set' cmd not found: >>>")); sbs.write(zcCmd); sbs.write(F("<<< (possible cmds: on, off)"));
                return false;
            }
            sbs.write(F("{\"OK\":\"value set\"}"));
            return true;
        } else {
            sbs.write(F("Error - cmd not found: >>>")); sbs.write(zcCmd); sbs.write(F("<<< (possible cmds: set)"));
            return false;
        }
        
    }
    static int ledPin = HEARTBEATLED_PIN;
    static int activeLevel = HEARTBEATLED_ACTIVESTATE;
    static int inactiveLevel = HEARTBEATLED_INACTIVESTATE;
    static bool pinLocked = false; // reserved for the heartbeat by the system item, never gives way
    static bool driving = false;   // the pin is an output of the heartbeat now

    /** the default pin gives way to a device that has it reserved; a locked one is the heartbeat's own */
    static bool pinUsable() {
        if (ledPin < 0) return false;
        if (pinLocked) return true;
        return !DALHAL::GPIO_manager::IsPinReserved((uint8_t)ledPin);
    }

    void Configure(int pin, bool activeHigh, unsigned long onInterval, unsigned long offInterval, bool locked)
    {
        if (driving && pin != ledPin) pinMode(ledPin, INPUT); // the old pin is not the heartbeat's any more
        driving = false;
        ledPin = pin;
        activeLevel = activeHigh ? HIGH : LOW;
        inactiveLevel = activeHigh ? LOW : HIGH;
        HEARTBEATLED_ON_INTERVAL = onInterval;
        HEARTBEATLED_OFF_INTERVAL = offInterval;
        pinLocked = locked;
    }

    int Pin() { return ledPin; }
    bool Driving() { return driving; }

    void setup(unsigned long onInterval, unsigned long offInterval)
    {
        HEARTBEATLED_OFF_INTERVAL = offInterval;
        HEARTBEATLED_ON_INTERVAL = onInterval;
        setup();
    }
    void setup(void)
    {
        ledState = LOW;
        previousMillis = millis();
        driving = false;
        if (pinUsable()) {
            pinMode(ledPin, OUTPUT);
            digitalWrite(ledPin, inactiveLevel);
            driving = true;
        }
    }
    void task(void)
    {
        if (ledPin < 0) return;
        currentMillis = millis();
        currentInterval = currentMillis - previousMillis;
        const bool toggle = (ledState == LOW) ? (currentInterval > HEARTBEATLED_OFF_INTERVAL) : (currentInterval > HEARTBEATLED_ON_INTERVAL);
        if (!toggle) return;
        previousMillis = currentMillis;

        // checked at the toggles only: a device of the cfg may have taken the pin, or given it back
        if (!pinUsable()) {
            driving = false; // hands off, the device owns the pin now
            ledState = LOW;
            return;
        }
        if (!driving) {
            pinMode(ledPin, OUTPUT);
            driving = true;
        }
        ledState = (ledState == LOW) ? HIGH : LOW;
        digitalWrite(ledPin, (ledState == HIGH) ? activeLevel : inactiveLevel);
    }
}
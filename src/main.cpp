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

// The Arduino entry point (ESP32, ESP8266): the firmware itself is src/App/App.cpp, the same for every target.
// What is here are the Arduino only additions, run from the App hooks: the debug console, the OTA callbacks,
// the WiFi status on the boot display (USE_DISPLAY in main.h) and the start time log on the SD card.
#if defined(ESP32) || defined(ESP8266)

#include "main.h"

#include <App/App.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <System/WiFiConnectionManager.h>


#define BUILD_VER "1.0"

#ifdef WIFI_CONNECTION_MANAGER_H
void onWiFiEvent(WiFiConnectionManager::Event event, const char* info) {
    switch (event) {
        case WiFiConnectionManager::Event::STA_CONNECT_SUCCESS: {
            Serial.println(F("\r\n--------------------------"));
            Serial.print(F("✓ WiFi connected: ")); Serial.println(info);
            Serial.println(F("\r\n--------------------------"));
            Serial.println(F("wifi/status/ok/connect"));
#if defined(USE_DISPLAY)
            display.setCursor(0, 9);
            display.println(F("WiFi connected"));
            display.setCursor(0, 17);
            display.println(WiFi.localIP());
            display.display();
            delay(2000); // allow user to see result
#endif
            // network services are started by App (network up), which follows directly after this event
            break;
        }

        case WiFiConnectionManager::Event::STA_CONNECT_FAILED: {
            Serial.print(F("✗ WiFi failed: ")); Serial.println(info);
            Serial.println(F("wifi/status/error/connect"));
#if defined(USE_DISPLAY)
            display.setCursor(0, 9);
            display.println(F("WiFi FAIL"));
            display.display();
            delay(2000); // allow user to see result
#endif
            // Fallback to local AP configuration
            break;
        }

        case WiFiConnectionManager::Event::AP_STARTED: {
            Serial.print(F("★ AP mode active: ")); Serial.println(info);
#if defined(USE_DISPLAY)
            display.setCursor(0, 9);
            display.println(F("AP mode active"));
            display.display();
            delay(2000); // allow user to see result
#endif
            // Start your configuration web server here
            break;
        }
        case WiFiConnectionManager::Event::AP_TO_STA_SUCCESS: {
            Serial.print(F("✓ Reconnected from AP:")); Serial.println(info);
#if defined(USE_DISPLAY)
            display.setCursor(0, 9);
            display.println(F("Reconnected from AP"));
            display.display();
            delay(2000); // allow user to see result
#endif
            break;
        }
        case WiFiConnectionManager::Event::RECONNECT_ATTEMPT: {
            Serial.println(F("↻ Attempting WiFi reconnection from AP..."));
#if defined(USE_DISPLAY)
            display.setCursor(0, 9);
            display.println(F("Attempting WiFi reconnection from AP"));
            display.display();
            delay(2000); // allow user to see result
#endif
            break;
        }
    }
}
#endif

/**************************************************************************/

using FlashStringGetter = void (*)(DALHAL::StringBuilderStreamer& sbs);

struct DeviceInfo {
    FlashStringGetter fstr;

};
#if defined(ESP8266)
#define FLASH_STRING(str) \
    [](DALHAL::StringBuilderStreamer& sbs) { sbs.write_jsonQuoted(F(str));}
#elif defined (ESP32)
#define FLASH_STRING(str) \
    [](DALHAL::StringBuilderStreamer& sbs) { sbs.write_jsonQuoted(str); }
#endif

constexpr DeviceInfo devices[] = {
    { FLASH_STRING("Temperature") },
    { FLASH_STRING("Humidity") }
};
const size_t devices_count = sizeof(devices) / sizeof(devices[0]);

bool DebugPrint(const char* str, size_t len) {
    DEBUG_UART.write(str, len);
    return true;
}

/** App hook: after the crash check, before the rest of App::Setup() */
static void afterCrashCheck() {
    DEBUG_UART.begin(115200);
    DEBUG_UART.setDebugOutput(true);

    DALHAL::StringBuilderStreamer sbs(nullptr, DebugPrint);
    for (size_t i=0;i<devices_count;i++) {
        devices[i].fstr(sbs);
        sbs.write_char('\r');
        sbs.write_char('\n');
    }
    sbs.flush();

    OTA::pre_setup(); // the ArduinoOTA callbacks (progress log)

    DEBUG_UART.printf_P(Info::getResetReasonStr());

#if defined(USE_DISPLAY)
    init_display();
#endif
    // the SD card is found at boot by App (DALHAL/Drivers/SD), the board settings are build flags there
#ifdef WIFI_CONNECTION_MANAGER_H
#if defined(USE_DISPLAY)
    display.setCursor(0, 0);
    display.println(F("WiFi connecting..."));
    display.display();
#endif
    // WiFi specific events (display/log), the link independent service start is in App
    WiFiConnectionManager::setEventCallback(onWiFiEvent);
#endif
}

void setup() {
    App::Hooks hooks;
    hooks.afterCrashCheck = afterCrashCheck;
    App::Setup(hooks);
}

void loop() {
    App::Loop();
}

#if defined(USE_DISPLAY)
void init_display(void)
{
    delay(1000);
#if defined(ESP32)
    Wire.begin(21, 22, 100000); // SDA=21, SCL=22
#elif defined(ESP8266)
    Wire.begin(4, 5); // SDA=21, SCL=22
#endif
    if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
        DEBUG_UART.println(F("OLED init fail"));
        return;
    }

    DEBUG_UART.println(F("OLED OK"));
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0,0);
    //display.println(F("Hello ESP32!"));
    display.display(); // <--- push buffer to screen
}
#endif


#endif

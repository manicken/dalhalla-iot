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

// the boot display: the item BootDisplay and the code that shows the boot (the API: DALHAL_BootDisplay.h)

#include "DALHAL_Sys_BootDisplay.h"
#include "DALHAL_BootDisplay.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <cstring>
#include <string>
#include <DALHAL/Devices/Display/SSD1306/DALHAL_Adafruit_SSD1306.h>
#include <DALHAL/Core/Manager/DALHAL_DeviceManager.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include "DALHAL_Sys_BootDisplay_JSON_Schema.h"

// the text: size 1 = 6x8 px per character
#define DALHAL_BOOT_DISPLAY_COLS 21
#define DALHAL_BOOT_DISPLAY_LINE_H 8

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase Sys_BootDisplay::RegistryDefine = { Create, &JsonSchema::Sys_BootDisplay::Root };

    namespace {
        Sys_BootDisplay* active = nullptr; // the display that shows the boot now
        std::string lines[64 / DALHAL_BOOT_DISPLAY_LINE_H];
        int lineCount = 0;
        std::string lastText; // the same text again (a repeated log entry) is not added

        Adafruit_SSD1306* panelOf(Sys_BootDisplay* d) { return static_cast<Adafruit_SSD1306*>(d->panel); }
        int maxLines(Sys_BootDisplay* d) { return d->height / DALHAL_BOOT_DISPLAY_LINE_H; }

        void addLine(const std::string& line) {
            const int max = maxLines(active);
            if (lineCount == max) {
                for (int i = 1; i < max; i++) lines[i - 1] = lines[i];
                lineCount--;
            }
            lines[lineCount++] = line;
        }

        void redraw() {
            Adafruit_SSD1306* p = panelOf(active);
            p->clearDisplay();
            for (int i = 0; i < lineCount; i++) {
                p->setCursor(0, i * DALHAL_BOOT_DISPLAY_LINE_H);
                p->print(lines[i].c_str());
            }
            p->display();
        }

        /** the warnings and errors logged during the boot */
        void onLogEntry(const LogEntry& e) {
            if (e.level == Loglevel::Info) return;
            std::string text = (e.level == Loglevel::Error) ? "E " : "W ";
            if (e.isCode) { text += "code " + std::to_string(e.errorCode); }
            else if (e.message != nullptr) { text += reinterpret_cast<const char*>(e.message); } // flash strings are plain on ESP32
            if (e.text != nullptr) { text += ' '; text += e.text; }
            BootDisplay::Print(text.c_str());
        }

        /** right before the devices of /hal/cfg.json are created: they may use the pins (DeviceManager hook) */
        void release(uint32_t deviceCount) {
            if (active == nullptr) return;
            Sys_BootDisplay* d = active;
            const std::string msg = "hal cfg ok, " + std::to_string(deviceCount) + " devices";
            BootDisplay::Print(msg.c_str());
            GlobalLogger.onEntry = nullptr;
            DeviceManager::BeforeCreateDevices = nullptr;
            active = nullptr;

            Adafruit_SSD1306* p = panelOf(d);
            if (d->onBootEnd == Sys_BootDisplay::OnBootEnd::Clear) { p->clearDisplay(); p->display(); }
            else if (d->onBootEnd == Sys_BootDisplay::OnBootEnd::Off) { p->ssd1306_command(SSD1306_DISPLAYOFF); }
            // keep: nothing is sent, the panel keeps its content while it has power (the idle bus says nothing)
            delete p; // frees the frame buffer only, nothing is sent to the panel
            d->panel = nullptr;
            if (d->ownsBus) {
                delete d->bus; // the port is free again, the pins become inputs (tri-state)
            }
            d->bus = nullptr;
            d->released = true;
        }
    }

    namespace BootDisplay {
        void Print(const char* text) {
            if (active == nullptr || text == nullptr) return;
            if (lastText == text) return;
            lastText = text;
            // wraps at the panel width, a long text takes several lines
            const size_t len = strlen(text);
            for (size_t pos = 0; pos < len || pos == 0; pos += DALHAL_BOOT_DISPLAY_COLS) {
                addLine(std::string(text + pos, (len - pos) < DALHAL_BOOT_DISPLAY_COLS ? (len - pos) : DALHAL_BOOT_DISPLAY_COLS));
                if (len == 0) break;
            }
            redraw();
        }
        bool Active() { return active != nullptr; }
    }

    Device* Sys_BootDisplay::Create(DeviceCreateContext& context) { return new Sys_BootDisplay(context); }

    Sys_BootDisplay::Sys_BootDisplay(DeviceCreateContext& context) : Device(context.deviceType) {
        JsonSchema::Sys_BootDisplay::Extractors::Apply(context, this); // own pins or the system bus (borrowed)
        if (ownsBus) bus = Drivers::I2C_Bus::Open(busPort, (uint8_t)sda, (uint8_t)scl, busFreq);
        if (bus == nullptr) { GlobalLogger.Error(F("BootDisplay - no I2C bus (see the log), no boot display")); return; }
        if (active != nullptr) return; // only one (registry maxCount 1)

        // 400 kHz while drawing, then back to the bus clock (as the SSD1306 device of /hal/cfg.json)
        Adafruit_SSD1306* p = new Adafruit_SSD1306(128, height, bus->Wire(), -1, 400000UL, bus->Freq());
        if (!p->begin(SSD1306_SWITCHCAPVCC, addr, true, true)) {
            GlobalLogger.Error(F("BootDisplay - the SSD1306 did not answer (address, wiring?)"));
            delete p;
            if (ownsBus) { delete bus; bus = nullptr; }
            return;
        }
        p->setTextSize(1);
        p->setTextColor(SSD1306_WHITE);
        p->setTextWrap(false); // Print wraps itself
        panel = p;
        active = this;
        lineCount = 0;
        lastText.clear();
        GlobalLogger.onEntry = onLogEntry;
        DeviceManager::BeforeCreateDevices = release;
        BootDisplay::Print("DALHAL booting");
    }

    void Sys_BootDisplay::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("bus"), ownsBus ? F("own pins") : F("system bus"));
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("sda"), (int32_t)sda);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("scl"), (int32_t)scl);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("height"), (uint32_t)height);
        sbs.write_json_value_separator();
        sbs.write_jsonString(F("state"), released ? F("released (boot ended)") : (panel != nullptr ? F("showing the boot") : F("error")));
    }
}

#endif

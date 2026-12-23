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

// /sys/cfg.json item BootDisplay: an SSD1306 on I2C that shows the boot, see DALHAL_BootDisplay.h

#include "DALHAL_SystemDevices.h"
#include "DALHAL_BootDisplay.h"

#if defined(DALHAL_PLATFORM_ESP32)

#include <cstdlib>
#include <cstring>
#include <strings.h> // strcasecmp
#include <string>
#include <DALHAL/Devices/Display/SSD1306/DALHAL_Adafruit_SSD1306.h>
#include <DALHAL/Core/Manager/DALHAL_DeviceManager.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringHexBytes.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringUID_Path.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/String/DALHAL_JSON_Schema_StringAnyOfArrayConstrained.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_ModeSelector.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

// the text: size 1 = 6x8 px per character
#define DALHAL_BOOT_DISPLAY_COLS 21
#define DALHAL_BOOT_DISPLAY_LINE_H 8

namespace DALHAL {

    namespace JsonSchema {
        namespace Sys_BootDisplay {
            void Apply_PinsMode(const DALHAL::DeviceCreateContext& context, void* out);
            void Apply_SysMode(const DALHAL::DeviceCreateContext& context, void* out);

            // mode "own pins": the display opens its own I2C port, closed again when the boot ends (temporary pins);
            // mode "system bus": "sys", the uid of an I2C item of this file (it stays open, the system's)
            constexpr SchemaHardwarePin sdaField = {"sda", FieldPolicy::ModeDefine, (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::OUT | GPIO_manager::PinFunc::IN)};
            constexpr SchemaHardwarePin sclField = {"scl", FieldPolicy::ModeDefine, (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::OUT | GPIO_manager::PinFunc::IN)};
            constexpr const Registry::DefineBase* sysTypes[] = { &DALHAL::Sys_I2C::RegistryDefine, nullptr };
            constexpr SchemaStringUID_Path sysField = {"sys", FieldPolicy::ModeDefine, Gui::Dropdown, sysTypes};
            constexpr SchemaUInt busField = {"bus", FieldPolicy::Optional, (uint32_t)0, (uint32_t)1, (uint32_t)0};
            constexpr SchemaUInt freqField = {"freq", FieldPolicy::Optional, (uint32_t)(10 * 1000), (uint32_t)(1000 * 1000), (uint32_t)(400 * 1000)};

            constexpr SchemaStringHexBytes addrField = {"addr", FieldPolicy::Optional, "3C", 1};
            constexpr SchemaUInt heightField = {"height", FieldPolicy::Optional, (uint32_t)32, (uint32_t)64, (uint32_t)64}; // 32 or 64 (128 wide)

            constexpr const char* ON_BOOT_END_KEEP = "keep";
            constexpr const char* ON_BOOT_END_CLEAR = "clear";
            constexpr const char* ON_BOOT_END_OFF = "off";
            constexpr const char* onBootEndValues[] = {ON_BOOT_END_KEEP, ON_BOOT_END_CLEAR, ON_BOOT_END_OFF, nullptr};
            constexpr ByArrayConstraints onBootEndConstraints = {onBootEndValues, ByArrayConstraints::Policy::IgnoreCase};
            constexpr SchemaStringAnyOfArrayConstrained onBootEndField = {"onBootEnd", FieldPolicy::Optional, ON_BOOT_END_KEEP, &onBootEndConstraints};

            constexpr ModeConjunctionDefine pinsModeConj[] = {
                { &sdaField, true }, { &sclField, true }, { &sysField, false },
                { nullptr, false }
            };
            constexpr ModeConjunctionDefine sysModeConj[] = {
                { &sysField, true }, { &sdaField, false }, { &sclField, false },
                { &busField, false }, { &freqField, false }, // they belong to the system bus
                { nullptr, false }
            };
            constexpr const ModeSelector modes[] = {
                {"own pins", pinsModeConj, Apply_PinsMode},
                {"system bus", sysModeConj, Apply_SysMode},
                {nullptr, nullptr, nullptr}
            };

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &sysField, &sdaField, &sclField, &busField, &freqField,
                &addrField, &heightField, &onBootEndField,
                nullptr,
            };
            constexpr JsonObjectSchema Root = {"BootDisplay", fields, modes, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};

            void Apply_PinsMode(const DALHAL::DeviceCreateContext& context, void* o) {
                auto* out = static_cast<DALHAL::Sys_BootDisplay*>(o);
                const JsonVariant& j = *context.jsonObjItem;
                out->sda = sdaField.ExtractFrom(j);
                out->scl = sclField.ExtractFrom(j);
                // the pins stay DYNAMIC (not ReserveSystemPin): free for /hal/cfg.json, the display lets go first
                out->bus = Drivers::I2C_Bus::Open((int)busField.ExtractFrom(j), (uint8_t)out->sda, (uint8_t)out->scl, freqField.ExtractFrom(j));
                out->ownsBus = true;
            }

            void Apply_SysMode(const DALHAL::DeviceCreateContext& context, void* o) {
                auto* out = static_cast<DALHAL::Sys_BootDisplay*>(o);
                const char* sysUid = sysField.ExtractFrom(*context.jsonObjItem);
                Sys_I2C* sys = FindSystemI2CBus(sysUid); // the buses are created first (SystemConfig::Load)
                if (sys == nullptr) { GlobalLogger.Error(F("BootDisplay - \"sys\" is not an I2C item of /sys/cfg.json: "), sysUid ? sysUid : ""); return; }
                out->bus = sys->bus;
                out->sda = sys->sda;
                out->scl = sys->scl;
                out->ownsBus = false;
            }
        }
    }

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
        const JsonVariant& j = *context.jsonObjItem;
        uid = encodeUID(JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j));
        const char* addrStr = JsonSchema::Sys_BootDisplay::addrField.ExtractFrom(j);
        addr = (uint8_t)strtoul(addrStr ? addrStr : "3C", nullptr, 16);
        height = (JsonSchema::Sys_BootDisplay::heightField.ExtractFrom(j) <= 32) ? 32 : 64;
        const char* end = JsonSchema::Sys_BootDisplay::onBootEndField.ExtractFrom(j);
        if (end != nullptr && strcasecmp(end, JsonSchema::Sys_BootDisplay::ON_BOOT_END_CLEAR) == 0) onBootEnd = OnBootEnd::Clear;
        else if (end != nullptr && strcasecmp(end, JsonSchema::Sys_BootDisplay::ON_BOOT_END_OFF) == 0) onBootEnd = OnBootEnd::Off;

        JsonSchema::ModeSelector::Apply(JsonSchema::Sys_BootDisplay::Root.modes, context, this); // opens or borrows the bus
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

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

#include "DALHAL_DeviceReport.h"

#include <vector>

namespace DALHAL {

    namespace {
        struct Entry {
            const Device* device;
            uint32_t seq;
            DeviceReports::Level level;
            std::string text;
        };
        std::vector<Entry> entries; // only the devices that have reported, few: a linear search is fine

        Entry* find(const Device* device) {
            for (Entry& e : entries) { if (e.device == device) return &e; }
            return nullptr;
        }
    }

    void DeviceReports::Post(const Device* device, Level level, const char* text) {
        if (device == nullptr) return;
        Entry* e = find(device);
        if (e == nullptr) {
            entries.push_back(Entry{device, 0, level, std::string()});
            e = &entries.back();
        }
        e->seq++;
        e->level = level;
        e->text = (text != nullptr) ? text : "";
    }

    uint32_t DeviceReports::Seq(const Device* device) {
        const Entry* e = find(device);
        return e ? e->seq : 0;
    }

    bool DeviceReports::Last(const Device* device, Level& level, std::string& text) {
        const Entry* e = find(device);
        if (e == nullptr) return false;
        level = e->level;
        text = e->text;
        return true;
    }

    const char* DeviceReports::LevelToString(Level level) {
        switch (level) {
            case Level::Info: return "info";
            case Level::Warn: return "warning";
            case Level::Error: return "error";
        }
        return "info";
    }

    void DeviceReports::Clear() {
        entries.clear();
        entries.shrink_to_fit();
    }

}

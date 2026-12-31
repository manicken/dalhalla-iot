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

#include "FS_Json.h"

#if defined(DALHAL_PLATFORM_ESP32) || defined(DALHAL_PLATFORM_ESP8266) || defined(DALHAL_PLATFORM_TEENSY4) || defined(DALHAL_BACKEND_PICOSDK)

#include <cstring>
#include <cstdint>
#include <LittleFS.h>
#include <DALHAL/Drivers/SD/DALHAL_SD_Card.h> // DALHAL_SD_CARD
#include <cstdio>
#include <strings.h>
#if defined(DALHAL_PLATFORM_ESP32)
#if __has_include("esp_mac.h")
#include "esp_mac.h"
#else
#include "esp_system.h" // esp_read_mac before IDF 5
#endif
#elif defined(DALHAL_PLATFORM_TEENSY4)
#include <QNEthernet.h> // Ethernet.macAddress
#elif defined(DALHAL_BACKEND_PICOSDK)
#include <PicoMac.h>    // ports/pico-sdk/PicoNet: the MAC made from the flash id
#else
#include <user_interface.h> // wifi_get_macaddr
#endif

#define FS_JSON_MAX_PATH 128

namespace FS_Json {

    // ---------------- the filesystems ----------------

    struct Mount {
        const char* name;
        FsType* (*fs)(); // nullptr when not mounted
        void (*usage)(uint64_t& total, uint64_t& used); // 64 bit: SD cards are larger than 4 GB
    };

    static void LittleFsUsage(uint64_t& total, uint64_t& used) {
#if defined(DALHAL_PLATFORM_ESP8266)
        FSInfo info;
        if (LittleFS.info(info)) { total = info.totalBytes; used = info.usedBytes; }
#else
        total = LittleFS.totalBytes();
        used = LittleFS.usedBytes();
#endif
    }

    static const Mount mounts[] = {
        { "littlefs",
          []() -> FsType* { uint64_t t = 0, u = 0; LittleFsUsage(t, u); return t > 0 ? &LittleFS : nullptr; },
          LittleFsUsage },
#if defined(DALHAL_SD_CARD)
        { "sd", Drivers::SD_Card::Fs, // found at boot (Drivers::SD_Card::Detect)
          [](uint64_t& total, uint64_t& used) { total = Drivers::SD_Card::TotalBytes(); used = Drivers::SD_Card::UsedBytes(); } },
#endif
    };

    FsType* Get(const char* name) {
        if (name == nullptr || *name == '\0') name = "littlefs";
        for (const Mount& m : mounts) {
            if (strcmp(m.name, name) == 0) return m.fs();
        }
        return nullptr;
    }

    void Mounts(std::string& out) {
        out = "[";
        for (const Mount& m : mounts) {
            if (m.fs() == nullptr) continue;
            uint64_t total = 0, used = 0;
            m.usage(total, used);
            if (out.size() > 1) out += ',';
            out += "{\"fs\":\"";
            out += m.name;
            out += "\",\"total\":";
            out += std::to_string(total);
            out += ",\"used\":";
            out += std::to_string(used);
            out += '}';
        }
        out += ']';
    }

    // ---------------- paths and listing ----------------

    bool IsValidPath(const char* path) {
        return path != nullptr && path[0] == '/' && strstr(path, "..") == nullptr && strlen(path) < FS_JSON_MAX_PATH;
    }

    static void AppendQuoted(std::string& out, const char* s) {
        out += '"';
        for (; *s; s++) {
            if (*s == '"' || *s == '\\') out += '\\';
            out += *s;
        }
        out += '"';
    }

    static void AppendEntry(std::string& out, const char* name, bool isDir, uint32_t size) {
        if (out.size() > 1) out += ',';
        out += "{\"name\":";
        if (name[0] == '/') name++; // some cores give the name with a leading /
        AppendQuoted(out, name);
        out += isDir ? ",\"dir\":true,\"size\":0}" : ",\"dir\":false,\"size\":";
        if (!isDir) {
            out += std::to_string(size);
            out += '}';
        }
    }

    bool List(FsType& fs, const char* path, std::string& out) {
        out = "[";
#if defined(DALHAL_PLATFORM_ESP8266)
        File d = fs.open(path, "r");
        const bool isDir = strcmp(path, "/") == 0 || (d && d.isDirectory());
        d.close();
        if (!isDir) return false;
        Dir dir = fs.openDir(path);
        while (dir.next()) {
            AppendEntry(out, dir.fileName().c_str(), dir.isDirectory(), (uint32_t)dir.fileSize());
        }
#else // ESP32: arduino-esp32 and the ESP-IDF port have the same File API
        File dir = fs.open(path, "r");
        if (!dir || !dir.isDirectory()) return false;
        File f = dir.openNextFile();
        while (f) {
            AppendEntry(out, f.name(), f.isDirectory(), (uint32_t)f.size());
            f = dir.openNextFile();
        }
#endif
        out += ']';
        return true;
    }

    // ---------------- the confirmation and the recursive delete ----------------

    void MacSuffix(char (&out)[7]) {
        uint8_t mac[6] = {};
#if defined(DALHAL_PLATFORM_ESP32)
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
#elif defined(DALHAL_PLATFORM_TEENSY4)
        qindesign::network::Ethernet.macAddress(mac); // from the chip fuses
#elif defined(DALHAL_BACKEND_PICOSDK)
        PicoMac::Get(mac);
#else

        wifi_get_macaddr(STATION_IF, mac);
#endif
        snprintf(out, sizeof(out), "%02X%02X%02X", mac[3], mac[4], mac[5]);
    }

    bool ConfirmOk(const char* confirm) {
        char suffix[7];
        MacSuffix(suffix);
        return confirm != nullptr && strcasecmp(confirm, suffix) == 0;
    }

    /** p: the path, changed while going down (the children are appended) and restored */
    static bool RemoveTree(FsType& fs, char (&p)[FS_JSON_MAX_PATH], uint32_t& count) {
        const size_t len = strlen(p);
        const bool isRoot = strcmp(p, "/") == 0;
#if defined(DALHAL_PLATFORM_ESP8266)
        File f = fs.open(p, "r");
        const bool isFile = f && !f.isDirectory();
        f.close();
        if (isFile) {
            if (!fs.remove(p)) return false;
            count++;
            return true;
        }
        for (;;) { // the first entry again after every delete: no listing that changes while it is read
            Dir dir = fs.openDir(p);
            if (!dir.next()) break;
            const String name = dir.fileName();
            if (len + 1 + name.length() >= sizeof(p)) return false; // too deep
            snprintf(p + len, sizeof(p) - len, "%s%s", isRoot ? "" : "/", name.c_str());
            const bool ok = RemoveTree(fs, p, count);
            p[len] = '\0';
            if (!ok) return false;
        }
#else
        File d = fs.open(p, "r");
        if (!d) return false;
        if (!d.isDirectory()) {
            d.close();
            if (!fs.remove(p)) return false;
            count++;
            return true;
        }
        for (;;) { // the first entry again after every delete: no listing that changes while it is read
            File f = d.openNextFile();
            if (!f) break;
            const char* name = f.name();
            const char* slash = strrchr(name, '/'); // a full path on some versions
            if (slash != nullptr) name = slash + 1;
            if (len + 1 + strlen(name) >= sizeof(p)) { f.close(); d.close(); return false; } // too deep
            snprintf(p + len, sizeof(p) - len, "%s%s", isRoot ? "" : "/", name);
            f.close();
            d.close();
            const bool ok = RemoveTree(fs, p, count);
            p[len] = '\0';
            if (!ok) return false;
            d = fs.open(p, "r");
            if (!d) return false;
        }
        d.close();
#endif
        if (isRoot) return true; // the root stays, only its content goes
        // ESP8266 LittleFS can drop an empty folder by itself when its last file goes: gone is fine too
        if (!fs.rmdir(p) && fs.exists(p)) return false;
        count++;
        return true;
    }

    bool RemoveRecursive(FsType& fs, const char* path, uint32_t& count) {
        count = 0;
        char p[FS_JSON_MAX_PATH];
        if (!IsValidPath(path) || strlen(path) >= sizeof(p)) return false;
        strcpy(p, path);
        return RemoveTree(fs, p, count);
    }
}

#endif

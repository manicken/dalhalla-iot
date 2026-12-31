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

#include "Info.h"

#include "System.h"
#include <DALHAL/Support/ConvertHelper.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <System/Platform/Platform.h>
#include <BUILD_INFO.h>
// date/time/env/git of the build, written by tools/gen_buildinfo.py before every PlatformIO build
#if __has_include(<BUILD_INFO_Generated.h>)
#include <BUILD_INFO_Generated.h>
#else
#define BUILD_DATE __DATE__
#define BUILD_TIME __TIME__
#define BUILD_ENV "unknown"
#define BUILD_GIT "unknown"
#define BUILD_GIT_DIRTY 0
#endif

#if defined(ESP8266)
#include <user_interface.h>
#endif
#if defined(ESP32)
#include "esp_system.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#if __has_include("esp_chip_info.h")
#include "esp_chip_info.h"
#endif
#if __has_include("esp_mac.h")
#include "esp_mac.h"
#endif
#include "esp_rom_sys.h" // esp_rom_get_cpu_ticks_per_us
#endif
#if defined(ESP32) || defined(ESP8266)
#include <cstdio>
#endif
#if defined(DALHAL_PLATFORM_TEENSY4)
#include <System/RecoveryUpdater.h>
#include "teensy_boot_layout.h" // targets/teensy-recovery/shared (include dir set by tools/pio_teensy.py)
#include <QNEthernet.h> // Ethernet.macAddress (the "mac" of system/info)
#endif
#if defined(DALHAL_BACKEND_PICOSDK)
#include <cstdio>
#include <LittleFS.h>
#include <PicoMac.h>          // the MAC from the flash unique id (ports/pico-sdk/PicoNet)
#include <PicoFlashLayout.h>  // the app / LittleFS areas
#include <hardware/clocks.h>
#endif
#include <DALHAL/Support/DALHAL_Time.h>
#include <DALHAL/Drivers/SD/DALHAL_SD_Card.h> // DALHAL_SD_CARD

namespace Info
{

    
#ifdef ESP32
    float getHeapFragmentation() {
        // Get total and largest free block in 8-bit accessible memory
        size_t freeHeap = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        size_t largestBlock = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);

        if (freeHeap == 0) return 0.0; // avoid division by zero

        // Fragmentation = 100 * (1 - (largest block / total free heap))
        return 100.0 * (1.0 - ((float)largestBlock / (float)freeHeap));
    }
#endif
    //WEBSERVER_TYPE *webserver = nullptr;

    time_t startTime = 0;

    void printESP_info(void);
    //void srv_handle_info(AsyncWebServerRequest *req);
    
    bool resetReason_is_crash();
    const char* getResetReasonStr();

    std::string GetHeapInfo() {
        std::string ret;
        
#if defined(ESP32)
        ret += "Free Heap:" + std::to_string(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        ret += "\nLargest Free Heap chunk:" + std::to_string(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
#elif defined(ESP8266)
        ret += "Free Heap:" + std::to_string(ESP.getFreeHeap());
        //ret += "\nLargest Free Heap chunk:" + std::to_string(ESP.he());
#endif

#if defined(ESP8266)
        ret += "\nFragmentation:" + std::to_string(ESP.getHeapFragmentation());
#elif defined(ESP32)
        ret += "\nFragmentation:" + std::to_string(getHeapFragmentation());
#endif
        return ret;
    }

    void PrintHeapInfo() {
#if defined(ESP32)
        std::string ret = GetHeapInfo();
        printf("\n%s\n", ret.c_str());

#elif defined(ESP8266)
        Serial.printf_P(PSTR("Heap: %u, Max block: %u\n"),
            ESP.getFreeHeap(),
            ESP.getMaxFreeBlockSize());
        Serial1.printf_P(PSTR("Heap: %u, Max block: %u\n"),
            ESP.getFreeHeap(),
            ESP.getMaxFreeBlockSize());
#endif
        //heap_caps_print_heap_info(MALLOC_CAP_INTERNAL);
    }
/*
    void setup(WEBSERVER_TYPE &srv) {
        //webserver = &srv;

        srv.on(INFO_URL, srv_handle_info);
        srv.on(INFO_URL_ESP_LAST_RESET_REASON, [](AsyncWebServerRequest *req) {
            char startText[20] = "unknown (no time)";
            if (startTime != 0) DALHAL::Time::FormatLocal((uint32_t)startTime, startText);
            std::string resetInfo = std::string("Last Reset at: ") + startText;
            resetInfo += "\nReason: " + std::string(getResetReasonStr());
            
            req->send(200, F("text/plain"), resetInfo.c_str());
        });
        srv.on(INFO_URL_ESP_FREE_HEAP, [](AsyncWebServerRequest *req) {
            std::string ret = GetHeapInfo();
            req->send(200,F("text/plain"), ret.c_str());
        });
    }
*/

    bool resetReason_is_crash(bool includeWatchdogs)
    {
#if defined(ESP8266)
        rst_info *info = system_get_rst_info();
        uint32 reason = info->reason;
        if (reason == rst_reason::REASON_EXCEPTION_RST)
            return true;
        if (includeWatchdogs) {
            switch (reason) {
                case rst_reason::REASON_WDT_RST: return true;
                case rst_reason::REASON_SOFT_WDT_RST: return true;
                default: return false;
            }
        }
#elif defined(ESP32)
        esp_reset_reason_t reason = esp_reset_reason();
        if (reason == ESP_RST_PANIC) return true;
        if (includeWatchdogs) {
            switch (reason) {
                case ESP_RST_INT_WDT: return true;
                case ESP_RST_TASK_WDT: return true;
                case ESP_RST_WDT: return true;
                default: return false;
            }
        }
#endif
        return false;
    }

    const char* getResetReasonStr()
    {
#if defined(ESP8266)
        rst_info *info = system_get_rst_info();
        uint32 reason = info->reason;
        if (reason == rst_reason::REASON_DEFAULT_RST)
            return PSTR("normal startup by power on");
        else if (reason == rst_reason::REASON_WDT_RST)
            return PSTR("hardware watch dog reset");
        else if (reason == rst_reason::REASON_EXCEPTION_RST)
            return PSTR("exception reset");
        else if (reason == rst_reason::REASON_SOFT_WDT_RST)
            return PSTR("software watch dog reset");
        else if (reason == rst_reason::REASON_SOFT_RESTART)
            return PSTR("software restart/system_restart");
        else if (reason == rst_reason::REASON_DEEP_SLEEP_AWAKE)
            return PSTR("wake up from deep-sleep");
        else if (reason == rst_reason::REASON_EXT_SYS_RST)
            return PSTR("external system reset");
        else
            return PSTR("undefined reset cause");
#elif defined(ESP32)
        esp_reset_reason_t reset_reason = esp_reset_reason();
        switch (reset_reason) {
            case ESP_RST_POWERON: return PSTR("Power-on reset");
            case ESP_RST_EXT: return PSTR("External reset");
            case ESP_RST_SW: return PSTR("Software reset");
            case ESP_RST_PANIC: return PSTR("Software reset due to panic");
            case ESP_RST_INT_WDT: return PSTR("Interrupt watchdog reset");
            case ESP_RST_TASK_WDT: return PSTR("Task watchdog reset");
            case ESP_RST_WDT: return PSTR("Other watchdog reset");
            case ESP_RST_DEEPSLEEP: return PSTR("Reset after deep sleep");
            case ESP_RST_BROWNOUT: return PSTR("Brownout reset");
            case ESP_RST_SDIO: return PSTR("SDIO reset");
            default: return PSTR("Unknown reset reason");
        }
#endif
        return PSTR("undefined reset cause"); 
    }

    uint64_t reverseBytes(uint64_t value) {
        return ((value & 0x00000000000000FF) << 56) |
            ((value & 0x000000000000FF00) << 40) |
            ((value & 0x0000000000FF0000) << 24) |
            ((value & 0x00000000FF000000) << 8)  |
            ((value & 0x000000FF00000000) >> 8)  |
            ((value & 0x0000FF0000000000) >> 24) |
            ((value & 0x00FF000000000000) >> 40) |
            ((value & 0xFF00000000000000) >> 56);
    }

#if defined(ESP32)
    static uint32_t getCpuFrequencyMhz_() { return esp_rom_get_cpu_ticks_per_us(); }
#elif defined(ESP8266)
    static uint32_t getCpuFrequencyMhz_() { return ESP.getCpuFreqMHz(); }
#endif

    /** the members that change while running, after a member that is already written */
    static void writeRuntimeMembers(DALHAL::StringBuilderStreamer& sbs) {
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("uptime_ms"), (uint32_t)millis());
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("heap"), Platform::FreeHeap());
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("max_block"), Platform::LargestFreeBlock());
        // the system clock (NTP): local time with the TZ of the NTP item
        const bool valid = DALHAL::Time::IsValid();
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("time"));
        sbs.write_json_object_begin();
        sbs.write_jsonBool(F("valid"), valid);
        if (valid) {
            char text[24];
            const uint32_t now = DALHAL::Time::Now();
            DALHAL::Time::FormatLocal(now, text);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("epoch"), now);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("local"), text);
            DALHAL::Time::FormatLocal(DALHAL::Time::BootEpoch(), text);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("boot"), text);
        }
        sbs.write_json_object_end();
    }

    void getRuntime(DALHAL::StringBuilderStreamer& sbs) {
        sbs.write_json_object_begin();
        sbs.write_jsonBool(F("runtime"), true);
        writeRuntimeMembers(sbs);
        sbs.write_json_object_end();
    }

    void getInfo(DALHAL::StringBuilderStreamer& sbs) {
        // the same on every platform, the platform specific parts come from Platform::
        sbs.write_json_object_begin();
        sbs.write_jsonString(F("mcu"), Platform::ChipName());
        sbs.write_json_value_separator(); sbs.write_jsonString(F("framework"), Platform::BackendName());
        sbs.write_json_value_separator(); sbs.write_jsonString(F("build_version"), BUILD_VER_STR);
        // which firmware runs: date/time of the build, so an update can be seen
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("build"));
        sbs.write_json_object_begin();
        sbs.write_jsonString(F("version"), BUILD_VER_STR);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("date"), BUILD_DATE);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("time"), BUILD_TIME);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("env"), BUILD_ENV);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("git"), BUILD_GIT);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("git_dirty"), BUILD_GIT_DIRTY != 0);
        sbs.write_json_object_end();
#if defined(ESP32)
        sbs.write_json_value_separator(); sbs.write_jsonString(F("sdk"), esp_get_idf_version());
        {
            esp_chip_info_t chip;
            esp_chip_info(&chip);
            // ESP-IDF 5: major * 100 + minor, 4.4 (Arduino core 2.x): the major only
            char rev[12];
#if defined(ESP_IDF_VERSION_MAJOR) && ESP_IDF_VERSION_MAJOR >= 5
            snprintf(rev, sizeof(rev), "v%u.%u", (unsigned)(chip.revision / 100), (unsigned)(chip.revision % 100));
#else
            snprintf(rev, sizeof(rev), "v%u", (unsigned)chip.revision);
#endif
            sbs.write_json_value_separator(); sbs.write_jsonString(F("chip_revision"), rev);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("cores"), (uint32_t)chip.cores);
        }
        {
            uint8_t mac[6] = {};
            esp_read_mac(mac, ESP_MAC_WIFI_STA);
            char macStr[18];
            snprintf(macStr, sizeof(macStr), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("mac"), macStr);
        }
        {
            // the partition the firmware runs from (app0/app1, or "app" with the recovery updater layout)
            const esp_partition_t* run = esp_ota_get_running_partition();
            if (run != nullptr) {
                sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("partition"));
                sbs.write_json_object_begin();
                sbs.write_jsonString(F("label"), run->label);
                sbs.write_json_value_separator(); sbs.write_jsonNumber(F("offset"), (uint32_t)run->address);
                sbs.write_json_value_separator(); sbs.write_jsonNumber(F("size"), (uint32_t)run->size);
                sbs.write_json_value_separator(); sbs.write_jsonBool(F("recovery_layout"),
                    esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr) != nullptr);
                sbs.write_json_object_end();
            }
            // the recovery updater in factory (targets/recovery): version and build date/time of its app description
            const esp_partition_t* factory = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
            esp_app_desc_t rd;
            if (factory != nullptr && esp_ota_get_partition_description(factory, &rd) == ESP_OK) {
                sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("recovery"));
                sbs.write_json_object_begin();
                sbs.write_jsonString(F("version"), rd.version);
                sbs.write_json_value_separator(); sbs.write_jsonString(F("date"), rd.date);
                sbs.write_json_value_separator(); sbs.write_jsonString(F("time"), rd.time);
                sbs.write_json_value_separator(); sbs.write_jsonString(F("idf"), rd.idf_ver);
                sbs.write_json_object_end();
            }
        }
#elif defined(DALHAL_PLATFORM_TEENSY4)
        {
            // the Ethernet MAC (chip fuses): the last 6 hex digits confirm a format / a folder delete (FS_Json::MacSuffix)
            uint8_t mac[6] = {};
            qindesign::network::Ethernet.macAddress(mac);
            char macStr[18];
            snprintf(macStr, sizeof(macStr), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("mac"), macStr);
        }
        {
            // targets/teensy-recovery: boot selector + updater + this app in its area
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("partition"));
            sbs.write_json_object_begin();
            sbs.write_jsonString(F("label"), "app");
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("offset"), (uint32_t)TB_APP_OFF);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("size"), (uint32_t)TB_APP_SIZE);
            sbs.write_json_value_separator(); sbs.write_jsonBool(F("recovery_layout"), true);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("layout"), "boot selector + recovery updater + one app");
            sbs.write_json_object_end();
            // the updater: its "<version>|<date>|<time>", or only "available" for an updater without that text
            const bool available = RecoveryUpdater::Available();
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("recovery"));
            sbs.write_json_object_begin();
            sbs.write_jsonBool(F("available"), available);
            const char* d = available ? RecoveryUpdater::Description() : nullptr;
            if (d != nullptr) {
                char part[3][24] = {};
                for (int i = 0; i < 3; i++) {
                    size_t n = 0;
                    while (*d != '\0' && *d != '|' && n < sizeof(part[i]) - 1) part[i][n++] = *d++;
                    if (*d == '|') d++;
                }
                sbs.write_json_value_separator(); sbs.write_jsonString(F("version"), part[0]);
                sbs.write_json_value_separator(); sbs.write_jsonString(F("date"), part[1]);
                sbs.write_json_value_separator(); sbs.write_jsonString(F("time"), part[2]);
            }
            sbs.write_json_object_end();
        }
#elif defined(DALHAL_BACKEND_PICOSDK)
        {
            // the W5500 MAC (made from the flash unique id): the last 6 hex digits confirm a format / a folder delete (FS_Json::MacSuffix)
            uint8_t mac[6] = {};
            PicoMac::Get(mac);
            char macStr[18];
            snprintf(macStr, sizeof(macStr), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("mac"), macStr);
        }
        {
            // ports/pico-sdk/PicoFlash: the app from the start of the flash, LittleFS at the top
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("partition"));
            sbs.write_json_object_begin();
            sbs.write_jsonString(F("label"), "app");
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("offset"), (uint32_t)0);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("size"), (uint32_t)DALHAL_PICO_APP_MAX_BYTES);
            sbs.write_json_value_separator(); sbs.write_jsonBool(F("recovery_layout"), false);
            sbs.write_json_object_end();
        }
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("cpu_mhz"), (uint32_t)(clock_get_hz(clk_sys) / 1000000u));
#elif defined(ESP8266)
        sbs.write_json_value_separator(); sbs.write_jsonString(F("sdk"), ESP.getSdkVersion());
        {
            uint8 mac[6] = {};
            wifi_get_macaddr(STATION_IF, mac);
            char macStr[18];
            snprintf(macStr, sizeof(macStr), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("mac"), macStr);
        }
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("sketch_size"), (uint32_t)ESP.getSketchSize());
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("free_sketch_space"), (uint32_t)ESP.getFreeSketchSpace());
#endif
#if defined(ESP32) || defined(ESP8266)
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("cpu_mhz"), (uint32_t)getCpuFrequencyMhz_());
#endif
        writeRuntimeMembers(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("reset_reason"), Platform::ResetReasonStr());
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("flash_size"), Platform::FlashSize());
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("flash_size_header"), Platform::FlashSizeHeader());
#if defined(DALHAL_PLATFORM_ESP32) || defined(DALHAL_PLATFORM_ESP8266) || defined(DALHAL_PLATFORM_TEENSY4) || defined(DALHAL_BACKEND_PICOSDK)
        uint32_t fsTotal = 0, fsUsed = 0;
#if defined(DALHAL_PLATFORM_ESP32) || defined(DALHAL_PLATFORM_TEENSY4) || defined(DALHAL_BACKEND_PICOSDK)

        fsTotal = (uint32_t)LittleFS.totalBytes();
        fsUsed = (uint32_t)LittleFS.usedBytes();
#else
        FSInfo fsi;
        if (LittleFS.info(fsi)) { fsTotal = (uint32_t)fsi.totalBytes; fsUsed = (uint32_t)fsi.usedBytes; }
#endif
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("littlefs"));
        sbs.write_json_object_begin();
        sbs.write_jsonBool(F("mounted"), fsTotal > 0);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("total_bytes"), fsTotal);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("used_bytes"), fsUsed);
        sbs.write_json_object_end();
#endif
#if defined(DALHAL_SD_CARD)
        {
            // the SD card (system/sd/...): kB, a card is larger than 4 GB
            const char* bus = Drivers::SD_Card::BusName();
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("sd"));
            sbs.write_json_object_begin();
            sbs.write_jsonBool(F("mounted"), bus[0] != '\0');
            sbs.write_json_value_separator(); sbs.write_jsonString(F("bus"), bus);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("total_kb"), (uint32_t)(Drivers::SD_Card::TotalBytes() / 1024));
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("used_kb"), (uint32_t)(Drivers::SD_Card::UsedBytes() / 1024));
#if defined(DALHAL_BACKEND_ESPIDF) || defined(DALHAL_PLATFORM_TEENSY4)
            sbs.write_json_value_separator(); sbs.write_jsonBool(F("can_format"), true);
#endif
            sbs.write_json_object_end();
        }
#endif
        sbs.write_json_object_end();
    }

}
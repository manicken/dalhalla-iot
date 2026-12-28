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

#include "Platform.h"

#if defined(DALHAL_PLATFORM_ESP32)
// only ESP-IDF APIs, so this works on both the Arduino core and the plain ESP-IDF backend
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <sdkconfig.h> // CONFIG_IDF_TARGET_*
#include <esp_flash.h>
#elif defined(DALHAL_PLATFORM_ESP8266)
#include <Arduino.h>
#include <stdlib.h>
#include <user_interface.h> // system_get_rst_info
#elif defined(DALHAL_PLATFORM_TEENSY4)
#include <Arduino.h>
#include <malloc.h>
#include <CrashReport.h>
#include "tb_wdog.h" // targets/teensy-recovery/shared (include dir set by tools/pio_teensy.py)
extern "C" { extern unsigned long _heap_end; extern char* __brkval; }
#elif defined(DALHAL_PLATFORM_PC)
#include <cstdlib>
#endif

namespace Platform {

#if !defined(DALHAL_PLATFORM_TEENSY4)
    void WatchdogStart(uint32_t) {}
    void WatchdogFeed() {}
#endif

    const char* BackendName() {
#if defined(DALHAL_BACKEND_ARDUINO)
        return "arduino";
#elif defined(DALHAL_BACKEND_ESPIDF)
        return "esp-idf";
#else
        return "pc";
#endif
    }

#if defined(DALHAL_PLATFORM_ESP32)

    void Restart() {
        esp_restart();
    }

    void Abort(const char* reason) {
        esp_system_abort(reason);
    }

    const char* ChipName() {
#if defined(CONFIG_IDF_TARGET_ESP32)
        return "ESP32";
#elif defined(CONFIG_IDF_TARGET_ESP32S2)
        return "ESP32-S2";
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
        return "ESP32-S3";
#elif defined(CONFIG_IDF_TARGET_ESP32C2)
        return "ESP32-C2";
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
        return "ESP32-C3";
#elif defined(CONFIG_IDF_TARGET_ESP32C5)
        return "ESP32-C5";
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
        return "ESP32-C6";
#elif defined(CONFIG_IDF_TARGET_ESP32H2)
        return "ESP32-H2";
#elif defined(CONFIG_IDF_TARGET_ESP32P4)
        return "ESP32-P4";
#else
        return "ESP32-UNKNOWN";
#endif
    }

    uint32_t FreeHeap() {
        return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }

    uint32_t LargestFreeBlock() {
        return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }

    bool ResetWasCrash(bool includeWatchdogs) {
        esp_reset_reason_t reason = esp_reset_reason();
        if (reason == ESP_RST_PANIC) return true; // also Abort() / esp_system_abort
        if (includeWatchdogs) {
            return reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT || reason == ESP_RST_WDT;
        }
        return false;
    }

    const char* ResetReasonStr() {
        switch (esp_reset_reason()) {
            case ESP_RST_POWERON:   return "power on";
            case ESP_RST_EXT:       return "external pin";
            case ESP_RST_SW:        return "software";
            case ESP_RST_PANIC:     return "panic";
            case ESP_RST_INT_WDT:   return "interrupt watchdog";
            case ESP_RST_TASK_WDT:  return "task watchdog";
            case ESP_RST_WDT:       return "other watchdog";
            case ESP_RST_DEEPSLEEP: return "deep sleep";
            case ESP_RST_BROWNOUT:  return "brownout";
            case ESP_RST_SDIO:      return "sdio";
            default:                return "unknown";
        }
    }

    uint32_t FlashSize() {
        uint32_t size = 0;
        if (esp_flash_get_physical_size(nullptr, &size) != ESP_OK) return 0;
        return size;
    }

    uint32_t FlashSizeHeader() {
        uint32_t size = 0;
        if (esp_flash_get_size(nullptr, &size) != ESP_OK) return 0;
        return size;
    }

#elif defined(DALHAL_PLATFORM_ESP8266)

    void Restart() {
        ESP.restart();
        while (true) {}
    }

    void Abort(const char* reason) {
        (void)reason;
        abort();
    }

    const char* ChipName() {
        return "ESP8266";
    }

    uint32_t FreeHeap() {
        return ESP.getFreeHeap();
    }

    uint32_t LargestFreeBlock() {
        return ESP.getMaxFreeBlockSize();
    }

    bool ResetWasCrash(bool includeWatchdogs) {
        const rst_info* info = system_get_rst_info();
        if (info->reason == REASON_EXCEPTION_RST) return true;
        if (includeWatchdogs) {
            return info->reason == REASON_WDT_RST || info->reason == REASON_SOFT_WDT_RST;
        }
        return false;
    }

    const char* ResetReasonStr() {
        switch (system_get_rst_info()->reason) {
            case REASON_DEFAULT_RST:      return "power on";
            case REASON_WDT_RST:          return "hardware watchdog";
            case REASON_EXCEPTION_RST:    return "exception";
            case REASON_SOFT_WDT_RST:     return "software watchdog";
            case REASON_SOFT_RESTART:     return "software";
            case REASON_DEEP_SLEEP_AWAKE: return "deep sleep";
            case REASON_EXT_SYS_RST:      return "external pin";
            default:                      return "unknown";
        }
    }

    uint32_t FlashSize() {
        return ESP.getFlashChipRealSize();
    }

    uint32_t FlashSizeHeader() {
        return ESP.getFlashChipSize();
    }

#elif defined(DALHAL_PLATFORM_TEENSY4)

    void Restart() {
        Serial.flush();
        SCB_AIRCR = 0x05FA0004; // SYSRESETREQ
        while (true) {}
    }

    void WatchdogStart(uint32_t seconds) { tb_wdog_start(seconds); }
    void WatchdogFeed() { tb_wdog_feed(); }

    void Abort(const char* reason) {
        Serial.println(reason);
        Serial.flush();
        __builtin_trap(); // a fault: the core saves a CrashReport and reboots, ResetWasCrash() sees it
    }

    const char* ChipName() {
#if defined(ARDUINO_TEENSY41)
        return "TEENSY41";
#elif defined(ARDUINO_TEENSY_MICROMOD)
        return "TEENSY-MM";
#else
        return "TEENSY40";
#endif
    }

    /** the reset status register, read once (its bits are sticky, cleared here so the next reset is its own) */
    static uint32_t ResetStatus() {
        static bool read = false;
        static uint32_t srsr = 0;
        if (!read) {
            read = true;
            srsr = SRC_SRSR;
            SRC_SRSR = srsr; // write 1 to clear
        }
        return srsr;
    }

    uint32_t FreeHeap() {
        // malloc uses RAM2 (OCRAM): the free blocks + what is left above the heap top
        struct mallinfo mi = mallinfo();
        return (uint32_t)mi.fordblks + (uint32_t)((char*)&_heap_end - __brkval);
    }

    uint32_t LargestFreeBlock() {
        return (uint32_t)((char*)&_heap_end - __brkval); // at least this much in one piece
    }

    /** true when the last reset came from a fault, evaluated once: the CrashReport (RAM) and SRC_GPR5 survive a
        software restart, so they are consumed here (printed to Serial, which clears them). Else a /reset out of
        failsafe mode would look like a new crash and start failsafe mode again */
    static bool FaultReset() {
        static int8_t fault = -1;
        if (fault < 0) {
            const uint32_t srsr = ResetStatus(); // before the CrashReport print clears SRC_SRSR
            const bool report = CrashReport;      // a fault (the core keeps the info in RAM over the reboot)
            fault = (report || ((srsr & SRC_SRSR_LOCKUP_SYSRESETREQ) && SRC_GPR5 == 0x0BAD00F1)) ? 1 : 0; // auto reboot after a fault
            if (report) Serial.print(CrashReport); // prints and clears (also SRC_GPR5)
            else if (fault) SRC_GPR5 = 0;
        }
        return fault == 1;
    }

    bool ResetWasCrash(bool includeWatchdogs) {
        if (FaultReset()) return true;
        const uint32_t srsr = ResetStatus();
        if (includeWatchdogs && (srsr & (SRC_SRSR_WDOG_RST_B | SRC_SRSR_WDOG3_RST_B))) return true;
        return false;
    }

    const char* ResetReasonStr() {
        const uint32_t srsr = ResetStatus();
        if (srsr & (SRC_SRSR_WDOG_RST_B | SRC_SRSR_WDOG3_RST_B)) return "watchdog";
        if (srsr & SRC_SRSR_TEMPSENSE_RST_B) return "temperature";
        if (FaultReset()) return "panic";
        if (srsr & SRC_SRSR_LOCKUP_SYSRESETREQ) return "software";
        if (srsr & SRC_SRSR_JTAG_SW_RST) return "debugger";
        if (srsr & SRC_SRSR_IPP_RESET_B) return "power on";
        return "unknown";
    }

    uint32_t FlashSize() {
#if defined(ARDUINO_TEENSY41)
        return 8u * 1024u * 1024u;
#elif defined(ARDUINO_TEENSY_MICROMOD)
        return 16u * 1024u * 1024u;
#else
        return 2u * 1024u * 1024u;
#endif
    }

    uint32_t FlashSizeHeader() {
        return FlashSize();
    }

#elif defined(DALHAL_PLATFORM_PC)

    void Restart() {
        std::exit(0);
    }

    void Abort(const char* reason) {
        (void)reason;
        std::abort();
    }

    const char* ChipName() {
        return "PC";
    }

    uint32_t FreeHeap() {
        return 0; // not meaningful on PC
    }

    uint32_t LargestFreeBlock() {
        return 0;
    }

    bool ResetWasCrash(bool includeWatchdogs) {
        (void)includeWatchdogs;
        return false;
    }

    const char* ResetReasonStr() {
        return "n/a";
    }

    uint32_t FlashSize() {
        return 0;
    }

    uint32_t FlashSizeHeader() {
        return 0;
    }

#endif

}

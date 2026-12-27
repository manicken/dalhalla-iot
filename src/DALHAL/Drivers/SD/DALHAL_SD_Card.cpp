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

// the backend independent part of the SD card: the probe order and the pin locking (DALHAL_SD_Card.h)

#include "DALHAL_SD_Card.h"

#if defined(DALHAL_SD_CARD)

#include <Arduino.h> // delay, Serial
#include <cstdio>
#include <cstring>
#include <strings.h> // strcasecmp
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#if defined(DALHAL_PLATFORM_ESP32)
#include <sdkconfig.h> // CONFIG_IDF_TARGET_*
#include <driver/gpio.h>
#include <soc/soc_caps.h>
#if SOC_SDMMC_HOST_SUPPORTED && CONFIG_IDF_TARGET_ESP32
#define SD_SDMMC_ESP32
#endif
#elif defined(ARDUINO_TEENSY41)
#define SD_SDMMC_TEENSY // the built-in slot
#endif

#if !defined(DALHAL_SD_SDMMC_MAX_WIDTH)
#define DALHAL_SD_SDMMC_MAX_WIDTH 4
#endif
#if !defined(DALHAL_SD_SPI_KHZ)
#define DALHAL_SD_SPI_KHZ 20000
#endif
#if defined(DALHAL_PLATFORM_TEENSY4)
#define DALHAL_SD_SPI_DEFAULT_SCK  13 // SPI
#define DALHAL_SD_SPI_DEFAULT_MISO 12
#define DALHAL_SD_SPI_DEFAULT_MOSI 11
#elif CONFIG_IDF_TARGET_ESP32
#define DALHAL_SD_SPI_DEFAULT_SCK  18 // VSPI
#define DALHAL_SD_SPI_DEFAULT_MISO 19
#define DALHAL_SD_SPI_DEFAULT_MOSI 23
#else
#define DALHAL_SD_SPI_DEFAULT_SCK  6  // FSPI of the ESP32-C3/C6
#define DALHAL_SD_SPI_DEFAULT_MISO 2
#define DALHAL_SD_SPI_DEFAULT_MOSI 7
#endif
#if !defined(DALHAL_SD_SPI_SCK)
#define DALHAL_SD_SPI_SCK DALHAL_SD_SPI_DEFAULT_SCK
#endif
#if !defined(DALHAL_SD_SPI_MISO)
#define DALHAL_SD_SPI_MISO DALHAL_SD_SPI_DEFAULT_MISO
#endif
#if !defined(DALHAL_SD_SPI_MOSI)
#define DALHAL_SD_SPI_MOSI DALHAL_SD_SPI_DEFAULT_MOSI
#endif

namespace Drivers {
    namespace SD_Card {

        static const char OWNER[] = "SD card";
        static const char* busName = "";
        static Config lastConfig;          // of the last Begin, used by Mount
        static bool haveConfig = false;
        // the pins this driver locked (a Mount after Unmount finds them locked by itself, not by another item)
#if defined(SD_SDMMC_ESP32)
        static uint8_t lockedWidth = 0;    // SDMMC: 0 none, 1 (CLK, CMD, D0), 4 (+ D1..D3)
#endif
        static bool spiLocked = false;
        static const char* lastTriedBus = ""; // the bus of the last mount attempt (a card without a filesystem is there)

        static void LockPins(const int* pins, int count) {
            for (int i = 0; i < count; i++) {
                if (pins[i] >= 0) DALHAL::GPIO_manager::ReserveSystemPin((uint8_t)pins[i], OWNER);
            }
        }

        Config DefaultConfig() {
            Config c;
#if defined(DALHAL_SD_DISABLE)
            c.mode = Config::Mode::Off;
#endif
            c.maxWidth = DALHAL_SD_SDMMC_MAX_WIDTH;
#if defined(DALHAL_SD_SDMMC_PULLUP_PIN)
            c.pullupPin = DALHAL_SD_SDMMC_PULLUP_PIN;
#endif
            c.sck = DALHAL_SD_SPI_SCK;
            c.miso = DALHAL_SD_SPI_MISO;
            c.mosi = DALHAL_SD_SPI_MOSI;
#if defined(DALHAL_SD_SPI_CS)
            c.cs = DALHAL_SD_SPI_CS;
#endif
            c.khz = DALHAL_SD_SPI_KHZ;
            return c;
        }

#if defined(SD_SDMMC_ESP32)
        static constexpr int SDMMC_CLK = 14;
        static constexpr int SDMMC_CMD = 15;
        static constexpr int SDMMC_D0 = 2;

        /** true when the pin has an external pull-up, nothing is driven: discharged with the internal pull-down,
            then read floating, a pull-up of any size has charged it again by then (the internal pull-down alone,
            ~45 k, can win against a weak external pull-up) */
        static bool HasPullUp(int pin) {
            gpio_reset_pin((gpio_num_t)pin);
            gpio_set_direction((gpio_num_t)pin, GPIO_MODE_INPUT);
            gpio_set_pull_mode((gpio_num_t)pin, GPIO_PULLDOWN_ONLY);
            delay(2);
            gpio_set_pull_mode((gpio_num_t)pin, GPIO_FLOATING);
            delay(2);
            return gpio_get_level((gpio_num_t)pin) == 1;
        }

        static void PullupPinOn(const Config& c) {
            if (c.pullupPin < 0) return;
            gpio_reset_pin((gpio_num_t)c.pullupPin);
            gpio_set_direction((gpio_num_t)c.pullupPin, GPIO_MODE_OUTPUT);
            gpio_set_level((gpio_num_t)c.pullupPin, 1);
            delay(10);
        }

        static void PullupPinOff(const Config& c) {
            if (c.pullupPin >= 0) gpio_set_direction((gpio_num_t)c.pullupPin, GPIO_MODE_INPUT); // tri-state as the other free pins
        }

        /** true when an SD slot is wired: an SD bus has pull-ups on CMD and the data lines. Both D0 and CMD are
            checked, a single pulled up pin is often something else (e.g. a DHT sensor on GPIO2), and the mount
            attempt would drive CLK/CMD (GPIO14/15) */
        static bool SdmmcSlotPresent() {
            return HasPullUp(SDMMC_D0) && HasPullUp(SDMMC_CMD);
        }

        static bool BeginSdmmc(const Config& c, bool probe) {
            // /sys/cfg.json gave these pins to something else: no probe, nothing is driven (pins this driver locked
            // at an earlier mount are its own)
            if (lockedWidth == 0 && (!DALHAL::GPIO_manager::IsPinFree(SDMMC_CLK) || !DALHAL::GPIO_manager::IsPinFree(SDMMC_CMD) ||
                !DALHAL::GPIO_manager::IsPinFree(SDMMC_D0))) {
                if (probe) Serial.println(F("SD: SDMMC pins are in use by the system config, no autodetect"));
                else Serial.println(F("SD: ERROR: SDMMC pins (CLK 14, CMD 15, D0 2) are in use by the system config"));
                return false;
            }
            // D1..D3 in use (e.g. a W5500 IRQ on GPIO4): only 1-bit
            const bool fourBitFree = lockedWidth == 4 || (DALHAL::GPIO_manager::IsPinFree(4) && DALHAL::GPIO_manager::IsPinFree(12) &&
                                     DALHAL::GPIO_manager::IsPinFree(13));
            if (probe) {
                PullupPinOn(c);
                if (!SdmmcSlotPresent()) {
                    Serial.println(F("SD: no SDMMC slot (no pull-ups on D0 and CMD)"));
                    PullupPinOff(c);
                    return false;
                }
            } else {
                PullupPinOn(c);
            }
            uint8_t width = 0;
            if (c.maxWidth >= 4 && fourBitFree && Backend::MountSdmmc(4)) width = 4;
            else if (Backend::MountSdmmc(1)) width = 1;
            if (width == 0) {
                Serial.println(F("SD: SDMMC slot, but no card could be mounted"));
                PullupPinOff(c);
                return false;
            }
            const int pins1[] = { SDMMC_CLK, SDMMC_CMD, SDMMC_D0, c.pullupPin };
            const int pins4[] = { 4, 12, 13 }; // D1, D2, D3
            if (lockedWidth == 0) LockPins(pins1, 4);
            if (width == 4 && lockedWidth != 4) LockPins(pins4, 3);
            if (width > lockedWidth) lockedWidth = width;
            busName = (width == 4) ? "sdmmc 4-bit" : "sdmmc 1-bit";
            return true;
        }
#elif defined(SD_SDMMC_TEENSY)
        /** the built-in slot of the Teensy 4.1: its own pins (not GPIOs of the board), nothing to probe or lock */
        static bool BeginSdmmc(const Config& c, bool probe) {
            (void)c;
            lastTriedBus = "sdio 4-bit";
            if (!Backend::MountSdmmc(4)) {
                if (Backend::CardAnswers()) Serial.println(F("SD: ERROR: the card in the built-in slot has no usable filesystem (system/sd/format)"));
                else Serial.println(probe ? F("SD: no card in the built-in slot") : F("SD: ERROR: no card in the built-in slot"));
                return false;
            }
            busName = "sdio 4-bit";
            return true;
        }
#endif

        static bool BeginSpi(const Config& c) {
            if (c.cs < 0) return false;
            lastTriedBus = "spi";
            if (!Backend::MountSpi(c.spiBus, c.sck, c.miso, c.mosi, c.cs, c.khz)) {
                if (Backend::CardAnswers()) Serial.println(F("SD: ERROR: the card on the SPI bus has no usable filesystem (system/sd/format)"));
                else Serial.println(F("SD: no card found on the SPI bus"));
                return false;
            }
            const int pins[] = { c.sck, c.miso, c.mosi, c.cs };
            if (!spiLocked) LockPins(pins, 4);
            spiLocked = true;
            busName = "spi";
            return true;
        }

        bool Begin(const Config& c) {
            if (busName[0]) return true; // one card
            lastConfig = c;
            haveConfig = true;
            bool found = false;
            switch (c.mode) {
                case Config::Mode::Off: return false;
                case Config::Mode::Auto:
#if defined(SD_SDMMC_ESP32) || defined(SD_SDMMC_TEENSY)
                    found = BeginSdmmc(c, true);
#endif
                    if (!found) found = BeginSpi(c);
                    break;
                case Config::Mode::Sdmmc:
#if defined(SD_SDMMC_ESP32) || defined(SD_SDMMC_TEENSY)
                    found = BeginSdmmc(c, false);
#else
                    Serial.println(F("SD: this board has no SDMMC host / SD slot, use SPI"));
#endif
                    break;
                case Config::Mode::Spi:
                    found = BeginSpi(c);
                    break;
            }
            if (found) {
                Serial.print(F("SD: card mounted at /sd (")); Serial.print(busName); Serial.println(')');
                Backend::PrintInfo();
            }
            return found;
        }

        bool Detect() {
            return Begin(DefaultConfig());
        }

        FS_Json::FsType* Fs() { return busName[0] ? Backend::Fs() : nullptr; }
        uint64_t TotalBytes() { return busName[0] ? Backend::TotalBytes() : 0; }
        uint64_t UsedBytes() { return busName[0] ? Backend::UsedBytes() : 0; }
        const char* BusName() { return busName; }

        bool Mount() {
            if (busName[0]) return true;
            const Config c = haveConfig ? lastConfig : DefaultConfig();
            return Begin(c.mode == Config::Mode::Off ? DefaultConfig() : c);
        }

        void Unmount() {
            if (!busName[0]) return;
            Backend::Unmount();
            busName = "";
            Serial.println(F("SD: card unmounted"));
        }

        bool CardId(char (&out)[16]) {
            uint8_t mid = 0;
            uint32_t serial = 0;
            if (!Backend::ReadCid(mid, serial)) { out[0] = '\0'; return false; }
            snprintf(out, sizeof(out), "%02X-%08lX", (unsigned)mid, (unsigned long)serial);
            return true;
        }

        const char* Format(const char* id) {
            char current[16];
            if (!CardId(current)) return "no card answers (mount it first)";
            if (id == nullptr || strcasecmp(id, current) != 0) return "the id is not the id of this card (ask for it again: system/sd/info)";
            const bool wasMounted = busName[0] != '\0';
            Serial.print(F("SD: formatting the card ")); Serial.println(current);
            if (!Backend::Format()) return "the format failed (see the log)";
            if (!wasMounted) {
                // the backend mounted the new filesystem itself (Teensy), else a normal mount
                if (Backend::Fs() != nullptr) {
                    busName = lastTriedBus;
                    if (strcmp(busName, "spi") == 0 && !spiLocked) {
                        const int pins[] = { lastConfig.sck, lastConfig.miso, lastConfig.mosi, lastConfig.cs };
                        LockPins(pins, 4);
                        spiLocked = true;
                    }
                } else if (!Mount()) {
                    return "formatted, but it could not be mounted";
                }
            }
            Serial.println(F("SD: formatted"));
            Backend::PrintInfo();
            return nullptr;
        }
    }
}

#endif

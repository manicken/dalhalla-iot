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

// SD card on the Teensy 4 (DALHAL_SD_Card.h): the SD library of Teensyduino (SdFat), the built-in slot of the 4.1
// (SDIO) or a card on a SPI bus (Drivers::SPI_Bus, shared with e.g. a W5500); mounted as a DalhalFS
// (ports/teensy/LittleFS), the "sd" filesystem of FS_Json

#include "DALHAL_SD_Card.h"

#if defined(DALHAL_PLATFORM_TEENSY4)

#include <Arduino.h>
#include <SD.h>
#include <LittleFS.h> // ports/teensy/LittleFS: DalhalFS
#include <DALHAL/Drivers/SPI/DALHAL_SPI_Bus.h>
#include <System/Platform/Platform.h>

namespace Drivers {
    namespace SD_Card {
        namespace Backend {

            static DalhalFS sdFs;
            static int spiBusOpen = -1; // the SPI bus this card holds open (also a card without a filesystem: Format)
            // a card answered at the last begin and was not unmounted since: SdFs::end() keeps the card object
            // (CID, error code 0), so the object alone does not tell it
            static bool cardReady = false;
            // the used bytes: SdFat counts the free clusters by reading the whole FAT (seconds on a large card),
            // so the value is kept for a while
            static uint64_t usedCache = 0;
            static uint32_t usedAtMs = 0;
            static bool usedValid = false;

            /** a card answered at the last begin (it may still have no usable filesystem) and was not unmounted */
            bool CardAnswers() {
                SdCard* c = SD.sdfs.card();
                return cardReady && c != nullptr && c->errorCode() == 0;
            }
            /** after a begin: does the card answer (also without a filesystem); logs the SdFat error of a card
                that does not (the code says which command failed, SdFat SdCardInfo.h: 0x01 CMD0, 0x17 ACMD41 ...) */
            static void NoteBegin() {
                SdCard* c = SD.sdfs.card();
                cardReady = c != nullptr && c->errorCode() == 0;
                if (c != nullptr && c->errorCode() != 0) {
                    Serial.printf("SD: SdFat error 0x%02X, data 0x%lX\r\n", (unsigned)c->errorCode(), (unsigned long)c->errorData());
                }
            }

            bool MountSdmmc(uint8_t width) {
                (void)width; // always 4-bit
#if defined(ARDUINO_TEENSY41) && defined(BUILTIN_SDCARD)
                const bool ok = SD.begin(BUILTIN_SDCARD);
                NoteBegin();
                if (!ok) return false;
                sdFs.attach(&SD);
                return true;
#else
                return false;
#endif
            }

            bool MountSpi(uint8_t spiBus, int sck, int miso, int mosi, int cs, uint32_t khz) {
                // shared when the SPI item opened it with these pins already
                if (spiBusOpen < 0) {
                    if (Drivers::SPI_Bus::Open(spiBus, sck, miso, mosi) < 0) return false;
                    spiBusOpen = spiBus;
                }
                FsDateTime::setCallback(SDClass::dateTime); // file times from the clock (SD.begin does it for its own buses)
                SPIClass* port = Drivers::SPI_Bus::Port(spiBus);
                const bool ok = port != nullptr && SD.sdfs.begin(SdSpiConfig((SdCsPin_t)cs, SHARED_SPI, khz * 1000UL, port));
                NoteBegin();
                if (ok) {
                    sdFs.attach(&SD);
                    return true;
                }
                // a card that answers but has no filesystem keeps the bus (Format); no card gives it back
                if (!CardAnswers()) {
                    Drivers::SPI_Bus::Close(spiBus); // the bus stays open for the SPI item
                    spiBusOpen = -1;
                }
                return false;
            }

            FS_Json::FsType* Fs() { return sdFs.mounted() ? &sdFs : nullptr; }

            uint64_t TotalBytes() {
                if (!sdFs.mounted()) return 0;
                return (uint64_t)SD.sdfs.clusterCount() * (uint64_t)SD.sdfs.bytesPerCluster();
            }

            uint64_t UsedBytes() {
                if (!sdFs.mounted()) return 0;
                if (!usedValid || millis() - usedAtMs > 60000UL) {
                    const uint32_t freeClusters = SD.sdfs.freeClusterCount();
                    usedCache = (uint64_t)(SD.sdfs.clusterCount() - freeClusters) * (uint64_t)SD.sdfs.bytesPerCluster();
                    usedAtMs = millis();
                    usedValid = true;
                }
                return usedCache;
            }

            void Unmount() {
                SD.sdfs.end();
                cardReady = false; // no CID, no format until the next mount
                sdFs.attach(nullptr);
                usedValid = false;
                if (spiBusOpen >= 0) {
                    Drivers::SPI_Bus::Close((uint8_t)spiBusOpen);
                    spiBusOpen = -1;
                }
            }

            bool ReadCid(uint8_t& manufacturer, uint32_t& serial) {
                if (!CardAnswers()) return false;
                cid_t cid;
                if (!SD.sdfs.card()->readCID(&cid)) return false;
                manufacturer = cid.mid;
                serial = __builtin_bswap32(cid.psn); // big endian in the register
                return true;
            }

            /** the formatter output to Serial, every write also feeds the watchdog (the FAT writing prints
                progress dots, a big card takes longer than the watchdog timeout) */
            class FeedingPrint : public Print {
            public:
                size_t write(uint8_t c) override { Platform::WatchdogFeed(); return Serial.write(c); }
                size_t write(const uint8_t* buf, size_t len) override { Platform::WatchdogFeed(); return Serial.write(buf, len); }
            };

            bool Format() {
                if (!CardAnswers()) return false;
                // FAT32 (FAT16 for small cards), exFAT above 32 GB; restarts the volume afterwards
                FeedingPrint out;
                if (!SD.format(0, 0, out)) return false;
                usedValid = false;
                if (SD.sdfs.fatType() != 0) sdFs.attach(&SD); // the volume SD.format restarted: mounted
                return true;
            }

            void PrintInfo() {
                Serial.print(F("SD: size ")); Serial.print((uint32_t)(TotalBytes() / (1024 * 1024))); Serial.print(F(" MB, used "));
                Serial.print((uint32_t)(UsedBytes() / (1024 * 1024))); Serial.println(F(" MB"));
            }
        }
    }
}

#endif

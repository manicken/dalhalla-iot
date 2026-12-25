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

#include "ArduinoOTA.h"
#include <string.h>
#include <new>
#include <ESPAsyncWebServer.h>  // ports/teensy
#include <Ticker.h>             // ports/teensy
#include <LittleFS.h>           // DALHAL_TEENSY_FS_BYTES
#include <System/HttpServer.h>
#include <lwip/stats.h>       // LWIP_STATS=1 (platformio.ini): what TCP did during the upload

ArduinoOTAClass ArduinoOTA;

// in every DALHAL Teensy firmware: an upload must contain it (a sketch without DALHAL OTA would be a dead end)
extern "C" __attribute__((used)) const char DALHAL_OTA_ID[] = "DALHAL-OTA-T4";

extern "C" {
    extern unsigned long _flashimagelen;
    void eepromemu_flash_write(void* addr, const void* data, uint32_t len);
    void eepromemu_flash_erase_sector(void* addr);
    void eepromemu_flash_erase_64K_block(void* addr);
}

namespace {

    constexpr uint32_t FLASH_BASE = 0x60000000u;
    constexpr uint32_t SECTOR = 4096u;
    constexpr uint32_t PAGE = 256u;
#if defined(ARDUINO_TEENSY41)
    constexpr uint32_t FLASH_USABLE = 0x7C0000u;   // the EEPROM emulation is above (as the LittleFS library)
#elif defined(ARDUINO_TEENSY_MICROMOD)
    constexpr uint32_t FLASH_USABLE = 0xFC0000u;
#else
    constexpr uint32_t FLASH_USABLE = 0x1F0000u;
#endif
    constexpr uint32_t FS_START = FLASH_USABLE - DALHAL_TEENSY_FS_BYTES;  // offset of LittleFS_Program

    struct Upload {
        bool active = false;
        bool failed = false;
        bool done = false;          // the end record came and the image is checked
        const char* error = nullptr;
        uint32_t bufStart = 0;      // offset of the buffer (above the running firmware)
        uint32_t maxSize = 0;       // the largest image that fits
        uint32_t extAddr = 0;       // type 02/04 base
        uint32_t imageLen = 0;      // highest offset written + 1
        char line[528];             // ':' + 2*(5+255) hex digits, no CR/LF
        uint32_t lineLen = 0;
        uint32_t pageOff = 0xFFFFFFFFu;  // offset (in the image) of the page in pageBuf
        uint8_t pageBuf[PAGE];
        uint8_t erased[FLASH_USABLE / SECTOR / 8];  // sectors of the buffer erased in this upload
#if LWIP_STATS
        uint32_t tcpRecv0 = 0, tcpDrop0 = 0, tcpXmit0 = 0, linkDrop0 = 0, linkMemErr0 = 0;
#endif
        uint32_t startMs = 0;       // the first body part
        uint32_t flashUs = 0;       // time in erase + write
    };
    Upload* up = nullptr;            // allocated by the first upload
    uint32_t moveAt = 0;             // millis() when the copy starts (after the answer was sent), 0 = none

    void fail(const char* why) {
        if (up->failed) return;
        up->failed = true;
        up->error = why;
        Serial.print(F("[OTA] failed: "));
        Serial.println(why);
        if (ArduinoOTA._error) ArduinoOTA._error(OTA_RECEIVE_ERROR);
    }

    int hex2(const char* p) {
        auto v = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        const int h = v(p[0]), l = v(p[1]);
        return (h < 0 || l < 0) ? -1 : h * 16 + l;
    }

    /** writes pageBuf to the buffer area, the sectors are erased the first time they are touched */
    void flushPage() {
        if (up->pageOff == 0xFFFFFFFFu) return;
        const uint32_t t0 = micros();
        const uint32_t flashOff = up->bufStart + up->pageOff;
        const uint32_t sector = flashOff / SECTOR;
        if (!(up->erased[sector >> 3] & (1u << (sector & 7)))) {
            const uint32_t block = flashOff & ~0xFFFFu;
            if (block >= up->bufStart && block + 0x10000u <= FS_START) {
                // the whole 64 KB block is in the buffer: one block erase (~150 ms) instead of 16 sector erases
                eepromemu_flash_erase_64K_block((void*)(FLASH_BASE + block));
                for (uint32_t s = block / SECTOR; s < (block + 0x10000u) / SECTOR; s++) up->erased[s >> 3] |= (uint8_t)(1u << (s & 7));
            } else {
                eepromemu_flash_erase_sector((void*)(FLASH_BASE + sector * SECTOR));
                up->erased[sector >> 3] |= (uint8_t)(1u << (sector & 7));
            }
        }
        eepromemu_flash_write((void*)(FLASH_BASE + flashOff), up->pageBuf, PAGE);  // 0xFF bytes change nothing
        up->pageOff = 0xFFFFFFFFu;
        up->flashUs += micros() - t0;
    }

    void putByte(uint32_t off, uint8_t b) {
        const uint32_t pageOff = off & ~(PAGE - 1);
        if (pageOff != up->pageOff) {
            flushPage();
            up->pageOff = pageOff;
            memset(up->pageBuf, 0xFF, PAGE);
        }
        up->pageBuf[off - pageOff] = b;
        if (off + 1 > up->imageLen) up->imageLen = off + 1;
    }

    bool contains(const uint8_t* hay, uint32_t len, const char* needle) {
        const uint32_t n = strlen(needle);
        for (uint32_t i = 0; i + n <= len; i++) {
            if (hay[i] == (uint8_t)needle[0] && memcmp(hay + i, needle, n) == 0) return true;
        }
        return false;
    }

    void checkImage() {
        const uint8_t* img = (const uint8_t*)(FLASH_BASE + up->bufStart);
        if (up->imageLen < 0x2000) { fail("image too small"); return; }
        if (memcmp(img, "FCFB", 4) != 0) { fail("no FlexSPI config block (not a Teensy 4 image)"); return; }
        if (img[0x1000] != 0xD1) { fail("no IVT at 0x1000 (not a Teensy 4 image)"); return; }
        if (!contains(img, up->imageLen, DALHAL_OTA_ID)) { fail("not a DALHAL firmware (no DALHAL-OTA-T4)"); return; }
        up->done = true;
    }

    /** one HEX record (without the ':' and the line end) */
    void record() {
        const char* l = up->line;
        const uint32_t n = up->lineLen;
        if (n < 10 || (n & 1)) { fail("bad HEX line"); return; }
        uint8_t bytes[5 + 255];
        const uint32_t count = n / 2;
        uint8_t sum = 0;
        for (uint32_t i = 0; i < count; i++) {
            const int v = hex2(l + i * 2);
            if (v < 0) { fail("bad HEX digit"); return; }
            bytes[i] = (uint8_t)v;
            sum += (uint8_t)v;
        }
        if (sum != 0) { fail("HEX checksum"); return; }
        const uint32_t len = bytes[0];
        if (count != len + 5) { fail("bad HEX length"); return; }
        const uint32_t addr16 = ((uint32_t)bytes[1] << 8) | bytes[2];
        const uint8_t* data = bytes + 4;
        switch (bytes[3]) {
            case 0x00: { // data
                const uint32_t addr = up->extAddr + addr16;
                if (addr < FLASH_BASE || addr + len > FLASH_BASE + up->maxSize) { fail("address outside the free flash"); return; }
                for (uint32_t i = 0; i < len; i++) putByte(addr - FLASH_BASE + i, data[i]);
                break;
            }
            case 0x01: // end of file
                flushPage();
                checkImage();
                break;
            case 0x02: // extended segment address
                if (len != 2) { fail("bad HEX record"); return; }
                up->extAddr = (((uint32_t)data[0] << 8) | data[1]) << 4;
                break;
            case 0x04: // extended linear address
                if (len != 2) { fail("bad HEX record"); return; }
                up->extAddr = (((uint32_t)data[0] << 8) | data[1]) << 16;
                break;
            case 0x03: // start segment / linear address: not needed
            case 0x05:
                break;
            default:
                fail("unknown HEX record");
                break;
        }
    }

    void startUpload(uint32_t total) {
        if (up == nullptr) up = new (std::nothrow) Upload();
        if (up == nullptr) return;
        memset(up->erased, 0, sizeof(up->erased));
        up->active = true;
        up->failed = up->done = false;
        up->error = nullptr;
        up->extAddr = 0;
        up->imageLen = 0;
        up->lineLen = 0;
        up->pageOff = 0xFFFFFFFFu;
        up->startMs = millis();
        up->flashUs = 0;
#if LWIP_STATS
        up->tcpRecv0 = lwip_stats.tcp.recv;
        up->tcpDrop0 = lwip_stats.tcp.drop;
        up->tcpXmit0 = lwip_stats.tcp.xmit;
        up->linkDrop0 = lwip_stats.link.drop;
        up->linkMemErr0 = lwip_stats.link.memerr;
#endif
        const uint32_t fwEnd = (uint32_t)&_flashimagelen;
        up->bufStart = (fwEnd + SECTOR - 1) & ~(SECTOR - 1);
        up->maxSize = FS_START > up->bufStart ? FS_START - up->bufStart : 0;
        Serial.printf("[OTA] start: %u bytes HEX, buffer at 0x%08X, at most %u bytes firmware\r\n",
                      (unsigned)total, (unsigned)(FLASH_BASE + up->bufStart), (unsigned)up->maxSize);
        if (up->maxSize < 0x2000) fail("no free flash for the buffer");
        if (ArduinoOTA._start) ArduinoOTA._start();
    }

    void onBody(AsyncWebServerRequest*, uint8_t* data, size_t len, size_t index, size_t total) {
        if (index == 0) startUpload(total);
        if (up == nullptr || !up->active || up->failed) return;
        for (size_t i = 0; i < len && !up->failed; i++) {
            const char c = (char)data[i];
            if (c == ':') { up->lineLen = 0; continue; }
            if (c == '\r' || c == '\n') {
                if (up->lineLen > 0) {
                    if (up->done) { fail("data after the HEX end record"); break; }
                    record();
                }
                up->lineLen = 0;
                continue;
            }
            if (up->lineLen >= sizeof(up->line)) { fail("HEX line too long"); break; }
            up->line[up->lineLen++] = c;
        }
        if (ArduinoOTA._progress && total > 0) ArduinoOTA._progress((unsigned)(index + len), (unsigned)total);
    }

    void onRequest(AsyncWebServerRequest* req) {
        if (up == nullptr || !up->active) { req->send(400, "text/plain", "POST the firmware.hex as the body"); return; }
        up->active = false;
        if (!up->failed && !up->done && up->lineLen > 0) record(); // a last line without a line end
        if (!up->failed && !up->done) fail("no HEX end record (upload cut off?)");
        if (up->failed) {
            req->send(400, "text/plain", String("OTA failed: ") + up->error);
            return;
        }
        char text[300];
        const uint32_t ms = millis() - up->startMs;
        snprintf(text, sizeof(text), "OK %u bytes firmware, received in %u.%u s (flash erase+write %u.%u s), restarting with the new firmware\n",
                 (unsigned)up->imageLen, (unsigned)(ms / 1000), (unsigned)(ms % 1000 / 100),
                 (unsigned)(up->flashUs / 1000000), (unsigned)(up->flashUs % 1000000 / 100000));
#if LWIP_STATS
        char stats[120];
        snprintf(stats, sizeof(stats), "tcp segments in %u, dropped %u, out %u; link dropped %u, no memory %u\n",
                 (unsigned)(lwip_stats.tcp.recv - up->tcpRecv0), (unsigned)(lwip_stats.tcp.drop - up->tcpDrop0),
                 (unsigned)(lwip_stats.tcp.xmit - up->tcpXmit0), (unsigned)(lwip_stats.link.drop - up->linkDrop0),
                 (unsigned)(lwip_stats.link.memerr - up->linkMemErr0));
        strncat(text, stats, sizeof(text) - strlen(text) - 1);
#endif
        Serial.print(F("[OTA] "));
        Serial.print(text);
        req->send(200, "text/plain", text);
        moveAt = millis() + 300; // the server closes the connection first, then handle() copies
    }

    // ---------------- the copy, RAM only, interrupts off ----------------

#define LUT0(opcode, pads, operand) (FLEXSPI_LUT_INSTRUCTION((opcode), (pads), (operand)))
#define LUT1(opcode, pads, operand) (FLEXSPI_LUT_INSTRUCTION((opcode), (pads), (operand)) << 16)

    FASTRUN static void ramFlashWait() {
        FLEXSPI_LUT60 = LUT0(FLEXSPI_LUT_OPCODE_CMD_SDR, FLEXSPI_LUT_NUM_PADS_1, 0x05) | LUT1(FLEXSPI_LUT_OPCODE_READ_SDR, FLEXSPI_LUT_NUM_PADS_1, 1);
        FLEXSPI_LUT61 = 0;
        uint8_t status;
        do {
            FLEXSPI_IPRXFCR = FLEXSPI_IPRXFCR_CLRIPRXF;
            FLEXSPI_IPCR0 = 0;
            FLEXSPI_IPCR1 = FLEXSPI_IPCR1_ISEQID(15) | FLEXSPI_IPCR1_IDATSZ(1);
            FLEXSPI_IPCMD = FLEXSPI_IPCMD_TRG;
            while (!(FLEXSPI_INTR & FLEXSPI_INTR_IPCMDDONE)) {}
            FLEXSPI_INTR = FLEXSPI_INTR_IPCMDDONE;
            asm("" ::: "memory");
            status = *(volatile uint8_t*)&FLEXSPI_RFDR0;
        } while (status & 1);
        FLEXSPI_MCR0 |= FLEXSPI_MCR0_SWRESET; // purge stale data from the AHB FIFO
        while (FLEXSPI_MCR0 & FLEXSPI_MCR0_SWRESET) {}
    }

    FASTRUN static void ramWriteEnable() {
        FLEXSPI_LUTKEY = FLEXSPI_LUTKEY_VALUE;
        FLEXSPI_LUTCR = FLEXSPI_LUTCR_UNLOCK;
        FLEXSPI_IPCR0 = 0;
        FLEXSPI_LUT60 = LUT0(FLEXSPI_LUT_OPCODE_CMD_SDR, FLEXSPI_LUT_NUM_PADS_1, 0x06); // write enable
        FLEXSPI_LUT61 = 0;
        FLEXSPI_LUT62 = 0;
        FLEXSPI_LUT63 = 0;
        FLEXSPI_IPCR1 = FLEXSPI_IPCR1_ISEQID(15);
        FLEXSPI_IPCMD = FLEXSPI_IPCMD_TRG;
        while (!(FLEXSPI_INTR & FLEXSPI_INTR_IPCMDDONE)) {}
        FLEXSPI_INTR = FLEXSPI_INTR_IPCMDDONE;
    }

    FASTRUN static void ramEraseSector(uint32_t addr) {
        ramWriteEnable();
        FLEXSPI_LUT60 = LUT0(FLEXSPI_LUT_OPCODE_CMD_SDR, FLEXSPI_LUT_NUM_PADS_1, 0x20) | LUT1(FLEXSPI_LUT_OPCODE_RADDR_SDR, FLEXSPI_LUT_NUM_PADS_1, 24);
        FLEXSPI_IPCR0 = addr & 0x00FFF000;
        FLEXSPI_IPCR1 = FLEXSPI_IPCR1_ISEQID(15);
        FLEXSPI_IPCMD = FLEXSPI_IPCMD_TRG;
        while (!(FLEXSPI_INTR & FLEXSPI_INTR_IPCMDDONE)) {}
        FLEXSPI_INTR = FLEXSPI_INTR_IPCMDDONE;
        ramFlashWait();
    }

    /** one 256 byte page, src word aligned */
    FASTRUN static void ramWritePage(uint32_t addr, const uint32_t* src) {
        ramWriteEnable();
        FLEXSPI_LUT60 = LUT0(FLEXSPI_LUT_OPCODE_CMD_SDR, FLEXSPI_LUT_NUM_PADS_1, 0x32) | LUT1(FLEXSPI_LUT_OPCODE_RADDR_SDR, FLEXSPI_LUT_NUM_PADS_1, 24); // quad write
        FLEXSPI_LUT61 = LUT0(FLEXSPI_LUT_OPCODE_WRITE_SDR, FLEXSPI_LUT_NUM_PADS_4, 1);
        FLEXSPI_IPTXFCR = FLEXSPI_IPTXFCR_CLRIPTXF;
        FLEXSPI_IPCR0 = addr & 0x00FFFFFF;
        FLEXSPI_IPCR1 = FLEXSPI_IPCR1_ISEQID(15) | FLEXSPI_IPCR1_IDATSZ(PAGE);
        FLEXSPI_IPCMD = FLEXSPI_IPCMD_TRG;
        uint32_t words = PAGE / 4;
        uint32_t n;
        while (!((n = FLEXSPI_INTR) & FLEXSPI_INTR_IPCMDDONE)) {
            if (n & FLEXSPI_INTR_IPTXWE) {
                if (words > 0) {
                    FLEXSPI_TFDR0 = src[0];
                    FLEXSPI_TFDR1 = src[1];
                    src += 2;
                    words -= 2;
                }
                FLEXSPI_INTR = FLEXSPI_INTR_IPTXWE;
            }
        }
        FLEXSPI_INTR = FLEXSPI_INTR_IPCMDDONE | FLEXSPI_INTR_IPTXWE;
        ramFlashWait();
    }

    /** copies len bytes from the buffer (bufStart) to offset 0, sector by sector ascending: a sector of the
        buffer is only overwritten after it was copied (the buffer starts above the destination), never returns */
    FASTRUN __attribute__((noinline, noreturn)) static void ramMoveAndRestart(uint32_t bufStart, uint32_t len) {
        static uint32_t sectorBuf[SECTOR / 4]; // in DTCM (RAM)
        __disable_irq();
        for (uint32_t off = 0; off < len; off += SECTOR) {
            const volatile uint32_t* src = (const volatile uint32_t*)(FLASH_BASE + bufStart + off);
            for (uint32_t i = 0; i < SECTOR / 4; i++) sectorBuf[i] = src[i];
            ramEraseSector(FLASH_BASE + off);
            for (uint32_t p = 0; p < SECTOR; p += PAGE) ramWritePage(FLASH_BASE + off + p, sectorBuf + p / 4);
        }
        SCB_AIRCR = 0x05FA0004; // restart
        while (true) {}
    }
}

void ArduinoOTAClass::begin() {
    if (_begun) return;
    _begun = true;
    HttpServer::Get().on("/update", HTTP_POST, onRequest, nullptr, onBody);
    HttpServer::Get().setExclusiveBody("/update"); // read in one go (minutes otherwise, see the web server)
    Serial.println(F("[OTA] POST firmware.hex to /update"));
}

void ArduinoOTAClass::handle() {
    AsyncWebServer::PollAll();
    Ticker::PollAll();
    if (moveAt != 0 && (int32_t)(millis() - moveAt) >= 0) {
        moveAt = 0;
        if (_end) _end();
        Serial.println(F("[OTA] copying the new firmware, do not power off"));
        Serial.flush();
        delay(50);
        const uint32_t len = (up->imageLen + SECTOR - 1) & ~(SECTOR - 1);
        // the dcache could hold old buffer data: the buffer was written with eepromemu (it purges), and read since
        arm_dcache_flush_delete((void*)(FLASH_BASE + up->bufStart), len);
        ramMoveAndRestart(up->bufStart, len);
    }
}

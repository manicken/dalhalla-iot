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

#include "tb_flashwriter.h"
#include "teensy_boot_layout.h"
#include "tb_wdog.h"
#include <Arduino.h>
#include <stdlib.h>
#include <string.h>

// the flash routines of Teensyduino's EEPROM emulation (eeprom.c): they run from RAM and keep the cache coherent
extern "C" {
    void eepromemu_flash_write(void* addr, const void* data, uint32_t len);
    void eepromemu_flash_erase_sector(void* addr);
    void eepromemu_flash_erase_64K_block(void* addr);
}

namespace TbFlashWriter {

    namespace {
        constexpr uint32_t SECTOR = 4096u;
        constexpr uint32_t PAGE = 256u;
        constexpr uint32_t BLOCK = 0x10000u;
        constexpr uint32_t HEADER = 2u * SECTOR;  // FlexSPI config block + IVT, written last
        constexpr uint32_t MAX_SECTORS = (TB_APP_SIZE > TB_UPDATER_SIZE ? TB_APP_SIZE : TB_UPDATER_SIZE) / SECTOR;

        struct State {
            bool active = false;
            bool failed = false;
            bool ended = false;          // the end record came
            const char* error = nullptr;
            const char* requiredId = nullptr;
            uint32_t areaOff = 0, areaSize = 0;
            uint32_t extAddr = 0;        // type 02/04 base
            uint32_t imageLen = 0;
            uint32_t skipped = 0;
            uint32_t flashUs = 0;
            char line[528];              // 2 * (5 + 255) hex digits, without ':' and the line end
            uint32_t lineLen = 0;
            uint32_t pageOff = 0xFFFFFFFFu;   // offset (in the area) of the page in pageBuf
            uint8_t pageBuf[PAGE];
            uint8_t erased[(MAX_SECTORS + 7) / 8];
        };
        State st;
        uint8_t* header = nullptr;   // HEADER bytes, allocated by Begin

        void fail(const char* why) {
            if (st.failed) return;
            st.failed = true;
            st.error = why;
        }

        bool isErased(uint32_t sector) { return st.erased[sector >> 3] & (1u << (sector & 7)); }
        void markErased(uint32_t sector) { st.erased[sector >> 3] |= (uint8_t)(1u << (sector & 7)); }

        /** erases the sector of area offset off the first time it is touched: the whole 64 KB block at once when
            it lies in the area and none of its sectors was touched (one block erase ~150 ms instead of 16) */
        void eraseFor(uint32_t off) {
            const uint32_t sector = off / SECTOR;
            if (isErased(sector)) return;
            tb_wdog_feed(); // a whole image erase takes longer than the watchdog timeout
            const uint32_t abs = st.areaOff + off;
            const uint32_t block = abs & ~(BLOCK - 1);
            bool wholeBlock = block >= st.areaOff && block + BLOCK <= st.areaOff + st.areaSize;
            if (wholeBlock) {
                for (uint32_t s = (block - st.areaOff) / SECTOR; s < (block - st.areaOff + BLOCK) / SECTOR; s++) {
                    if (isErased(s)) { wholeBlock = false; break; }
                }
            }
            if (wholeBlock) {
                eepromemu_flash_erase_64K_block((void*)(TB_FLASH_BASE + block));
                for (uint32_t s = (block - st.areaOff) / SECTOR; s < (block - st.areaOff + BLOCK) / SECTOR; s++) markErased(s);
            } else {
                eepromemu_flash_erase_sector((void*)(TB_FLASH_BASE + st.areaOff + sector * SECTOR));
                markErased(sector);
            }
        }

        void flushPage() {
            if (st.pageOff == 0xFFFFFFFFu) return;
            const uint32_t t0 = micros();
            eraseFor(st.pageOff);
            eepromemu_flash_write((void*)(TB_FLASH_BASE + st.areaOff + st.pageOff), st.pageBuf, PAGE);
            st.pageOff = 0xFFFFFFFFu;
            st.flashUs += micros() - t0;
        }

        /** one byte at area offset off */
        void putByte(uint32_t off, uint8_t b) {
            if (off + 1 > st.imageLen) st.imageLen = off + 1;
            if (off < HEADER) { header[off] = b; return; }
            const uint32_t pageOff = off & ~(PAGE - 1);
            if (pageOff != st.pageOff) {
                flushPage();
                st.pageOff = pageOff;
                memset(st.pageBuf, 0xFF, PAGE);
            }
            st.pageBuf[off - pageOff] = b;
        }

        bool inArea(uint32_t off, uint32_t size, uint32_t areaOff, uint32_t areaSize) {
            return off >= areaOff && off + size <= areaOff + areaSize;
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

        /** one HEX record (without the ':' and the line end) */
        void record() {
            const char* l = st.line;
            const uint32_t n = st.lineLen;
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
                    const uint32_t addr = st.extAddr + addr16;
                    if (addr < TB_FLASH_BASE) { fail("address below the flash"); return; }
                    const uint32_t off = addr - TB_FLASH_BASE;
                    if (inArea(off, len, st.areaOff, st.areaSize)) {
                        for (uint32_t i = 0; i < len; i++) putByte(off - st.areaOff + i, data[i]);
                    } else if (inArea(off, len, 0, TB_BOOT_SIZE) || inArea(off, len, TB_UPDATER_OFF, TB_UPDATER_SIZE) ||
                               inArea(off, len, TB_APP_OFF, TB_APP_SIZE)) {
                        st.skipped += len; // another area of a full image
                    } else {
                        fail("data outside the flash layout (an image for another layout?)");
                    }
                    break;
                }
                case 0x01: // end of file
                    flushPage();
                    st.ended = true;
                    break;
                case 0x02: // extended segment address
                    if (len != 2) { fail("bad HEX record"); return; }
                    st.extAddr = (((uint32_t)data[0] << 8) | data[1]) << 4;
                    break;
                case 0x04: // extended linear address
                    if (len != 2) { fail("bad HEX record"); return; }
                    st.extAddr = (((uint32_t)data[0] << 8) | data[1]) << 16;
                    break;
                case 0x03: // start address: not needed
                case 0x05:
                    break;
                default:
                    fail("unknown HEX record");
                    break;
            }
        }

        bool containsId(const char* id) {
            const uint32_t n = strlen(id);
            for (uint32_t i = 0; i + n <= HEADER; i++) if (memcmp(header + i, id, n) == 0) return true;
            if (st.imageLen <= HEADER) return false;
            const uint8_t* p = (const uint8_t*)(TB_FLASH_BASE + st.areaOff + HEADER);
            const uint32_t len = st.imageLen - HEADER;
            arm_dcache_delete((void*)p, len);
            for (uint32_t i = 0; i + n <= len; i++) {
                if (p[i] == (uint8_t)id[0] && memcmp(p + i, id, n) == 0) return true;
            }
            return false;
        }

        void freeHeader() { free(header); header = nullptr; }
    }

    bool Begin(uint32_t off, uint32_t size, const char* requiredId) {
        if (header == nullptr) header = (uint8_t*)malloc(HEADER);
        st.active = true;
        st.failed = st.ended = false;
        st.error = nullptr;
        if (header == nullptr) { fail("no memory for the header buffer"); return false; }
        if (size / SECTOR > MAX_SECTORS || (off % BLOCK) != 0) { fail("bad area"); return false; }
        st.requiredId = requiredId;
        st.areaOff = off;
        st.areaSize = size;
        st.extAddr = st.imageLen = st.skipped = st.flashUs = st.lineLen = 0;
        st.pageOff = 0xFFFFFFFFu;
        memset(st.erased, 0, sizeof(st.erased));
        memset(header, 0xFF, HEADER);
        // the old image is invalid from now on: its headers are gone
        const uint32_t t0 = micros();
        for (uint32_t s = 0; s < HEADER / SECTOR; s++) {
            eepromemu_flash_erase_sector((void*)(TB_FLASH_BASE + off + s * SECTOR));
            markErased(s);
        }
        st.flashUs += micros() - t0;
        return true;
    }

    void EraseAhead(uint32_t bytes) {
        if (!st.active || st.failed) return;
        if (bytes > st.areaSize) bytes = st.areaSize;
        const uint32_t t0 = micros();
        for (uint32_t off = HEADER; off < bytes; off += SECTOR) eraseFor(off);
        st.flashUs += micros() - t0;
    }

    void Feed(const uint8_t* data, size_t len) {
        if (!st.active || st.failed) return;
        for (size_t i = 0; i < len && !st.failed; i++) {
            const char c = (char)data[i];
            if (c == ':') { st.lineLen = 0; continue; }
            if (c == '\r' || c == '\n') {
                if (st.lineLen > 0) {
                    if (st.ended) { fail("data after the HEX end record"); break; }
                    record();
                }
                st.lineLen = 0;
                continue;
            }
            if (st.lineLen >= sizeof(st.line)) { fail("HEX line too long"); break; }
            st.line[st.lineLen++] = c;
        }
    }

    bool End() {
        if (!st.active) return false;
        st.active = false;
        if (!st.failed && !st.ended && st.lineLen > 0) record(); // a last line without a line end
        if (!st.failed && !st.ended) fail("no HEX end record (upload cut off?)");
        if (!st.failed) {
            const uint32_t* w = (const uint32_t*)header;
            const uint32_t base = TB_FLASH_BASE + st.areaOff;
            const uint32_t entry = w[TB_IVT_OFF / 4 + 1] & ~1u;
            if (st.imageLen < HEADER + 0x400) fail("image too small");
            else if (w[0] != TB_FCFB_TAG) fail("no FlexSPI config block (not a Teensy 4 image)");
            else if ((w[TB_IVT_OFF / 4] & 0xFFu) != 0xD1u) fail("no IVT at 0x1000 (not a Teensy 4 image)");
            else if (w[TB_IVT_OFF / 4 + 5] != base + TB_IVT_OFF || entry < base || entry >= base + st.areaSize)
                fail("the image is linked for another address (an image for the other area, or without the recovery layout?)");
            else if (!containsId(st.requiredId)) fail("the id string is missing (not a firmware for this area)");
        }
        if (st.failed) { freeHeader(); return false; }
        // the headers: the image is valid from here on
        const uint32_t t0 = micros();
        for (uint32_t p = 0; p < HEADER; p += PAGE) {
            bool blank = true;
            for (uint32_t i = 0; i < PAGE; i++) if (header[p + i] != 0xFF) { blank = false; break; }
            if (!blank) eepromemu_flash_write((void*)(TB_FLASH_BASE + st.areaOff + p), header + p, PAGE);
        }
        st.flashUs += micros() - t0;
        freeHeader();
        arm_dcache_delete((void*)(TB_FLASH_BASE + st.areaOff), HEADER);
        if (tb_image_entry(st.areaOff, st.areaSize) == 0) { fail("the headers did not verify after writing"); return false; }
        return true;
    }

    void Abort(const char* why) {
        if (!st.active) return;
        st.active = false;
        fail(why);
        freeHeader();
    }

    bool Active() { return st.active; }
    bool Failed() { return st.failed; }
    const char* Error() { return st.error ? st.error : ""; }
    uint32_t ImageBytes() { return st.imageLen; }
    uint32_t SkippedBytes() { return st.skipped; }
    uint32_t FlashMicros() { return st.flashUs; }
}

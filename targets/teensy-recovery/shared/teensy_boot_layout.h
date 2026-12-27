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

/*
  The flash layout of a Teensy 4 with the recovery updater (targets/teensy-recovery/README.md), shared by the boot
  selector (C), the updater and DALHAL (C++), and read by the build scripts (the TB_*_OFF / TB_APP_END lines are
  parsed by targets/teensy-recovery/tools/teensy_layout.py: keep them plain hex numbers).

      0x000000  boot selector (FlexSPI config + IVT for the ROM, never updated over the network)
      TB_UPDATER_OFF  the updater (its own image: FlexSPI config block + IVT + code, linked at this address)
      TB_APP_OFF      DALHAL (the same kind of image, linked at this address)
      TB_APP_END      LittleFS (DALHAL_TEENSY_FS_BYTES), then the EEPROM emulation at the top

  The state word (a small block at the top of OCRAM2, just below Teensyduino's CrashReport block: RAM keeps it over
  a restart, power off loses it, which reads as "none"; magic + complement, the SNVS_LPGPR registers did not keep
  a write on the Teensy 4.1):
  REQ = the app asks for the updater (an update), TRIAL = a new app runs its first starts (it confirms itself when
  the network is up), FAILED = it did not confirm after TB_TRIAL_MAX starts (the updater stays).
*/

#ifndef TEENSY_BOOT_LAYOUT_H
#define TEENSY_BOOT_LAYOUT_H

#include <stdint.h>

#define TB_FLASH_BASE 0x60000000u

#if defined(ARDUINO_TEENSY41)
#define TB_BOARD          "teensy41"
#define TB_BOOT_SIZE      0x010000
#define TB_UPDATER_OFF    0x010000
#define TB_UPDATER_SIZE   0x080000
#define TB_APP_OFF        0x090000
#define TB_APP_END        0x5C0000
// 0x5C0000-0x7C0000 LittleFS (2 MB, DALHAL_TEENSY_FS_BYTES), 0x7C0000- EEPROM emulation
#else
#error "teensy_boot_layout.h: only the Teensy 4.1 has a layout so far"
#endif

#define TB_APP_SIZE (TB_APP_END - TB_APP_OFF)

// the id strings a firmware must contain to be accepted for its area (an image without them could not take the
// next update)
#define TB_APP_ID      "DALHAL-OTA-T4"
#define TB_UPDATER_ID  "DALHAL-RECOVERY-T4"
// the updater's version text, found by DALHAL in the updater area (system info): TB_UPDATER_DESC "<version>|<date>|<time>"
#define TB_UPDATER_DESC "DALHAL-RECOVERY-T4-DESC:"

// ---- the state word ----
#define TB_STATE_ADDR  0x2027FF60u   // 3 words: magic, value, ~value (CrashReport is at 0x2027FF80)
#define TB_STATE_MAGIC 0x54425354u   // "TBST"
#define TB_MAGIC       0xDA1Au
#define TB_NONE        0u
#define TB_REQ         1u
#define TB_TRIAL       2u
#define TB_FAILED      3u
#define TB_TRIAL_MAX   3u

static inline uint32_t tb_make(uint32_t state, uint32_t count) { return (TB_MAGIC << 16) | ((state & 0xFFu) << 8) | (count & 0xFFu); }
static inline uint32_t tb_state(uint32_t v) { return (v >> 16) == TB_MAGIC ? ((v >> 8) & 0xFFu) : TB_NONE; }
static inline uint32_t tb_count(uint32_t v) { return (v >> 16) == TB_MAGIC ? (v & 0xFFu) : 0u; }

/** the state word, 0 (= none) when the block is not valid (power on, overwritten) */
static inline uint32_t tb_read(void) {
    const volatile uint32_t* p = (const volatile uint32_t*)TB_STATE_ADDR;
    return (p[0] == TB_STATE_MAGIC && p[1] == ~p[2]) ? p[1] : 0u;
}
/** writes the state word and cleans the D-cache lines (the RAM must have it when the restart comes) */
static inline void tb_write(uint32_t v) {
    volatile uint32_t* p = (volatile uint32_t*)TB_STATE_ADDR;
    p[0] = TB_STATE_MAGIC;
    p[1] = v;
    p[2] = ~v;
    __asm__ volatile("dsb" ::: "memory");
    *(volatile uint32_t*)0xE000EF68u = TB_STATE_ADDR & ~31u; // SCB DCCMVAC: clean the line (no effect without cache)
    __asm__ volatile("dsb\n isb" ::: "memory");
}

// ---- an image in flash: FlexSPI config block "FCFB" at its start, the IVT at +0x1000 ----
#define TB_FCFB_TAG    0x42464346u
#define TB_IVT_OFF     0x1000u

/** the entry (ResetHandler) of the image at offset off, 0 when there is no valid image (headers, IVT linked for
    this address, entry inside the area) */
static inline uint32_t tb_image_entry(uint32_t off, uint32_t size) {
    const volatile uint32_t* fcfb = (const volatile uint32_t*)(TB_FLASH_BASE + off);
    const volatile uint32_t* ivt = (const volatile uint32_t*)(TB_FLASH_BASE + off + TB_IVT_OFF);
    if (fcfb[0] != TB_FCFB_TAG) return 0;
    if ((ivt[0] & 0xFFu) != 0xD1u) return 0;
    if (ivt[5] != TB_FLASH_BASE + off + TB_IVT_OFF) return 0;
    const uint32_t entry = ivt[1];
    if ((entry & ~1u) < TB_FLASH_BASE + off || (entry & ~1u) >= TB_FLASH_BASE + off + size) return 0;
    return entry | 1u; // Thumb
}

#endif

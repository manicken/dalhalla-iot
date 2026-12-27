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
  The boot selector of a Teensy 4 with the recovery updater: the image at 0x60000000 the ROM starts (its FlexSPI
  config block, IVT and boot data come from Teensyduino's bootdata.c, compiled with this file). It touches nothing
  (no clocks, no FlexRAM, no RAM data: it runs from flash on its own stack in OCRAM2) and starts the updater or the
  app, as the ROM would have started a normal Teensy image: their ResetHandler sets up everything.

      state REQ or FAILED        -> updater
      no valid app               -> updater
      state TRIAL (a new app)    -> app, counted; after TB_TRIAL_MAX starts without a confirm: FAILED -> updater
      else                       -> app
      no valid updater           -> app (if valid)

  Built by targets/teensy-recovery/tools/build_boot.py (no Teensyduino core, see boot.ld).
*/

#include "teensy_boot_layout.h"

void ResetHandler(void);
static void select_and_start(void) __attribute__((noreturn, used));

// the ROM jumps here (IVT entry): own stack in OCRAM2, below the CrashReport block at its top (0x2027FF80), so a
// report of the app survives the selector
__attribute__((section(".startup"), naked, used))
void ResetHandler(void) {
    __asm__ volatile(
        "ldr r0, =0x20278000\n"
        "mov sp, r0\n"
        "b select_and_start\n");
}

static void start(uint32_t entry) __attribute__((noreturn));
static void start(uint32_t entry) {
    ((void (*)(void))entry)();
    for (;;) {}
}

static void select_and_start(void) {
    const uint32_t app = tb_image_entry(TB_APP_OFF, TB_APP_SIZE);
    const uint32_t updater = tb_image_entry(TB_UPDATER_OFF, TB_UPDATER_SIZE);
    const uint32_t v = tb_read();
    const uint32_t state = tb_state(v);

    if (updater == 0) {
        if (app != 0) start(app);
        for (;;) {} // nothing to start: the program button + Teensy Loader (USB) always works
    }
    if (state == TB_REQ || state == TB_FAILED || app == 0) start(updater);
    if (state == TB_TRIAL) {
        const uint32_t n = tb_count(v) + 1u;
        if (n > TB_TRIAL_MAX) {
            tb_write(tb_make(TB_FAILED, n));
            start(updater);
        }
        tb_write(tb_make(TB_TRIAL, n));
    }
    start(app);
}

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
  The i.MX RT106x hardware watchdog WDOG1, shared by the DALHAL app (Platform::WatchdogStart/Feed) and the
  recovery updater. WDOG1 runs from the 32 kHz clock: timeout = (WT + 1) * 0.5 s, 0.5-128 s.
  WDE (enable) is write-once: once started it can not be stopped or made longer until the next reset.
  A timeout resets the chip, SRC_SRSR then has the WDOG bit (reported as "watchdog").
  tb_wdog_feed() is harmless when the watchdog is not started (the long flash erase loops call it always).
*/

#ifndef TB_WDOG_H
#define TB_WDOG_H

#include <stdint.h>

#define TB_WDOG1_WCR  (*(volatile uint16_t*)0x400B8000u)
#define TB_WDOG1_WSR  (*(volatile uint16_t*)0x400B8002u)
#define TB_WDOG1_WMCR (*(volatile uint16_t*)0x400B8008u)

/** true when WDOG1 is running (started by this or an earlier image since the last reset) */
static inline int tb_wdog_running(void) { return (TB_WDOG1_WCR & (1u << 2)) != 0; }

static inline void tb_wdog_feed(void) {
    TB_WDOG1_WSR = 0x5555;
    TB_WDOG1_WSR = 0xAAAA;
}

/** starts WDOG1 with the timeout in seconds (1-128). When it already runs only a feed is done
    (the timeout can only be changed before WDE is set) */
static inline void tb_wdog_start(uint32_t seconds) {
    if (seconds == 0) return;
    if (seconds > 128) seconds = 128;
    if (tb_wdog_running()) { tb_wdog_feed(); return; }
    TB_WDOG1_WMCR = 0; // the power down counter (16 s after reset) off
    const uint16_t wt = (uint16_t)((seconds * 2u - 1u) & 0xFFu);
    // WDA + SRS: keep 1 (no assertion / no software reset), SRE: software reset extension like WDT_T4,
    // WDT: also time out WDOG_B, WDE: enable (last, in the same write)
    TB_WDOG1_WCR = (uint16_t)((wt << 8) | (1u << 6) | (1u << 5) | (1u << 4) | (1u << 3) | (1u << 2));
    tb_wdog_feed();
}

#endif

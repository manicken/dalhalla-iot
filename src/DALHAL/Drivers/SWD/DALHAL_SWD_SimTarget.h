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

/**
  pc_sim only: an RP2040 at the SWD wire level, to test the SWD host and the flasher without hardware.
  - the wire: dormant state with the selection alert, line reset, SWD -> dormant, TARGETSEL (multidrop: core 0,
    core 1, rescue DP), requests with parity, turnarounds, ACK, data with parity
  - DP: DPIDR, CTRL/STAT (power ACKs), SELECT, RDBUFF, ABORT; the rescue DP resets the chip (CDBGPWRUPREQ)
  - MEM-AP: CSW, TAR (auto increment wraps within 1 KB as on the chip), DRW with posted reads
  - memory: a boot ROM with the function table, SRAM, flash (2 MB) behind XIP, CHIP_ID, CPUID, DHCSR/DCRSR/DCRDR,
    the watchdog trigger and the rescue restart flag
  - the core: runs only the ROM flash functions (as a host call: registers in, returns to LR, stops at a bkpt);
    they check what the real ones need (XIP off, alignment, erased flash), a wrong use is recorded as a violation
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_BACKEND_PC)

#include <cstdint>
#include "DALHAL_SWD.h"

namespace Drivers { // global, as Drivers::UART_Port
namespace SWD {

    class RP2040SimTarget : public SimTarget {
    public:
        RP2040SimTarget();
        ~RP2040SimTarget() override;
        bool Cycle(bool hostDrives, bool hostBit) override;

        // for the tests
        static constexpr uint32_t FLASH_SIZE = 2 * 1024 * 1024;
        uint32_t rescues = 0, reboots = 0, romCalls = 0, protocolErrors = 0;
        const char* violation = ""; // the first wrong use, "" = none
        bool appRunning = true;      // the firmware in flash runs (not halted, no rescue)
        uint32_t FlashCrc32(uint32_t len) const;
        /** RUN pulled low: a full chip reset (the rescue flag too), the firmware in flash starts */
        void RunReset();

    private:
        // the wire
        enum class Phase : uint8_t { Idle, Req, TurnA, Ack, RData, TurnR, TurnW, WData, TselGap, TselData, Ignore };
        Phase phase = Phase::Ignore;
        bool dormant = true;
        uint32_t highCount = 0;
        bool captureAfterReset = false;
        uint32_t captureBits = 0, captureVal = 0;
        uint32_t hist[4] = {};
        uint32_t activation = 0;     // bits collected after the selection alert (0 = not after an alert)
        uint32_t activationVal = 0;
        bool awaitingSel = false;
        bool needIdle = false;       // after a line reset a request needs an idle (low) cycle first
        int selected = -1;           // 0 core 0, 1 core 1, 2 rescue, -1 none
        uint8_t req = 0;
        uint32_t bitIdx = 0;
        uint64_t data = 0;           // data + parity being shifted
        uint8_t ack = 0;
        bool reqRead = false, reqAp = false;
        uint8_t reqAddr = 0;

        // the DPs (core 0, core 1, rescue)
        uint32_t ctrlstat[3] = {};
        uint32_t select[3] = {};
        uint32_t rdbuff[3] = {};
        // the MEM-AP of each core DP
        uint32_t csw[2] = {}, tar[2] = {};

        // the chip
        uint8_t* rom;
        uint8_t* sram;
        uint8_t* flash;
        bool xip = true, flashConnected = false, restartFlag = false;
        bool inRescueReset = false;  // CDBGPWRUPREQ set on the rescue DP: the chip is held in reset
        bool debugen = false, halted = false, maskints = false;
        uint32_t regs[17] = {};
        uint32_t dcrdr = 0;
        uint32_t haltAfterReads = 0; // a ROM call "runs" for this many DHCSR reads

        void lineReset();
        void feedHistory(bool bit);
        void startRequest();
        uint32_t dpRead(uint8_t addr);
        void dpWrite(uint8_t addr, uint32_t v);
        uint32_t apRead(uint8_t addr);
        void apWrite(uint8_t addr, uint32_t v);
        uint32_t memRead(uint32_t addr);
        void memWrite(uint32_t addr, uint32_t v);
        void resume();
        void rescueReset();
        void violate(const char* what);
    };

}
}

#endif

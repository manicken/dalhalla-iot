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

#include "DALHAL_SWD_SimTarget.h"
#include "DALHAL_SWD_RP2040.h" // VERIFY_ADDR, VERIFY_CODE

#if defined(DALHAL_BACKEND_PC)

#include <cstring>

namespace Drivers { // global, as Drivers::UART_Port
namespace SWD {

    static constexpr uint32_t ROM_SIZE = 0x4000;
    static constexpr uint32_t SRAM_BASE = 0x20000000;
    static constexpr uint32_t SRAM_SIZE = 0x42000;
    static constexpr uint32_t XIP_BASE = 0x10000000;
    static constexpr uint32_t DPIDR_VALUE = 0x0BC12477;
    static constexpr uint32_t TSEL[3] = { 0x01002927, 0x11002927, 0xF1002927 };
    // where the fake ROM functions "are"
    static constexpr uint32_t FN_IF = 0x1000, FN_EX = 0x1010, FN_RE = 0x1020, FN_RP = 0x1030, FN_FC = 0x1040, FN_CX = 0x1050;
    static constexpr uint32_t BOOTROM_HALT_PC = 0x000001A0;

    static void put16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
    static uint32_t parity(uint32_t v) { v ^= v >> 16; v ^= v >> 8; v ^= v >> 4; v ^= v >> 2; v ^= v >> 1; return v & 1; }

    RP2040SimTarget::RP2040SimTarget() {
        rom = new uint8_t[ROM_SIZE]();
        sram = new uint8_t[SRAM_SIZE]();
        flash = new uint8_t[FLASH_SIZE];
        memset(flash, 0xFF, FLASH_SIZE);
        memset(flash, 0x5A, 64 * 1024); // the "old firmware"
        // boot ROM: 0x14 = the function table, entries (code, function) until code 0
        put16(rom + 0x14, 0x0102); // only 2-byte aligned, as in the real ROM
        put16(rom + 0x16, 0x0180); // data table, not used
        put16(rom + 0x18, 0x0200); // rom_table_lookup, not used
        const uint16_t table[][2] = {
            { 'P' | ('3' << 8), 0x0900 }, // popcount32, some other entries first as in the real ROM
            { 'I' | ('F' << 8), FN_IF }, { 'E' | ('X' << 8), FN_EX }, { 'R' | ('E' << 8), FN_RE },
            { 'M' | ('S' << 8), 0x0920 },
            { 'R' | ('P' << 8), FN_RP }, { 'F' | ('C' << 8), FN_FC }, { 'C' | ('X' << 8), FN_CX },
            { 0, 0 } };
        for (unsigned i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
            put16(rom + 0x102 + i * 4, table[i][0]);
            put16(rom + 0x104 + i * 4, table[i][1]);
        }
    }

    RP2040SimTarget::~RP2040SimTarget() {
        delete[] rom;
        delete[] sram;
        delete[] flash;
    }

    uint32_t RP2040SimTarget::FlashCrc32(uint32_t len) const {
        uint32_t crc = 0xFFFFFFFF;
        for (uint32_t i = 0; i < len && i < FLASH_SIZE; i++) {
            crc ^= flash[i];
            for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320 & (0u - (crc & 1)));
        }
        return ~crc;
    }

    void RP2040SimTarget::violate(const char* what) {
        if (violation[0] == '\0') violation = what;
    }

    // ------------------------------------------------------------------------------------------------ wire

    void RP2040SimTarget::lineReset() {
        phase = Phase::Idle;
        needIdle = true;
        awaitingSel = true;
        selected = -1; // multidrop: nobody answers until TARGETSEL
    }

    void RP2040SimTarget::feedHistory(bool bit) {
        hist[0] = (hist[0] >> 1) | (hist[1] << 31);
        hist[1] = (hist[1] >> 1) | (hist[2] << 31);
        hist[2] = (hist[2] >> 1) | (hist[3] << 31);
        hist[3] = (hist[3] >> 1) | ((bit ? 1u : 0u) << 31);
        if (activation != 0) {
            // 4 x low, then 0x1A LSB first
            activationVal |= (bit ? 1u : 0u) << (activation - 1);
            if (++activation > 12) {
                if (activationVal == (0x1Au << 4)) { dormant = false; phase = Phase::Ignore; } // needs a line reset next
                activation = 0;
            }
            return;
        }
        if (hist[0] == 0x6209F392 && hist[1] == 0x86852D95 && hist[2] == 0xE3DDAFE9 && hist[3] == 0x19BC0EA2) {
            activation = 1;
            activationVal = 0;
        }
    }

    void RP2040SimTarget::startRequest() {
        // req has all 8 bits: start, APnDP, RnW, A2, A3, parity, stop, park
        const bool ok = (req & 0x01) && !(req & 0x40) && (req & 0x80) &&
                        (((req >> 1) ^ (req >> 2) ^ (req >> 3) ^ (req >> 4) ^ (req >> 5)) & 1) == 0;
        // not counted: all ones (the start of a line reset) and the 0xE3BC after a line reset (SWD -> dormant)
        if (!ok) { if (!captureAfterReset && req != 0xFF) protocolErrors++; phase = Phase::Idle; return; }
        reqAp = (req >> 1) & 1;
        reqRead = (req >> 2) & 1;
        reqAddr = (uint8_t)(((req >> 3) & 3) << 2);
        if (!reqAp && !reqRead && reqAddr == 0xC && awaitingSel) { // TARGETSEL
            phase = Phase::TselGap;
            bitIdx = 0;
            return;
        }
        awaitingSel = false;
        if (selected < 0) { phase = Phase::Ignore; return; } // not selected: quiet until the next line reset
        if (reqAp && selected == 2) { ack = 4; } // the rescue DP has no AP: FAULT
        else ack = 1;
        if (ack == 1 && reqRead) {
            const uint32_t v = reqAp ? apRead(reqAddr) : dpRead(reqAddr);
            data = (uint64_t)v | ((uint64_t)parity(v) << 32);
        }
        phase = Phase::TurnA;
        bitIdx = 0;
    }

    bool RP2040SimTarget::Cycle(bool hostDrives, bool bit) {
        if (hostDrives) {
            // line reset: 50 or more highs
            if (bit) {
                highCount++;
                if (highCount == 50 && !dormant) { lineReset(); captureAfterReset = true; captureBits = 0; captureVal = 0; }
            } else {
                highCount = 0;
            }
            if (dormant) { feedHistory(bit); return bit; }
            feedHistory(bit);
            if (captureAfterReset && !bit && captureBits == 0) captureBits = 0; // first low starts the capture below
            if (captureAfterReset && (captureBits > 0 || !bit)) {
                captureVal |= (bit ? 1u : 0u) << captureBits;
                if (++captureBits == 16) {
                    captureAfterReset = false;
                    if (captureVal == 0xE3BC) { dormant = true; phase = Phase::Ignore; return bit; } // SWD -> dormant
                }
            }
        }
        switch (phase) {
            case Phase::Ignore:
                return hostDrives ? bit : true;
            case Phase::Idle:
                if (hostDrives && !bit) needIdle = false;
                if (hostDrives && bit && !needIdle) { req = 1; bitIdx = 1; phase = Phase::Req; }
                return hostDrives ? bit : true;
            case Phase::Req:
                if (!hostDrives) { protocolErrors++; phase = Phase::Idle; return true; }
                req |= (uint8_t)((bit ? 1 : 0) << bitIdx);
                if (++bitIdx == 8) startRequest();
                return bit;
            case Phase::TselGap:
                if (++bitIdx == 5) { phase = Phase::TselData; bitIdx = 0; data = 0; }
                return hostDrives ? bit : true;
            case Phase::TselData:
                data |= (uint64_t)(bit ? 1 : 0) << bitIdx;
                if (++bitIdx == 33) {
                    const uint32_t v = (uint32_t)data;
                    selected = -1;
                    if (((data >> 32) & 1) == parity(v)) for (int i = 0; i < 3; i++) if (v == TSEL[i] && !(inRescueReset && i < 2)) selected = i; // the cores are in reset while the rescue DP holds it
                    phase = Phase::Idle; // the selected one answers the next request (DPIDR)
                }
                return bit;
            case Phase::TurnA:
                phase = Phase::Ack;
                bitIdx = 0;
                return true;
            case Phase::Ack: {
                const bool out = (ack >> bitIdx) & 1;
                if (++bitIdx == 3) {
                    bitIdx = 0;
                    if (ack != 1) phase = Phase::TurnR;
                    else phase = reqRead ? Phase::RData : Phase::TurnW;
                }
                return out;
            }
            case Phase::RData: {
                const bool out = (data >> bitIdx) & 1;
                if (++bitIdx == 33) phase = Phase::TurnR;
                return out;
            }
            case Phase::TurnR:
                phase = Phase::Idle;
                return true;
            case Phase::TurnW:
                phase = Phase::WData;
                bitIdx = 0;
                data = 0;
                return true;
            case Phase::WData:
                data |= (uint64_t)(bit ? 1 : 0) << bitIdx;
                if (++bitIdx == 33) {
                    const uint32_t v = (uint32_t)data;
                    if (((data >> 32) & 1) != parity(v)) { protocolErrors++; violate("write data parity"); }
                    else if (reqAp) apWrite(reqAddr, v);
                    else dpWrite(reqAddr, v);
                    phase = Phase::Idle;
                }
                return bit;
        }
        return true;
    }

    // ------------------------------------------------------------------------------------------------ DP / AP

    uint32_t RP2040SimTarget::dpRead(uint8_t addr) {
        const int s = selected;
        switch (addr) {
            case 0x0: return DPIDR_VALUE;
            case 0x4: {
                const uint32_t c = ctrlstat[s];
                return c | ((c & (1u << 28)) ? (1u << 29) : 0) | ((c & (1u << 30)) ? (1u << 31) : 0);
            }
            case 0xC: return rdbuff[s];
            default: return 0;
        }
    }

    void RP2040SimTarget::dpWrite(uint8_t addr, uint32_t v) {
        const int s = selected;
        switch (addr) {
            case 0x0: break; // ABORT
            case 0x4:
                ctrlstat[s] = v & 0x50000000;
                // rescue DP: CDBGPWRUPREQ holds the chip in reset, clearing it releases the reset (then the boot ROM halts)
                if (s == 2 && (v & (1u << 28))) { if (!inRescueReset) { inRescueReset = true; appRunning = false; } }
                else if (s == 2 && inRescueReset) { inRescueReset = false; rescueReset(); }
                break;
            case 0x8: select[s] = v; break;
            default: break;
        }
    }

    uint32_t RP2040SimTarget::apRead(uint8_t addr) {
        const int s = selected;
        const uint8_t full = (uint8_t)((select[s] & 0xF0) | addr);
        uint32_t v = 0;
        switch (full) {
            case 0x00: v = csw[s]; break;
            case 0x04: v = tar[s]; break;
            case 0x0C:
                if ((csw[s] & 7) != 2) violate("CSW: not a 32-bit access");
                v = memRead(tar[s]);
                if ((csw[s] & 0x30) == 0x10) tar[s] = (tar[s] & ~0x3FFu) | ((tar[s] + 4) & 0x3FFu); // wraps in 1 KB
                break;
            case 0xFC: v = 0x04770031; break; // AHB-AP
            default: break;
        }
        const uint32_t posted = rdbuff[s];
        rdbuff[s] = v;
        return posted; // an AP read gives the result of the previous one
    }

    void RP2040SimTarget::apWrite(uint8_t addr, uint32_t v) {
        const int s = selected;
        const uint8_t full = (uint8_t)((select[s] & 0xF0) | addr);
        switch (full) {
            case 0x00: csw[s] = v; break;
            case 0x04: tar[s] = v; break;
            case 0x0C:
                if ((csw[s] & 7) != 2) violate("CSW: not a 32-bit access");
                memWrite(tar[s], v);
                if ((csw[s] & 0x30) == 0x10) tar[s] = (tar[s] & ~0x3FFu) | ((tar[s] + 4) & 0x3FFu);
                break;
            default: break;
        }
    }

    // ------------------------------------------------------------------------------------------------ chip

    uint32_t RP2040SimTarget::memRead(uint32_t addr) {
        addr &= ~3u; // word access: the bus ignores the low address bits, as the real MEM-AP
        auto rd = [](const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); };
        if (addr + 4 <= ROM_SIZE) return rd(rom + addr);
        if (addr >= XIP_BASE && addr + 4 <= XIP_BASE + FLASH_SIZE) {
            if (!xip) { violate("read of XIP while XIP is off"); return 0; }
            return rd(flash + (addr - XIP_BASE));
        }
        if (addr >= SRAM_BASE && addr + 4 <= SRAM_BASE + SRAM_SIZE) return rd(sram + (addr - SRAM_BASE));
        switch (addr) {
            case 0x40000000: return 0x20002927; // CHIP_ID: RP2040 B2
            case 0xE000ED00: return 0x410CC601; // Cortex-M0+
            case 0xE000EDF0: {
                if (haltAfterReads != 0 && --haltAfterReads == 0) halted = true;
                return (debugen ? 1u : 0u) | (halted ? 2u : 0u) | (maskints ? 8u : 0u) | (1u << 16) | (halted ? (1u << 17) : 0u);
            }
            case 0xE000EDF8: return dcrdr;
            default: return 0;
        }
    }

    void RP2040SimTarget::memWrite(uint32_t addr, uint32_t v) {
        if (addr >= SRAM_BASE && addr + 4 <= SRAM_BASE + SRAM_SIZE) {
            uint8_t* p = sram + (addr - SRAM_BASE);
            p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
            return;
        }
        if (addr >= XIP_BASE && addr < XIP_BASE + FLASH_SIZE) { violate("write to flash through the bus"); return; }
        switch (addr) {
            case 0xE000EDF0: {
                if ((v >> 16) != 0xA05F) return; // DBGKEY
                const bool wasHalted = halted;
                debugen = (v & 1) != 0;
                if (halted) maskints = (v & 8) != 0;
                if (v & 2) { halted = true; appRunning = false; haltAfterReads = 0; }
                else if (wasHalted) { halted = false; resume(); }
                return;
            }
            case 0xE000EDF4: {
                const uint32_t sel = v & 0x1F;
                if (!halted) { violate("core register access while running"); return; }
                if (sel > 16) return;
                if (v & (1u << 16)) regs[sel] = dcrdr; else dcrdr = regs[sel];
                return;
            }
            case 0xE000EDF8: dcrdr = v; return;
            case 0x40064008: if (v & (1u << 24)) restartFlag = false; return; // CHIP_RESET: clear the restart flag
            case 0x40058000:
                if (v & 0x80000000u) { // watchdog trigger: the chip restarts
                    reboots++;
                    xip = true; flashConnected = false; debugen = false; maskints = false;
                    if (restartFlag) { halted = true; appRunning = false; regs[15] = BOOTROM_HALT_PC; }
                    else { halted = false; appRunning = true; }
                }
                return;
            default: return;
        }
    }

    void RP2040SimTarget::RunReset() {
        reboots++;
        restartFlag = false;
        xip = true; flashConnected = false;
        debugen = false; maskints = false; halted = false; haltAfterReads = 0;
        appRunning = true;
    }

    void RP2040SimTarget::rescueReset() {
        rescues++;
        restartFlag = true;
        xip = true; flashConnected = false;
        appRunning = false;
        halted = true; // the boot ROM sees the flag and stops before it boots
        debugen = false; maskints = false;
        memset(regs, 0, sizeof(regs));
        regs[15] = BOOTROM_HALT_PC;
        haltAfterReads = 0;
    }

    /** the core runs from PC: only the ROM flash functions, then it must stop at a bkpt (the return address) */
    void RP2040SimTarget::resume() {
        const uint32_t pc = regs[15];
        const uint32_t r0 = regs[0], r1 = regs[1], r2 = regs[2];
        const uint32_t sp = regs[13];
        if (sp < SRAM_BASE || sp > SRAM_BASE + SRAM_SIZE) violate("ROM call with SP outside SRAM");
        if ((regs[16] & 0x01000000) == 0) violate("ROM call without the Thumb bit in xPSR");
        uint32_t runReads = 1;
        romCalls++;
        switch (pc) {
            case FN_IF: flashConnected = true; break;
            case FN_EX:
                if (!flashConnected) violate("flash_exit_xip before connect_internal_flash");
                xip = false;
                break;
            case FN_RE:
                if (xip) violate("flash_range_erase with XIP on");
                if ((r0 & 4095) || (r1 & 4095)) violate("flash_range_erase: not 4 KB aligned");
                if (r0 + r1 > FLASH_SIZE) violate("flash_range_erase: beyond the flash");
                else memset(flash + r0, 0xFF, r1);
                runReads = 5;
                break;
            case FN_RP:
                if (xip) violate("flash_range_program with XIP on");
                if ((r0 & 255) || (r2 & 255)) violate("flash_range_program: not 256 byte aligned");
                if (r1 < SRAM_BASE || r1 + r2 > SRAM_BASE + SRAM_SIZE) violate("flash_range_program: data not in SRAM");
                else if (r0 + r2 > FLASH_SIZE) violate("flash_range_program: beyond the flash");
                else for (uint32_t i = 0; i < r2; i++) {
                    if (flash[r0 + i] != 0xFF) violate("flash_range_program: page not erased");
                    flash[r0 + i] &= sram[r1 - SRAM_BASE + i];
                }
                runReads = 3;
                break;
            case FN_FC: break;
            case FN_CX: xip = true; break;
            case RP2040::VERIFY_ADDR: {
                // the verify routine of the flasher: it must be in RAM as written, XIP on, then compare
                for (size_t i = 0; i < sizeof(RP2040::VERIFY_CODE) / 2; i++) {
                    const uint8_t* p = sram + (RP2040::VERIFY_ADDR - SRAM_BASE) + i * 2;
                    if ((uint16_t)(p[0] | (p[1] << 8)) != RP2040::VERIFY_CODE[i]) { violate("verify routine: not in RAM"); return; }
                }
                if (!xip) { violate("verify routine with XIP off (the flash is not readable)"); return; }
                if ((r2 & 3) || r0 < XIP_BASE || r0 - XIP_BASE + r2 > FLASH_SIZE || r1 < SRAM_BASE || r1 - SRAM_BASE + r2 > SRAM_SIZE) {
                    violate("verify routine: bad arguments"); return;
                }
                uint32_t res = 0;
                for (uint32_t i = 0; i < r2; i += 4) {
                    if (memcmp(flash + (r0 - XIP_BASE) + i, sram + (r1 - SRAM_BASE) + i, 4) != 0) { res = i + 1; break; }
                }
                regs[0] = res;
                runReads = 2;
                break;
            }
            default:
                // not a ROM function: runs off somewhere (the restart loop, or a wrong address)
                if (pc + 2 <= SRAM_BASE + SRAM_SIZE && pc >= SRAM_BASE && sram[pc - SRAM_BASE] == 0xFE && sram[pc - SRAM_BASE + 1] == 0xE7) return; // b .
                violate("resume at an address that is not a ROM function");
                return;
        }
        // returns to LR: there must be a bkpt
        const uint32_t ret = regs[14] & ~1u;
        regs[15] = ret;
        if (ret < SRAM_BASE || ret + 2 > SRAM_BASE + SRAM_SIZE || sram[ret - SRAM_BASE] != 0x00 || sram[ret - SRAM_BASE + 1] != 0xBE) {
            violate("ROM call returns to an address without a bkpt");
            return;
        }
        if (!debugen) { violate("bkpt with debug off (would fault)"); return; }
        haltAfterReads = runReads; // halts after a few DHCSR reads: the host has to poll
    }

}
}

#endif

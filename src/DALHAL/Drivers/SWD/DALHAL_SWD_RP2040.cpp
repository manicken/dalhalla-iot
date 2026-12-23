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

#include "DALHAL_SWD_RP2040.h"
#if defined(DALHAL_DRIVER_SWD)

#include <Arduino.h> // millis, pinMode, digitalWrite
#include <cstring>

namespace Drivers { // global, as Drivers::UART_Port
namespace SWD {
namespace RP2040 {

    // RAM use on the RP2040 while flashing (the boot ROM halted, nothing else runs)
    static constexpr uint32_t TRAP_ADDR = 0x20000000;   // bkpt: the return address of the ROM calls
    static constexpr uint32_t LOOP_ADDR = 0x20000004;   // b . : where core 0 waits for the watchdog restart
    static constexpr uint32_t BUF_ADDR = 0x20010000;    // the data for flash_range_program
    static constexpr uint32_t BUF_SIZE = 0x10000;       // 64 KB
    static constexpr uint32_t STACK_TOP = 0x20041F00;   // the stack of the ROM calls (SRAM5)
    static constexpr uint32_t STEP_BYTES = 1024;        // bytes over SWD per Step()
    // registers
    static constexpr uint32_t PSM_WDSEL = 0x40010008;
    static constexpr uint32_t WATCHDOG_CTRL = 0x40058000;
    static constexpr uint32_t WATCHDOG_SCRATCH4 = 0x4005801C;
    static constexpr uint32_t CHIP_RESET = 0x40064008;  // VREG_AND_CHIP_RESET: PSM_RESTART_FLAG (bit 24, write 1 to clear)
    // ROM table codes (two characters)
    static constexpr uint16_t rom(char a, char b) { return (uint16_t)((uint8_t)a | ((uint8_t)b << 8)); }

    // ------------------------------------------------------------------------------------------------ probe

    ProbeResult Probe(Dap& dap) {
        ProbeResult r;
        r.ack = dap.Connect(TARGETSEL_CORE0, r.dpidr0);
        if (r.ack != Ack::OK) { r.error = "core 0 DP: no answer (wiring, power, or not an RP2040)"; return r; }
        r.ack = dap.PowerUp();
        if (r.ack == Ack::OK) r.ack = dap.MemInit();
        if (r.ack == Ack::OK) r.ack = dap.Read32(SYSINFO_CHIP_ID, r.chipId);
        if (r.ack == Ack::OK) r.ack = dap.Read32(CPUID, r.cpuid);
        if (r.ack == Ack::OK) r.ack = dap.IsHalted(r.halted);
        if (r.ack != Ack::OK) { r.error = dap.LastError(); return r; }
        if (dap.Connect(TARGETSEL_CORE1, r.dpidr1) != Ack::OK) r.dpidr1 = 0; // reported as 0
        return r;
    }

    // ------------------------------------------------------------------------------------------------ image

    static uint32_t le32(const uint8_t* p) {
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    }

    uint32_t ImageReader::fileRead(uint8_t* out, uint32_t n) {
#if defined(DALHAL_BACKEND_PC)
        return f ? (uint32_t)fread(out, 1, n, f) : 0;
#else
        return (uint32_t)f.read(out, n);
#endif
    }

    void ImageReader::Close() {
#if defined(DALHAL_BACKEND_PC)
        if (f) fclose(f);
        f = nullptr;
#else
        if (isOpen) f.close();
#endif
        isOpen = false;
    }

    bool ImageReader::Open(const char* path) {
        Close();
        error = "";
        uf2 = false;
        size = produced = blockPos = blockLen = blocksTotal = 0;
        uint32_t fileSize = 0;
#if defined(DALHAL_BACKEND_PC)
        f = fopen(path[0] == '/' ? path + 1 : path, "rb"); // the sim runs in the folder that holds the LittleFS files
        if (f == nullptr) { error = "file not found"; return false; }
        fseek(f, 0, SEEK_END);
        fileSize = (uint32_t)ftell(f);
        fseek(f, 0, SEEK_SET);
#else
        f = LittleFS.open(path, "r");
        if (!f) { error = "file not found"; return false; }
        fileSize = (uint32_t)f.size();
#endif
        isOpen = true;
        if (fileSize == 0) { error = "the file is empty"; return false; }
        const uint32_t first = fileRead(block, sizeof(block));
        if (first >= 512 && le32(block) == 0x0A324655 && le32(block + 4) == 0x9E5D5157) {
            uf2 = true;
            if (fileSize % 512 != 0) { error = "uf2: the size is not a multiple of 512"; return false; }
            blocksTotal = fileSize / 512;
            size = blocksTotal * 256;
            // the first block is in block[] already
            if (le32(block + 16) != 256) { error = "uf2: payload size is not 256"; return false; }
            if (le32(block + 12) != XIP_BASE) { error = "uf2: does not start at 0x10000000 (flash)"; return false; }
            blockPos = 32;
            blockLen = 32 + 256;
        } else {
            size = fileSize;
            blockPos = 0;
            blockLen = first; // the first bytes of the .bin are served from block[]
        }
        if (size > FLASH_MAX) { error = "the image is larger than 16 MB"; return false; }
        return true;
    }

    bool ImageReader::nextUf2Block() {
        if (fileRead(block, 512) != 512) return false; // the end
        if (le32(block) != 0x0A324655 || le32(block + 4) != 0x9E5D5157 || le32(block + 508) != 0x0AB16F30) {
            error = "uf2: a block has a wrong magic"; return false;
        }
        if (le32(block + 16) != 256) { error = "uf2: payload size is not 256"; return false; }
        if (le32(block + 12) != XIP_BASE + produced) { error = "uf2: the blocks are not contiguous"; return false; }
        blockPos = 32;
        blockLen = 32 + 256;
        return true;
    }

    uint32_t ImageReader::Read(uint8_t* out, uint32_t n) {
        if (!isOpen || error[0] != '\0') return 0;
        if (n > size - produced) n = size - produced;
        uint32_t got = 0;
        while (got < n) {
            if (blockPos < blockLen) {
                uint32_t k = blockLen - blockPos;
                if (k > n - got) k = n - got;
                memcpy(out + got, block + blockPos, k);
                blockPos += k; got += k; produced += k;
                continue;
            }
            if (uf2) {
                if (!nextUf2Block()) break;
                continue;
            }
            const uint32_t k = fileRead(out + got, n - got);
            if (k == 0) { error = "the file is shorter than its size"; break; }
            got += k; produced += k;
        }
        return got;
    }

    // ------------------------------------------------------------------------------------------------ flasher

    const char* Flasher::StateToString(State s) {
        switch (s) {
            case State::Idle: return "idle";
            case State::Rescue: return "rescue reset";
            case State::Connect: return "connect";
            case State::Prepare: return "prepare";
            case State::Erase: return "erase";
            case State::Program: return "program";
            case State::Finish: return "finish";
            case State::Verify: return "verify";
            case State::Restart: return "restart";
            case State::Done: return "done";
            case State::Failed: return "failed";
        }
        return "?";
    }

    void Flasher::trackPhase() {
        const uint32_t now = millis();
        if (state != curPhase) {
            timing.phaseMs[(uint8_t)curPhase] += now - phaseStartMs;
            curPhase = state;
            phaseStartMs = now;
        }
        timing.cycles = dap.Cycles() - cycles0;
        timing.waits = dap.Waits() - waits0;
    }

    void Flasher::fail(const char* why) {
        error = why;
        state = State::Failed;
        trackPhase();
        elapsedMs = millis() - startMs;
        reader.Close();
        callFn = 0;
    }

    void Flasher::Abort(const char* why) { if (Busy()) fail(why); }

    uint32_t Flasher::ElapsedMs() const { return Busy() ? (uint32_t)(millis() - startMs) : elapsedMs; }

    bool Flasher::ack(Ack a, const char* what) {
        if (a == Ack::OK) return true;
        static char msg[96];
        snprintf(msg, sizeof(msg), "%s: %s (%s)", what, AckToString(a), dap.LastError());
        fail(msg);
        return false;
    }

    bool Flasher::Start(const char* imagePath, int runPinNr) {
        if (Busy()) { error = "busy"; return false; }
        strncpy(path, imagePath, sizeof(path) - 1);
        path[sizeof(path) - 1] = '\0';
        runPin = runPinNr;
        startMs = millis();
        elapsedMs = 0;
        waitUntilMs = 0;
        done = bufFill = bufFlashOff = 0;
        imageEnd = false;
        progStep = 0;
        needReconnect = false;
        chunkOff = chunkLen = 0;
        callFn = 0;
        prepStep = finishStep = 0;
        tries = 0;
        rescued = false;
        timing = {};
        curPhase = State::Rescue;
        phaseStartMs = startMs;
        cycles0 = dap.Cycles();
        waits0 = dap.Waits();
        if (!reader.Open(path)) { fail(reader.Error()); return false; }
        eraseLen = (reader.Size() + 4095u) & ~4095u;
        error = "";
        state = State::Rescue;
        return true;
    }

    bool Flasher::lookupRom() {
        uint32_t v = 0;
        if (!ack(dap.Read32(0x14, v), "ROM table pointer")) return false;
        const uint32_t table = v & 0xFFFF; // a u16 pointer: only 2-byte aligned (MEM-AP word reads ignore TAR[1:0])
        // the table: pairs of u16 (code, function), read as halves of aligned words
        uint32_t wordAddr = 0xFFFFFFFF, word = 0;
        auto read16 = [&](uint32_t addr, uint32_t& out) -> bool {
            if ((addr & ~3u) != wordAddr) {
                if (!ack(dap.Read32(addr & ~3u, word), "ROM table")) return false;
                wordAddr = addr & ~3u;
            }
            out = (addr & 2) ? (word >> 16) : (word & 0xFFFF);
            return true;
        };
        for (uint32_t i = 0; i < 128; i++) {
            uint32_t code = 0, fn = 0;
            if (!read16(table + i * 4, code)) return false;
            if (code == 0) break;
            if (!read16(table + i * 4 + 2, fn)) return false;
            if (code == rom('I', 'F')) fnConnect = fn;
            else if (code == rom('E', 'X')) fnExitXip = fn;
            else if (code == rom('R', 'E')) fnErase = fn;
            else if (code == rom('R', 'P')) fnProgram = fn;
            else if (code == rom('F', 'C')) fnFlush = fn;
            else if (code == rom('C', 'X')) fnEnterXip = fn;
        }
        if (!fnConnect || !fnExitXip || !fnErase || !fnProgram || !fnFlush || !fnEnterXip) {
            fail("ROM table: a flash function is missing (not an RP2040 boot ROM?)");
            return false;
        }
        return true;
    }

    bool Flasher::startCall(uint32_t fn, uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3, uint32_t timeoutMs) {
        const uint32_t regs[4] = { r0, r1, r2, r3 };
        for (uint8_t i = 0; i < 4; i++) if (!ack(dap.WriteReg(i, regs[i]), "ROM call: register")) return false;
        if (!ack(dap.WriteReg(REG_SP, STACK_TOP), "ROM call: SP")) return false;
        if (!ack(dap.WriteReg(REG_LR, TRAP_ADDR | 1), "ROM call: LR")) return false;
        if (!ack(dap.WriteReg(REG_PC, fn & ~1u), "ROM call: PC")) return false;
        if (!ack(dap.WriteReg(REG_XPSR, 0x01000000), "ROM call: xPSR")) return false; // Thumb
        if (!ack(dap.Resume(true), "ROM call: resume")) return false;
        callFn = fn;
        callStartMs = millis();
        callTimeoutMs = timeoutMs;
        return true;
    }

    int Flasher::pollCall() {
        bool halted = false;
        if (!ack(dap.IsHalted(halted), "ROM call: DHCSR")) return -1;
        if (!halted) {
            if ((uint32_t)(millis() - callStartMs) > callTimeoutMs) {
                dap.Halt();
                fail("ROM call: no return within the timeout");
                return -1;
            }
            return 0;
        }
        uint32_t pc = 0;
        if (!ack(dap.ReadReg(REG_PC, pc), "ROM call: PC")) return -1;
        if (pc != TRAP_ADDR) {
            static char msg[64];
            snprintf(msg, sizeof(msg), "ROM call: stopped at 0x%08X (a fault?)", (unsigned)pc);
            fail(msg);
            return -1;
        }
        callFn = 0;
        return 1;
    }

    bool Flasher::stepProgram() {
        if (callFn != 0) {
            const int r = pollCall();
            if (r <= 0) return r == 0;
            if (progStep == 1) { progStep = 2; return startCall(fnExitXip, 0, 0, 0, 0, 1000); }
            if (progStep == 2) { progStep = 3; return startCall(fnProgram, bufFlashOff, BUF_ADDR, chunkLen, 0, 10000); }
            // flash_range_program returned: flush, XIP on and verify this buffer
            progStep = 0;
            chunkOff = bufFlashOff;
            bufFlashOff += chunkLen;
            bufFill = 0;
            state = State::Finish;
            finishStep = 0;
            return true;
        }
        if (!imageEnd && bufFill < BUF_SIZE) {
            uint8_t buf[STEP_BYTES];
            const uint32_t tf = millis();
            uint32_t n = reader.Read(buf, STEP_BYTES);
            timing.fileMs += millis() - tf;
            if (reader.Error()[0] != '\0') { fail(reader.Error()); return false; }
            if (n == 0) {
                imageEnd = true;
            } else {
                const uint32_t n4 = (n + 3u) & ~3u;
                for (uint32_t i = n; i < n4; i++) buf[i] = 0xFF;
                const uint32_t td = millis(), cd = dap.Cycles();
                if (!ack(dap.WriteBlock(BUF_ADDR + bufFill, buf, n4), "write to RAM")) return false;
                timing.dataMs += millis() - td;
                timing.dataCycles += dap.Cycles() - cd;
                bufFill += n4;
                done += n;
                if (done >= reader.Size()) imageEnd = true;
                if (bufFill < BUF_SIZE && !imageEnd) return true;
            }
        }
        if (bufFill == 0) { state = State::Restart; tries = 0; return true; } // all written and verified
        // pad the buffer to a whole flash page (256 bytes) with the erased value
        const uint32_t padded = (bufFill + 255u) & ~255u;
        if (padded > bufFill) {
            uint8_t ff[256];
            memset(ff, 0xFF, sizeof(ff));
            if (!ack(dap.WriteBlock(BUF_ADDR + bufFill, ff, padded - bufFill), "write to RAM")) return false;
        }
        chunkLen = padded;
        if (needReconnect) { // the previous buffer left the flash in XIP mode
            needReconnect = false;
            progStep = 1;
            return startCall(fnConnect, 0, 0, 0, 0, 1000);
        }
        progStep = 3;
        return startCall(fnProgram, bufFlashOff, BUF_ADDR, chunkLen, 0, 10000);
    }

    /** the verify routine on the RP2040 compares the flash of this buffer with the RAM buffer */
    bool Flasher::stepVerify() {
        if (callFn == 0) return startCall(VERIFY_ADDR | 1, XIP_BASE + chunkOff, BUF_ADDR, chunkLen, 0, 5000);
        const int r = pollCall();
        if (r <= 0) return r == 0;
        uint32_t res = 0;
        if (!ack(dap.ReadReg(0, res), "verify: result")) return false;
        if (res != 0) {
            static char msg[64];
            snprintf(msg, sizeof(msg), "verify: the flash differs at offset 0x%06X", (unsigned)(chunkOff + res - 1));
            fail(msg);
            return false;
        }
        if (imageEnd) { state = State::Restart; tries = 0; }
        else { needReconnect = true; state = State::Program; }
        return true;
    }

    bool Flasher::restart() {
        // the restart flag of the rescue reset makes the boot ROM stop again: cleared first
        dap.Write32(CHIP_RESET, 1u << 24);
        if (runPin >= 0) {
            if (tries == 0) { // RUN resets everything, the debug state too
                pinMode(runPin, OUTPUT);
                digitalWrite(runPin, LOW);
                waitUntilMs = millis() + 50;
                tries = 1;
                return true;
            }
            if ((int32_t)(millis() - waitUntilMs) < 0) return true;
            pinMode(runPin, INPUT); // released: the pull-up of RUN
        } else {
            // core 0 waits in a loop, the watchdog resets everything but the oscillators
            static const uint8_t loop[] = { 0xFE, 0xE7, 0xFE, 0xE7 }; // b .
            dap.WriteBlock(LOOP_ADDR, loop, 4);
            dap.WriteReg(REG_PC, LOOP_ADDR);
            dap.Write32(WATCHDOG_SCRATCH4, 0); // no boot ROM jump target
            dap.Write32(PSM_WDSEL, 0x1FFFC);
            dap.Write32(DHCSR, DHCSR_DBGKEY); // debug off: runs
            dap.Write32(WATCHDOG_CTRL, 0x80000000); // TRIGGER (the answer may get lost in the reset)
        }
        state = State::Done;
        elapsedMs = millis() - startMs;
        reader.Close();
        return true;
    }

    void Flasher::ReleaseAfterFailure() {
        if (!rescued) return; // nothing was changed on the RP2040
        rescued = false;
        uint32_t dpidr = 0;
        if (dap.Connect(TARGETSEL_RESCUE, dpidr) == Ack::OK) dap.DpWrite(DP_CTRLSTAT, 0); // never left held in reset
        if (dap.Connect(TARGETSEL_CORE0, dpidr) != Ack::OK || dap.PowerUp() != Ack::OK || dap.MemInit() != Ack::OK) {
            if (runPin < 0) return; // only RUN is left
        } else {
            dap.Halt();
            dap.Write32(CHIP_RESET, 1u << 24); // the boot ROM must boot the flash, not stop again
        }
        if (runPin >= 0) {
            pinMode(runPin, OUTPUT);
            digitalWrite(runPin, LOW);
            delay(20);
            pinMode(runPin, INPUT);
            return;
        }
        static const uint8_t loop[] = { 0xFE, 0xE7, 0xFE, 0xE7 }; // b .
        dap.WriteBlock(LOOP_ADDR, loop, 4);
        dap.WriteReg(REG_PC, LOOP_ADDR);
        dap.Write32(WATCHDOG_SCRATCH4, 0);
        dap.Write32(PSM_WDSEL, 0x1FFFC);
        dap.Write32(DHCSR, DHCSR_DBGKEY);
        dap.Write32(WATCHDOG_CTRL, 0x80000000);
    }

    bool Flasher::Step() {
        if (!Busy()) return false;
        const bool r = stepInner();
        trackPhase();
        return r;
    }

    bool Flasher::stepInner() {
        if (waitUntilMs != 0 && state != State::Restart) {
            if ((int32_t)(millis() - waitUntilMs) < 0) return true;
            waitUntilMs = 0;
        }
        switch (state) {
            case State::Rescue: {
                uint32_t dpidr = 0;
                if (!ack(dap.Connect(TARGETSEL_RESCUE, dpidr), "rescue DP (SWD wiring?)")) return false;
                // CDBGPWRUPREQ holds the chip in reset; clearing it releases the reset, the boot ROM then sees the
                // flag and halts core 0 (as OpenOCD rp2040.cfg RESCUE)
                rescued = true; // from here a failure must release the RP2040 (ReleaseAfterFailure)
                if (!ack(dap.DpWrite(DP_CTRLSTAT, 0x10000000), "rescue DP: reset request")) return false;
                uint32_t cs = 0;
                dap.DpRead(DP_CTRLSTAT, cs); // some time in reset
                if (!ack(dap.DpWrite(DP_CTRLSTAT, 0), "rescue DP: release the reset")) return false;
                waitUntilMs = millis() + 50;
                state = State::Connect;
                tries = 0;
                return true;
            }
            case State::Connect: {
                uint32_t dpidr = 0;
                bool halted = false;
                Ack a = dap.Connect(TARGETSEL_CORE0, dpidr);
                if (a == Ack::OK) a = dap.PowerUp();
                if (a == Ack::OK) a = dap.MemInit();
                if (a == Ack::OK) a = dap.Halt();
                if (a == Ack::OK) a = dap.IsHalted(halted);
                if (a == Ack::OK && halted) { state = State::Prepare; prepStep = 0; return true; }
                if (++tries >= 20) {
                    if (a != Ack::OK) return ack(a, "core 0 after the rescue reset");
                    fail("core 0 does not halt");
                    return false;
                }
                waitUntilMs = millis() + 10;
                return true;
            }
            case State::Prepare: {
                if (callFn != 0) {
                    const int r = pollCall();
                    if (r <= 0) return r == 0;
                    prepStep++;
                }
                if (prepStep == 0) {
                    if (!lookupRom()) return false;
                    static const uint8_t bkpt[] = { 0x00, 0xBE, 0x00, 0xBE }; // bkpt #0
                    if (!ack(dap.WriteBlock(TRAP_ADDR, bkpt, 4), "write the breakpoint")) return false;
                    uint8_t code[sizeof(VERIFY_CODE)];
                    for (size_t i = 0; i < sizeof(VERIFY_CODE) / 2; i++) { code[i * 2] = (uint8_t)VERIFY_CODE[i]; code[i * 2 + 1] = (uint8_t)(VERIFY_CODE[i] >> 8); }
                    if (!ack(dap.WriteBlock(VERIFY_ADDR, code, sizeof(code)), "write the verify routine")) return false;
                    return startCall(fnConnect, 0, 0, 0, 0, 1000);
                }
                if (prepStep == 1) return startCall(fnExitXip, 0, 0, 0, 0, 1000);
                state = State::Erase;
                // 64 KB blocks (0xD8), up to about 2 s per block on slow flash chips
                return startCall(fnErase, 0, eraseLen, 1u << 16, 0xD8, 5000 + (eraseLen / 65536 + 1) * 2000);
            }
            case State::Erase: {
                const int r = pollCall();
                if (r <= 0) return r == 0;
                state = State::Program;
                return true;
            }
            case State::Program:
                return stepProgram();
            case State::Finish: {
                if (callFn != 0) {
                    const int r = pollCall();
                    if (r <= 0) return r == 0;
                    finishStep++;
                }
                if (finishStep == 0) return startCall(fnFlush, 0, 0, 0, 0, 1000);
                if (finishStep == 1) return startCall(fnEnterXip, 0, 0, 0, 0, 1000);
                state = State::Verify; // the flash is readable again (XIP): compare it with the RAM buffer
                return true;
            }
            case State::Verify:
                return stepVerify();
            case State::Restart:
                return restart();
            default:
                return false;
        }
    }

}
}
}

#endif

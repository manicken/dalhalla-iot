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
  RP2040 over SWD: probe (read the IDs without stopping it) and flash a firmware image (.bin or .uf2 from LittleFS).
  The flash is written by the boot ROM of the RP2040 itself, nothing has to run on it, so a broken firmware can
  always be replaced:
    1. rescue reset (the rescue DP): the chip resets and the boot ROM halts core 0 before it starts anything
       (no app, no watchdog, no DMA)
    2. core 0 is halted, a breakpoint instruction is put in RAM as the return address
    3. the ROM functions are looked up in the ROM table and called one by one (registers set, core resumed until it
       stops at the breakpoint): connect_internal_flash, flash_exit_xip, flash_range_erase,
       flash_range_program per RAM buffer, flash_flush_cache, flash_enter_cmd_xip
    4. verified per RAM buffer on the RP2040 itself: a small routine in RAM compares the flash (XIP) with the buffer
       it was programmed from (VERIFY_CODE), only the result goes over SWD
    5. restart: RUN low (runpin) or the watchdog
  Flasher::Step() does a bounded piece of work per call (about 1 KB over SWD), so it runs from a device loop().
*/

#pragma once

#include <cstdint>
#include <System/Platform/Platform.h>

#include "DALHAL_SWD.h"
#if defined(DALHAL_DRIVER_SWD)

#if defined(DALHAL_BACKEND_PC)
#include <cstdio>
#else
#include <LittleFS.h>
#endif

namespace Drivers { // global, as Drivers::UART_Port
namespace SWD {
namespace RP2040 {

    constexpr uint32_t TARGETSEL_CORE0 = 0x01002927;
    constexpr uint32_t TARGETSEL_CORE1 = 0x11002927;
    constexpr uint32_t TARGETSEL_RESCUE = 0xF1002927;
    constexpr uint32_t SYSINFO_CHIP_ID = 0x40000000;
    constexpr uint32_t XIP_BASE = 0x10000000;
    constexpr uint32_t FLASH_MAX = 16u * 1024 * 1024;

    /** the verify runs on the RP2040: this Thumb routine in RAM compares the flash (through XIP) with the RAM buffer
        it was programmed from, r0 = flash address, r1 = RAM address, r2 = bytes (a multiple of 4);
        returns r0 = 0 when equal, else the offset of the first differing word + 1. Called as the ROM functions. */
    constexpr uint32_t VERIFY_ADDR = 0x20000010;
    constexpr uint16_t VERIFY_CODE[] = {
        0x2300, //       movs r3, #0
        0x4293, // loop: cmp  r3, r2
        0xD008, //       beq  equal
        0x58C4, //       ldr  r4, [r0, r3]
        0x58CD, //       ldr  r5, [r1, r3]
        0x42AC, //       cmp  r4, r5
        0xD101, //       bne  diff
        0x3304, //       adds r3, #4
        0xE7F7, //       b    loop
        0x3301, // diff: adds r3, #1
        0x0018, //       movs r0, r3
        0x4770, //       bx   lr
        0x2000, // equal: movs r0, #0
        0x4770, //       bx   lr
    };

    struct ProbeResult {
        Ack ack = Ack::NoResponse;
        const char* error = "";
        uint32_t dpidr0 = 0, dpidr1 = 0, chipId = 0, cpuid = 0;
        bool halted = false;
    };
    /** reads DPIDR of both cores, CHIP_ID and CPUID; the RP2040 keeps running */
    ProbeResult Probe(Dap& dap);

    /** the image bytes of a .bin (as is) or a .uf2 (the payloads, must be contiguous from 0x10000000) */
    class ImageReader {
    public:
        ~ImageReader() { Close(); }
        /** false: error() says why */
        bool Open(const char* path);
        void Close();
        /** the image size in bytes (from the file size, or block count x 256 for a .uf2) */
        uint32_t Size() const { return size; }
        bool IsUf2() const { return uf2; }
        /** the next bytes of the image; returns the count, 0 at the end or on an error */
        uint32_t Read(uint8_t* out, uint32_t n);
        const char* Error() const { return error; }

    private:
#if defined(DALHAL_BACKEND_PC)
        FILE* f = nullptr;
#else
        File f;
#endif
        bool isOpen = false;
        bool uf2 = false;
        uint32_t size = 0;
        uint32_t produced = 0;
        uint8_t block[512];
        uint32_t blockPos = 0, blockLen = 0; // the payload of the current .uf2 block not read yet
        uint32_t blocksTotal = 0;
        const char* error = "";
        uint32_t fileRead(uint8_t* out, uint32_t n);
        bool nextUf2Block();
    };

    class Flasher {
    public:
        enum class State : uint8_t {
            Idle, Rescue, Connect, Prepare, Erase, Program, Finish, Verify, Restart, Done, Failed
        };
        explicit Flasher(Dap& dap) : dap(dap) {}

        /** where the time of the last flash update went */
        struct Timing {
            uint32_t phaseMs[11];  // per State (wall time, the loop gaps included)
            uint32_t fileMs;       // reading the image file on the ESP32
            uint32_t dataMs;       // the data blocks over SWD (to RAM, the read back)
            uint32_t dataCycles;   // their SWD clock cycles: dataCycles / dataMs = the real SWD clock in kHz
            uint32_t cycles;       // all SWD clock cycles
            uint32_t waits;        // WAIT answers of the RP2040 (transfers done again)
        };
        const Timing& GetTiming() const { return timing; }

        /** opens the image and starts; runPin >= 0 is pulsed low at the end (else the watchdog restarts it) */
        bool Start(const char* path, int runPin);
        /** a bounded piece of work; true while it runs */
        bool Step();
        void Abort(const char* why);
        /** after a failure: lets the RP2040 start what is in its flash (RUN or the watchdog), blocks about 20 ms */
        void ReleaseAfterFailure();

        State GetState() const { return state; }
        static const char* StateToString(State s);
        bool Busy() const { return state != State::Idle && state != State::Done && state != State::Failed; }
        const char* Error() const { return error; }
        const char* Path() const { return path; }
        uint32_t ImageSize() const { return reader.Size(); }
        /** bytes programmed / verified */
        uint32_t Done() const { return done; }
        uint32_t ElapsedMs() const;

    private:
        Dap& dap;
        ImageReader reader;
        State state = State::Idle;
        const char* error = "";
        char path[64] = {};
        int runPin = -1;
        uint32_t startMs = 0, elapsedMs = 0, waitUntilMs = 0, stepStartMs = 0;
        uint8_t tries = 0;
        bool rescued = false;     // the rescue reset was done: the boot ROM holds the RP2040
        // the ROM functions
        uint32_t fnConnect = 0, fnExitXip = 0, fnErase = 0, fnProgram = 0, fnFlush = 0, fnEnterXip = 0;
        // the ROM call in progress (0 = none)
        uint32_t callFn = 0, callStartMs = 0, callTimeoutMs = 0;
        uint8_t prepStep = 0, finishStep = 0;
        uint32_t eraseLen = 0;
        uint32_t done = 0;        // bytes of the image programmed (Program) or compared (Verify)
        uint32_t bufFill = 0;     // bytes in the RAM buffer of the RP2040
        uint32_t bufFlashOff = 0; // the flash offset of the buffer
        bool imageEnd = false;
        // per RAM buffer: program, then flush + XIP on (Finish), then the verify routine (Verify); before the next
        // buffer the flash is connected and taken out of XIP again
        uint8_t progStep = 0;     // the pending call of Program: 1 connect, 2 exit XIP, 3 program
        bool needReconnect = false;
        uint32_t chunkOff = 0, chunkLen = 0; // the buffer being programmed / verified

        Timing timing = {};
        State curPhase = State::Idle;
        uint32_t phaseStartMs = 0, cycles0 = 0, waits0 = 0;
        /** adds the time to the phase that ended (call after every state change) */
        void trackPhase();
        bool stepInner();

        void fail(const char* why);
        bool ack(Ack a, const char* what);
        bool lookupRom();
        bool startCall(uint32_t fn, uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3, uint32_t timeoutMs);
        /** 1 = returned, 0 = still running, -1 = failed */
        int pollCall();
        bool stepProgram();
        bool stepVerify();
        bool restart();
    };

}
}
}

#endif

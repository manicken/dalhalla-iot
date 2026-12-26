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
  SWD host, bit-banged on two GPIOs (ARM ADIv5.2, SWD protocol version 2 with multidrop).
  - Port: the wire level (clock cycles, requests, ACK, data with parity, line reset, dormant/SWD switching,
    TARGETSEL for multidrop targets like the RP2040)
  - Dap:  DP and MEM-AP registers, target memory (word and block, the TAR 1 KB wrap is handled), and the
    Cortex-M debug registers (halt, resume, core registers)
  pc_sim has no pins: a SimTarget (DALHAL_SWD_SimTarget.h) answers the clock cycles instead.
  The host sets SWDIO while SWCLK is low and the target samples on the rising edge; the host samples SWDIO while
  SWCLK is low (the target changes it after the rising edge), as CMSIS-DAP does.
*/

#pragma once

#include <cstdint>
#include <System/Platform/Platform.h> // DALHAL_BACKEND_PC

#if defined(DALHAL_BACKEND_ESPIDF) || defined(DALHAL_BACKEND_PC) || defined(DALHAL_PLATFORM_TEENSY4)
#define DALHAL_DRIVER_SWD
#endif

#if defined(DALHAL_DRIVER_SWD)

#ifndef DALHAL_SWD_HALF_PERIOD_NS
/** half a SWCLK period (a busy wait on the CPU cycle counter, plus the register accesses): 250 ns gives about
    1.5 MHz on an ESP32, fine for some cm of wire; raise it when the wires are long */
#define DALHAL_SWD_HALF_PERIOD_NS 250
#endif

namespace Drivers { // global, as Drivers::UART_Port
namespace SWD {

    enum class Ack : uint8_t {
        OK = 1,
        WAIT = 2,
        FAULT = 4,
        NoResponse = 7,     // the line stayed high: no target selected, not powered, or not connected
        Parity = 0x10,      // the data of a read had a wrong parity
        Protocol = 0x20,    // any other ACK value
    };
    const char* AckToString(Ack a);

    /** pc_sim: the other end of the wire, one call per clock cycle */
    class SimTarget {
    public:
        virtual ~SimTarget() {}
        /** hostDrives: the host drives SWDIO with hostBit this cycle; returns the level the host samples */
        virtual bool Cycle(bool hostDrives, bool hostBit) = 0;
    };

    // DP registers (address bits A[3:2])
    constexpr uint8_t DP_DPIDR = 0x0;      // read
    constexpr uint8_t DP_ABORT = 0x0;      // write
    constexpr uint8_t DP_CTRLSTAT = 0x4;   // DPBANKSEL 0
    constexpr uint8_t DP_SELECT = 0x8;     // write
    constexpr uint8_t DP_RDBUFF = 0xC;     // read
    constexpr uint8_t DP_TARGETSEL = 0xC;  // write, multidrop
    // MEM-AP registers
    constexpr uint8_t AP_CSW = 0x00;
    constexpr uint8_t AP_TAR = 0x04;
    constexpr uint8_t AP_DRW = 0x0C;
    constexpr uint8_t AP_IDR = 0xFC;

    /** the request byte: start, APnDP, RnW, A[3:2], parity, stop, park */
    uint8_t Request(bool ap, bool read, uint8_t addr);

    class Port {
    public:
        /** the pins: SWCLK output, SWDIO in/out; both are left as inputs by End() */
        void Begin(int swclkPin, int swdioPin, uint32_t halfPeriodNs = DALHAL_SWD_HALF_PERIOD_NS);
        void End();
        bool IsOpen() const { return open; }
#if defined(DALHAL_BACKEND_PC)
        void SetSimTarget(SimTarget* t) { sim = t; }
#endif

        /** host driven bits, LSB first of each byte */
        void Sequence(const uint8_t* data, uint32_t bits);
        /** SWDIO high for n cycles */
        void High(uint32_t cycles);
        /** SWDIO low for n cycles (idle) */
        void Idle(uint32_t cycles);
        /** at least 50 cycles high, then idle: resets the SWD interface of the target */
        void LineReset();
        /** any state (JTAG, SWD, dormant) -> dormant -> SWD, then a line reset (ADIv5.2 B5.3) */
        void ToSwd();
        /** one transfer; data is written (write) or read (read); WAIT/FAULT are returned, not retried here */
        Ack Transfer(uint8_t request, uint32_t& data);
        /** a write the target does not acknowledge: TARGETSEL */
        void WriteNoAck(uint8_t request, uint32_t data);

        uint32_t Cycles() const { return cycles; }

    private:
        int clk = -1;
        int dio = -1;
        uint32_t halfTicks = 0;        // CPU cycles of half a SWCLK period
        bool open = false;
        bool driving = false;
        uint32_t cycles = 0;
#if defined(DALHAL_BACKEND_PC)
        SimTarget* sim = nullptr;
#endif
        void drive(bool on);
        bool cycle(bool hostDrives, bool bit);
    };

    class Dap {
    public:
        explicit Dap(Port& port) : port(port) {}

        /** wakes the SWD port, selects a multidrop target (targetsel 0 = none: a single drop target) and reads
            DPIDR, the first access after a line reset */
        Ack Connect(uint32_t targetsel, uint32_t& dpidr);
        /** clears the sticky errors and asks for debug and system power (CTRL/STAT), waits for the ACKs */
        Ack PowerUp();
        /** CSW: 32-bit accesses, address auto increment */
        Ack MemInit();

        Ack DpRead(uint8_t addr, uint32_t& v);
        Ack DpWrite(uint8_t addr, uint32_t v);
        Ack ApRead(uint8_t addr, uint32_t& v);
        Ack ApWrite(uint8_t addr, uint32_t v);

        Ack Read32(uint32_t addr, uint32_t& v);
        Ack Write32(uint32_t addr, uint32_t v);
        /** n bytes (a multiple of 4, little endian) from data to addr */
        Ack WriteBlock(uint32_t addr, const uint8_t* data, uint32_t n);
        /** n bytes (a multiple of 4) from addr to out */
        Ack ReadBlock(uint32_t addr, uint8_t* out, uint32_t n);

        // Cortex-M debug
        Ack Halt();
        Ack IsHalted(bool& halted);
        /** resume; maskInts keeps the interrupts off while the core runs (set while halted) */
        Ack Resume(bool maskInts);
        Ack ReadReg(uint8_t reg, uint32_t& v);
        Ack WriteReg(uint8_t reg, uint32_t v);

        /** after a FAULT: clears the sticky error flags (ABORT) */
        void ClearErrors();
        /** the last failure, for the log ("AP write TAR: FAULT") */
        const char* LastError() const { return lastError; }
        /** the clock cycles of the port, and the WAIT answers (each one is a transfer done again) */
        uint32_t Cycles() const { return port.Cycles(); }
        uint32_t Waits() const { return waits; }

    private:
        Port& port;
        uint32_t waits = 0;
        uint32_t select = 0xFFFFFFFF; // the SELECT register as written last (unknown after a connect)
        const char* lastError = "";
        Ack xfer(bool ap, bool read, uint8_t addr, uint32_t& data, const char* what);
        Ack selectAp(uint8_t addr);
        Ack waitRegReady();
    };

    // Cortex-M debug registers
    constexpr uint32_t DHCSR = 0xE000EDF0;
    constexpr uint32_t DCRSR = 0xE000EDF4;
    constexpr uint32_t DCRDR = 0xE000EDF8;
    constexpr uint32_t DEMCR = 0xE000EDFC;
    constexpr uint32_t CPUID = 0xE000ED00;
    constexpr uint32_t DHCSR_DBGKEY = 0xA05F0000;
    constexpr uint32_t DHCSR_C_DEBUGEN = 1u << 0;
    constexpr uint32_t DHCSR_C_HALT = 1u << 1;
    constexpr uint32_t DHCSR_C_MASKINTS = 1u << 3;
    constexpr uint32_t DHCSR_S_REGRDY = 1u << 16;
    constexpr uint32_t DHCSR_S_HALT = 1u << 17;
    // core register numbers (DCRSR REGSEL)
    constexpr uint8_t REG_SP = 13;
    constexpr uint8_t REG_LR = 14;
    constexpr uint8_t REG_PC = 15;
    constexpr uint8_t REG_XPSR = 16;

}
}

#endif

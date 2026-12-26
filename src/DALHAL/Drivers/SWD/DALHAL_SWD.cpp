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

#include "DALHAL_SWD.h"
#if defined(DALHAL_DRIVER_SWD)

#include <Arduino.h> // pinMode

#if defined(DALHAL_BACKEND_ESPIDF)
// the clock loop uses the registers directly (gpio_ll, inline): gpio_set_level/gpio_config per bit and per
// turnaround made a flash update about ten times slower
#include <driver/gpio.h>
#include <hal/gpio_ll.h>
#include <soc/gpio_struct.h>
#include <esp_cpu.h>
#include <esp_rom_sys.h>
#endif
#if defined(DALHAL_PLATFORM_TEENSY4)
// Teensy 4: the pins are on the fast GPIO6-9 (set/clear/input registers), SWDIO direction via GDIR, the waits on
// the DWT cycle counter (enabled by the core at startup)
#include <core_pins.h>
#endif

namespace Drivers { // global, as Drivers::UART_Port
namespace SWD {

    const char* AckToString(Ack a) {
        switch (a) {
            case Ack::OK: return "OK";
            case Ack::WAIT: return "WAIT";
            case Ack::FAULT: return "FAULT";
            case Ack::NoResponse: return "no response";
            case Ack::Parity: return "parity error";
            default: return "protocol error";
        }
    }

    uint8_t Request(bool ap, bool read, uint8_t addr) {
        const uint8_t a2 = (addr >> 2) & 1;
        const uint8_t a3 = (addr >> 3) & 1;
        const uint8_t parity = (uint8_t)((ap ? 1 : 0) ^ (read ? 1 : 0) ^ a2 ^ a3);
        return (uint8_t)(0x81 | ((ap ? 1 : 0) << 1) | ((read ? 1 : 0) << 2) | (a2 << 3) | (a3 << 4) | (parity << 5));
    }

    static uint32_t parity32(uint32_t v) {
        v ^= v >> 16; v ^= v >> 8; v ^= v >> 4; v ^= v >> 2; v ^= v >> 1;
        return v & 1;
    }

    // ------------------------------------------------------------------------------------------------ Port

#if defined(DALHAL_BACKEND_ESPIDF)
    static inline void pinSet(int pin, bool level) { gpio_ll_set_level(&GPIO, (uint32_t)pin, level ? 1 : 0); }
    static inline bool pinGet(int pin) { return gpio_ll_get_level(&GPIO, (uint32_t)pin) != 0; }
    static inline void waitTicks(uint32_t ticks) {
        const uint32_t t0 = (uint32_t)esp_cpu_get_cycle_count();
        while ((uint32_t)esp_cpu_get_cycle_count() - t0 < ticks) {}
    }
#elif defined(DALHAL_PLATFORM_TEENSY4)
    static inline void pinSet(int pin, bool level) {
        if (level) *portSetRegister(pin) = digitalPinToBitMask(pin);
        else *portClearRegister(pin) = digitalPinToBitMask(pin);
    }
    static inline bool pinGet(int pin) { return (*portInputRegister(pin) & digitalPinToBitMask(pin)) != 0; }
    static inline void waitTicks(uint32_t ticks) {
        const uint32_t t0 = ARM_DWT_CYCCNT;
        while (ARM_DWT_CYCCNT - t0 < ticks) {}
    }
#endif

    void Port::Begin(int swclkPin, int swdioPin, uint32_t halfPeriodNs) {
        clk = swclkPin;
        dio = swdioPin;
#if defined(DALHAL_BACKEND_ESPIDF)
        halfTicks = halfPeriodNs * esp_rom_get_cpu_ticks_per_us() / 1000;
        // both pins input + output (SWDIO is read back while the target drives it: output disabled, pull-up)
        pinMode(clk, OUTPUT);
        pinMode(dio, OUTPUT);
        gpio_pullup_en((gpio_num_t)dio);
        pinSet(clk, true);
        pinSet(dio, true);
        gpio_ll_output_enable(&GPIO, (uint32_t)dio);
#elif defined(DALHAL_PLATFORM_TEENSY4)
        halfTicks = (uint32_t)((uint64_t)halfPeriodNs * F_CPU_ACTUAL / 1000000000ull);
        pinMode(clk, OUTPUT);
        pinMode(dio, INPUT_PULLUP); // the pad keeps the pull-up while the direction (GDIR) is switched
        pinSet(clk, true);
        pinSet(dio, true);
        *portModeRegister(dio) |= digitalPinToBitMask(dio);
#else
        (void)halfPeriodNs;
#endif
        driving = true;
        open = true;
    }

    void Port::End() {
#if !defined(DALHAL_BACKEND_PC)
        if (open) {
            pinMode(dio, INPUT);
            pinMode(clk, INPUT);
        }
#endif
        open = false;
    }

    void Port::drive(bool on) {
        if (driving == on) return;
        driving = on;
#if defined(DALHAL_BACKEND_ESPIDF)
        if (on) gpio_ll_output_enable(&GPIO, (uint32_t)dio);
        else gpio_ll_output_disable(&GPIO, (uint32_t)dio); // the pull-up keeps it high while nobody drives
#elif defined(DALHAL_PLATFORM_TEENSY4)
        if (on) *portModeRegister(dio) |= digitalPinToBitMask(dio);
        else *portModeRegister(dio) &= ~digitalPinToBitMask(dio);
#endif
    }

    bool Port::cycle(bool hostDrives, bool bit) {
        cycles++;
#if defined(DALHAL_BACKEND_PC)
        if (sim == nullptr) return true; // nothing connected: the line floats high
        return sim->Cycle(hostDrives, bit);
#else
        if (hostDrives) pinSet(dio, bit);
        pinSet(clk, false);
        waitTicks(halfTicks);
        const bool in = hostDrives ? bit : pinGet(dio);
        pinSet(clk, true);
        waitTicks(halfTicks);
        return in;
#endif
    }

    void Port::Sequence(const uint8_t* data, uint32_t bits) {
        drive(true);
        for (uint32_t i = 0; i < bits; i++) cycle(true, (data[i >> 3] >> (i & 7)) & 1);
    }

    void Port::High(uint32_t n) { drive(true); while (n--) cycle(true, true); }
    void Port::Idle(uint32_t n) { drive(true); while (n--) cycle(true, false); }

    void Port::LineReset() {
        High(56);
        Idle(4);
    }

    void Port::ToSwd() {
        // SWD -> dormant (ignored by a target that is dormant or in JTAG): line reset + 0xE3BC
        static const uint8_t swdToDormant[] = { 0xBC, 0xE3 };
        High(56);
        Sequence(swdToDormant, 16);
        // JTAG -> dormant: 5 x TMS high + 0x33BBBBBA (ignored in the other states)
        static const uint8_t jtagToDormant[] = { 0xBA, 0xBB, 0xBB, 0x33 };
        High(8);
        Sequence(jtagToDormant, 32);
        // dormant -> SWD: 8 x high, the 128-bit selection alert, 4 x low, the activation code 0x1A
        static const uint8_t alert[] = {
            0x92, 0xF3, 0x09, 0x62, 0x95, 0x2D, 0x85, 0x86, 0xE9, 0xAF, 0xDD, 0xE3, 0xA2, 0x0E, 0xBC, 0x19 };
        static const uint8_t activation[] = { 0x1A };
        High(8);
        Sequence(alert, 128);
        Idle(4);
        Sequence(activation, 8);
        LineReset();
    }

    Ack Port::Transfer(uint8_t request, uint32_t& data) {
        drive(true);
        for (int i = 0; i < 8; i++) cycle(true, (request >> i) & 1);
        drive(false);
        cycle(false, false); // turnaround
        uint8_t ack = 0;
        for (int i = 0; i < 3; i++) if (cycle(false, false)) ack |= (uint8_t)(1u << i);
        const bool read = (request & 0x04) != 0;
        if (ack == (uint8_t)Ack::OK) {
            if (read) {
                uint32_t v = 0;
                for (int i = 0; i < 32; i++) if (cycle(false, false)) v |= (1u << i);
                const bool p = cycle(false, false);
                cycle(false, false); // turnaround
                drive(true);
                Idle(2);
                if ((parity32(v) != 0) != p) return Ack::Parity;
                data = v;
                return Ack::OK;
            }
            cycle(false, false); // turnaround
            drive(true);
            for (int i = 0; i < 32; i++) cycle(true, (data >> i) & 1);
            cycle(true, parity32(data) != 0);
            Idle(2);
            return Ack::OK;
        }
        if (ack == (uint8_t)Ack::WAIT || ack == (uint8_t)Ack::FAULT) {
            cycle(false, false); // turnaround, no data phase
            drive(true);
            Idle(2);
            return (Ack)ack;
        }
        // no or a broken answer: let a data phase pass so both ends are back in step
        for (int i = 0; i < 34; i++) cycle(false, false);
        drive(true);
        Idle(2);
        return ack == 7 ? Ack::NoResponse : Ack::Protocol;
    }

    void Port::WriteNoAck(uint8_t request, uint32_t data) {
        drive(true);
        for (int i = 0; i < 8; i++) cycle(true, (request >> i) & 1);
        drive(false);
        for (int i = 0; i < 5; i++) cycle(false, false); // turnaround, ACK (not driven), turnaround
        drive(true);
        for (int i = 0; i < 32; i++) cycle(true, (data >> i) & 1);
        cycle(true, parity32(data) != 0);
        Idle(2);
    }

    // ------------------------------------------------------------------------------------------------ Dap

    static constexpr int WAIT_RETRIES = 200;

    Ack Dap::xfer(bool ap, bool read, uint8_t addr, uint32_t& data, const char* what) {
        const uint8_t req = Request(ap, read, addr);
        Ack a = Ack::WAIT;
        for (int i = 0; i < WAIT_RETRIES && a == Ack::WAIT; i++) {
            a = port.Transfer(req, data);
            if (a == Ack::WAIT) waits++;
        }
        if (a != Ack::OK) {
            lastError = what;
            if (a == Ack::FAULT) ClearErrors();
        }
        return a;
    }

    void Dap::ClearErrors() {
        uint32_t v = 0x1E; // STKCMPCLR, STKERRCLR, WDERRCLR, ORUNERRCLR
        port.Transfer(Request(false, false, DP_ABORT), v);
    }

    Ack Dap::Connect(uint32_t targetsel, uint32_t& dpidr) {
        select = 0xFFFFFFFF;
        port.ToSwd();
        if (targetsel != 0) port.WriteNoAck(Request(false, false, DP_TARGETSEL), targetsel);
        return xfer(false, true, DP_DPIDR, dpidr, "DPIDR read");
    }

    Ack Dap::DpRead(uint8_t addr, uint32_t& v) { return xfer(false, true, addr, v, "DP read"); }

    Ack Dap::DpWrite(uint8_t addr, uint32_t v) {
        if (addr == DP_SELECT) select = v;
        return xfer(false, false, addr, v, "DP write");
    }

    Ack Dap::PowerUp() {
        Ack a = DpWrite(DP_ABORT, 0x1E);
        if (a != Ack::OK) return a;
        a = DpWrite(DP_SELECT, 0);
        if (a != Ack::OK) return a;
        a = DpWrite(DP_CTRLSTAT, 0x50000000); // CSYSPWRUPREQ | CDBGPWRUPREQ
        if (a != Ack::OK) return a;
        for (int i = 0; i < 100; i++) {
            uint32_t v = 0;
            a = DpRead(DP_CTRLSTAT, v);
            if (a != Ack::OK) return a;
            if ((v & 0xA0000000) == 0xA0000000) return Ack::OK; // CSYSPWRUPACK | CDBGPWRUPACK
        }
        lastError = "power up: no ACK in CTRL/STAT";
        return Ack::Protocol;
    }

    Ack Dap::selectAp(uint8_t addr) {
        const uint32_t sel = (uint32_t)(addr & 0xF0); // APSEL 0 (one AP per DP on the RP2040), APBANKSEL
        if (sel == select) return Ack::OK;
        return DpWrite(DP_SELECT, sel);
    }

    Ack Dap::ApWrite(uint8_t addr, uint32_t v) {
        Ack a = selectAp(addr);
        if (a != Ack::OK) return a;
        return xfer(true, false, addr & 0x0C, v, "AP write");
    }

    Ack Dap::ApRead(uint8_t addr, uint32_t& v) {
        Ack a = selectAp(addr);
        if (a != Ack::OK) return a;
        uint32_t posted = 0;
        a = xfer(true, true, addr & 0x0C, posted, "AP read"); // posted: the result comes with the next read
        if (a != Ack::OK) return a;
        return xfer(false, true, DP_RDBUFF, v, "RDBUFF read");
    }

    Ack Dap::MemInit() { return ApWrite(AP_CSW, 0xA2000012); } // prot bits, single increment, 32-bit

    Ack Dap::Read32(uint32_t addr, uint32_t& v) {
        Ack a = ApWrite(AP_TAR, addr);
        if (a != Ack::OK) return a;
        return ApRead(AP_DRW, v);
    }

    Ack Dap::Write32(uint32_t addr, uint32_t v) {
        Ack a = ApWrite(AP_TAR, addr);
        if (a != Ack::OK) return a;
        return ApWrite(AP_DRW, v);
    }

    Ack Dap::WriteBlock(uint32_t addr, const uint8_t* data, uint32_t n) {
        for (uint32_t i = 0; i < n; i += 4, addr += 4) {
            if (i == 0 || (addr & 0x3FF) == 0) { // TAR only increments within 1 KB
                Ack a = ApWrite(AP_TAR, addr);
                if (a != Ack::OK) return a;
            }
            const uint32_t w = (uint32_t)data[i] | ((uint32_t)data[i + 1] << 8) | ((uint32_t)data[i + 2] << 16) | ((uint32_t)data[i + 3] << 24);
            Ack a = ApWrite(AP_DRW, w);
            if (a != Ack::OK) return a;
        }
        return Ack::OK;
    }

    Ack Dap::ReadBlock(uint32_t addr, uint8_t* out, uint32_t n) {
        for (uint32_t i = 0; i < n; i += 4, addr += 4) {
            if (i == 0 || (addr & 0x3FF) == 0) {
                Ack a = ApWrite(AP_TAR, addr);
                if (a != Ack::OK) return a;
            }
            uint32_t w = 0;
            Ack a = ApRead(AP_DRW, w);
            if (a != Ack::OK) return a;
            out[i] = (uint8_t)w; out[i + 1] = (uint8_t)(w >> 8); out[i + 2] = (uint8_t)(w >> 16); out[i + 3] = (uint8_t)(w >> 24);
        }
        return Ack::OK;
    }

    Ack Dap::Halt() { return Write32(DHCSR, DHCSR_DBGKEY | DHCSR_C_DEBUGEN | DHCSR_C_HALT); }

    Ack Dap::IsHalted(bool& halted) {
        uint32_t v = 0;
        Ack a = Read32(DHCSR, v);
        if (a == Ack::OK) halted = (v & DHCSR_S_HALT) != 0;
        return a;
    }

    Ack Dap::Resume(bool maskInts) {
        if (maskInts) {
            // C_MASKINTS can only change while halted
            Ack a = Write32(DHCSR, DHCSR_DBGKEY | DHCSR_C_DEBUGEN | DHCSR_C_HALT | DHCSR_C_MASKINTS);
            if (a != Ack::OK) return a;
            return Write32(DHCSR, DHCSR_DBGKEY | DHCSR_C_DEBUGEN | DHCSR_C_MASKINTS);
        }
        return Write32(DHCSR, DHCSR_DBGKEY | DHCSR_C_DEBUGEN);
    }

    Ack Dap::waitRegReady() {
        for (int i = 0; i < 100; i++) {
            uint32_t v = 0;
            Ack a = Read32(DHCSR, v);
            if (a != Ack::OK) return a;
            if (v & DHCSR_S_REGRDY) return Ack::OK;
        }
        lastError = "core register: S_REGRDY not set";
        return Ack::Protocol;
    }

    Ack Dap::ReadReg(uint8_t reg, uint32_t& v) {
        Ack a = Write32(DCRSR, reg);
        if (a != Ack::OK) return a;
        a = waitRegReady();
        if (a != Ack::OK) return a;
        return Read32(DCRDR, v);
    }

    Ack Dap::WriteReg(uint8_t reg, uint32_t v) {
        Ack a = Write32(DCRDR, v);
        if (a != Ack::OK) return a;
        a = Write32(DCRSR, (1u << 16) | reg); // REGWnR
        if (a != Ack::OK) return a;
        return waitRegReady();
    }

}
}

#endif

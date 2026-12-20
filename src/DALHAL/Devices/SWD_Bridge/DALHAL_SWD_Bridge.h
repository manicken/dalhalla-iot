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
  SWD_BRIDGE: an SWD port of the ESP32 to a microcontroller (docs/SWD_BRIDGE.md). The ESP32 acts as the debug probe:
  it reads the IDs of the target and writes a new firmware into it, nothing has to run on the target.
    { "type": "SWD_BRIDGE", "uid": "swd", "swclk": 18, "swdio": 19,
      "runpin": 4,                                     optional: RUN/reset of the target, pulsed after a flash
      "target": "rp2040" }                             the only target so far
  - #probe (read string): the IDs (DPIDR, CHIP_ID, CPUID), the target keeps running
  - #flash/<path> (write string): a .uf2 or .bin from the file system, written through the boot ROM of the RP2040,
    verified and restarted. Works up to 20 ms per loop.
  - #abort (exec)
  - when a flash update ends (done or failed) its result goes to all WebSocket clients:
      {"type":"swd_flash","uid":"swd","state":"done","path":"...","size":n,"done":n,"ms":n,"error":""}
  - the pins are inputs while nothing runs (the wires are passive)
  A device that talks to the same target (FX_RP2040 "swd": "<uid>") asks Busy() and waits meanwhile.
  pc_sim: the pins drive a bit-level model of the RP2040 (Drivers/SWD/DALHAL_SWD_SimTarget.cpp).
  Later: CMSIS-DAP over TCP (OpenOCD/gdb) on the same port.
*/

#pragma once

#include <System/Platform/Platform.h>

#include <DALHAL/Drivers/SWD/DALHAL_SWD.h>

#if defined(DALHAL_DRIVER_SWD)
#define DALHAL_DEVICE_SWD_BRIDGE
#endif

#if defined(DALHAL_DEVICE_SWD_BRIDGE)

#include <cstdint>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Drivers/SWD/DALHAL_SWD_RP2040.h>
#if defined(DALHAL_BACKEND_PC)
#include <DALHAL/Drivers/SWD/DALHAL_SWD_SimTarget.h>
#endif

namespace DALHAL {

    namespace JsonSchema { namespace SWD_Bridge { struct Extractors; } } // forward declaration

    class SWD_Bridge : public Device {
        friend struct JsonSchema::SWD_Bridge::Extractors; // the cfg extractor sets the private fields

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }

        explicit SWD_Bridge(DeviceCreateContext& context);
        ~SWD_Bridge() override;

        void loop() override;
        void PrintTo(StringBuilderStreamer& sbs) override;

        /** true while a flash update runs: the target is halted, other devices on it should wait */
        bool Busy() const { return flashWasBusy; }
        /** counts the finished flash updates (done or failed), a device on the target sees a new boot by it */
        uint32_t FlashCount() const { return flashCount; }

    private:
        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::Exec> execFunctions[];
        static const FunctionEntry<FunctionTypes::ReadToHALValue> readValueFunctions[];
        static const FunctionEntry<FunctionTypes::ReadString> readStringFunctions[];
        static const FunctionEntry<FunctionTypes::WriteString> writeStringFunctions[];

        static HALOperationResult exec_abort(Device* device);
        static HALOperationResult read_busy(Device* device, HALValue& val);
        static HALOperationResult readString_status(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs);
        static HALOperationResult readString_probe(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs);
        static HALOperationResult writeString_flash(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs);

        // from the cfg (DALHAL_SWD_Bridge_JSON_Schema.cpp)
        uint8_t swclkPin = 0;
        uint8_t swdioPin = 0;
        int runPin = -1;

        Drivers::SWD::Port port;
        Drivers::SWD::Dap dap{port};
        Drivers::SWD::RP2040::Flasher flasher{dap};
        bool flashWasBusy = false;
        uint32_t flashCount = 0;
#if defined(DALHAL_BACKEND_PC)
        Drivers::SWD::RP2040SimTarget* sim = nullptr;
#endif
        void flashLoop();
        void broadcastResult();
    };

}

#endif

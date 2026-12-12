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
  REGO600_PANEL: man in the middle between the REGO600 and its front panel (I2C, address 0x08, the protocol is in
  Drivers/REGO600/REGO600_FrontPanel.h), for a virtual display and virtual buttons.
    { "type": "REGO600_PANEL", "uid": "panel",
      "regosdapin": 21, "regosckpin": 22, "regobus": 0,       the REGO600 side: this device is the slave 0x08
      "panelsdapin": 25, "panelsckpin": 26, "panelbus": 1,    the panel side: this device is the master
      "pulsepin": 27 }                                        optional: the keep-alive of the bypass switch
  - every write of the REGO600 is kept in the screen copy and forwarded to the panel as it is
  - the panel is read every "pollms"; its buttons and wheel, and the virtual ones, are the answer to the reads of
    the REGO600, with the same latch rules as the PIC of the panel
  - the answer is prepared in the TX FIFO of the slave: [A,B] then the idle answer, so a late loop gives
    "no button", never garbage (the classic ESP32 can not stretch the clock as a slave, it never holds the bus)
  - pulsepin toggles at "pulsehz" while the man in the middle runs (enabled and both I2C ports started); the
    hardware (a charge pump / retriggerable monostable driving an analog switch) connects the REGO600 straight to
    the panel when the pulses stop: a crash, a restart, an OTA, or "mitm" = 0. The time of that hardware must be
    shorter than ~2 s (the FIFO holds 15 answers, the REGO600 reads every 500-575 ms (measured): ~7 s)
  - after the bypass the screen copy is unknown ("known" per cell) until the REGO600 writes the cells again
  ESP-IDF needs CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2=y (targets/esp-idf/sdkconfig.defaults). pc_sim has no bus:
  "simwrite"/"simread" act as the REGO600.
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_BACKEND_ESPIDF) || defined(DALHAL_BACKEND_PC)
#define DALHAL_DEVICE_REGO600_PANEL
#endif

#if defined(DALHAL_DEVICE_REGO600_PANEL)

#include <cstdint>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Drivers/I2C/DALHAL_I2C_Bus.h>
#include <DALHAL/Drivers/I2C/DALHAL_I2C_Slave.h>
#include <DALHAL/Drivers/REGO600/REGO600_FrontPanel.h>

#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>
#if USING_REACTIVE(REGO600_PANEL)
#include "DALHAL_REGO600_Panel_Reactive.h"
using REGO600_Panel_DeviceBase = DALHAL::REGO600_Panel_Reactive;
#else
using REGO600_Panel_DeviceBase = DALHAL::Device;
#endif

namespace DALHAL {

    namespace JsonSchema { namespace REGO600_Panel { struct Extractors; } } // forward declaration

    class REGO600_Panel : public REGO600_Panel_DeviceBase {
        friend struct JsonSchema::REGO600_Panel::Extractors; // the cfg extractor sets the private fields

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }

        explicit REGO600_Panel(DeviceCreateContext& context);
        ~REGO600_Panel() override;

        void loop() override;
        void PrintTo(StringBuilderStreamer& sbs) override;

        enum class Mode : uint8_t { Error, Off, Mitm };

    private:
        using Model = Drivers::REGO600::FrontPanelModel;

        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::Exec> execFunctions[];
        static const FunctionEntry<FunctionTypes::ReadToHALValue> readValueFunctions[];
        static const FunctionEntry<FunctionTypes::WriteHALValue> writeValueFunctions[];
        static const FunctionEntry<FunctionTypes::ReadString> readStringFunctions[];
#if defined(DALHAL_BACKEND_PC)
        static const FunctionEntry<FunctionTypes::WriteString> writeStringFunctions[];
#endif

        template<uint8_t BUTTON> static HALOperationResult exec_button(Device* device);
        template<bool LEFT> static HALOperationResult exec_wheel(Device* device);
        static HALOperationResult read_mitm(Device* device, HALValue& val);
        static HALOperationResult read_panel(Device* device, HALValue& val);
        static HALOperationResult read_leds(Device* device, HALValue& val);
        static HALOperationResult read_backlight(Device* device, HALValue& val);
        static HALOperationResult write_mitm(Device* device, const HALValue& val);
        static HALOperationResult write_presstime(Device* device, const HALValue& val);
        static HALOperationResult readString_screen(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs);
#if defined(DALHAL_BACKEND_PC)
        static HALOperationResult readString_simread(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs);
        static HALOperationResult writeString_simwrite(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs);
#endif

        // from the cfg (DALHAL_REGO600_Panel_JSON_Schema.cpp)
        uint8_t regoSdaPin = 0;
        uint8_t regoSckPin = 0;
        uint8_t regoBus = 0;
        uint8_t panelSdaPin = 0;
        uint8_t panelSckPin = 0;
        uint8_t panelBus = 1;
        uint32_t panelFreq = 100000;
        int pulsePin = -1;
        uint32_t pulseHz = 100;
        uint32_t pollMs = 20;
        uint32_t pressMs = 200;
        bool enabled = true;  // "mitm" (cfg and write function)

        Drivers::I2C_Slave* slave = nullptr;
        Drivers::I2C_Bus* panel = nullptr;
        Model model;
        Mode mode = Mode::Error;

        uint32_t readsSeen = 0;
        uint32_t regoWrites = 0;
        uint32_t panelErrors = 0;
        uint32_t lastPollMs = 0;
        uint32_t lastPanelOkMs = 0;
        bool panelEverOk = false;
        uint32_t lastPulseMs = 0;
        bool pulseLevel = false;
        uint32_t reportedVersion = 0;
        uint32_t releaseAtMs[6] = {}; // per button bit (2-5 used): when the virtual press ends, 0 = not pressed

        void start();
        void forwardWrites();
        void pollPanel(uint32_t now);
        void releaseButtons(uint32_t now);
        void fillAnswer();
        void updateMode();
        void pulse(uint32_t now);
        bool panelOk() const;
        const char* modeName() const;
        void pressVirtual(uint8_t button);
    };

}

#endif

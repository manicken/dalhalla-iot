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
  FX_RP2040: an RP2040 that drives up to 16 LED strands (the flagpole tree), over the FX link (UART,
  docs/FX_LINK_PROTOCOL.md, docs/FX_RP2040.md). The RP2040 renders the effect itself; this device sends the
  settings and the effect params, and reads its status.
    { "type": "FX_RP2040", "uid": "tree", "rxpin": 16, "txpin": 17, "uart": 2, "baud": 2000000,
      "runpin": 4,                                     optional: RUN of the RP2040, a hard reset when the link is lost
      "brightness": 255, "maxbrightness": 32, "fps": 50, "on": true }
  - one request at a time, 50 ms timeout, 3 tries; PING every second while the link is down
  - when the link comes up, and after every reboot of the RP2040 (bootId in STATUS changed): the params of the
    running effect are read (names, ranges), then the settings and the params written here are sent again
  - STATUS once a second (the heartbeat)
  - "swd": "<uid of an SWD_BRIDGE>" (optional): while that bridge flashes the RP2040 the link and the RUN reset
    pause; afterwards the link starts over (docs/FX_RP2040.md, docs/SWD_BRIDGE.md)
  - no FX VM yet: the RP2040 runs its built-in effect; loading FXB, POWER and TEST come later
  pc_sim has no UART: the device talks to a built-in RP2040 model (DALHAL_FX_RP2040_Sim.cpp).
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_BACKEND_ESPIDF) || defined(DALHAL_BACKEND_PC)
#define DALHAL_DEVICE_FX_RP2040
#endif

#if defined(DALHAL_DEVICE_FX_RP2040)

#include <cstdint>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Drivers/UART/DALHAL_UART_Port.h>
#include <DALHAL/Drivers/FX_Link/DALHAL_FX_LinkFrame.h>

#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>
#if USING_REACTIVE(FX_RP2040)
#include "DALHAL_FX_RP2040_Reactive.h"
using FX_RP2040_DeviceBase = DALHAL::FX_RP2040_Reactive;
#else
using FX_RP2040_DeviceBase = DALHAL::Device;
#endif

#define DALHAL_FX_RP2040_MAX_PARAMS 8
#define DALHAL_FX_RP2040_PARAM_NAME 16

namespace DALHAL {

    namespace JsonSchema { namespace FX_RP2040 { struct Extractors; } } // forward declaration
    class SWD_Bridge;
#if defined(DALHAL_BACKEND_PC)
    class FX_RP2040_Sim;
#endif

    class FX_RP2040 : public FX_RP2040_DeviceBase {
        friend struct JsonSchema::FX_RP2040::Extractors; // the cfg extractor sets the private fields
#if defined(DALHAL_BACKEND_PC)
        friend class FX_RP2040_Sim; // pc_sim: the simulated RP2040
#endif

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }

        explicit FX_RP2040(DeviceCreateContext& context);
        ~FX_RP2040() override;

        void loop() override;
        void PrintTo(StringBuilderStreamer& sbs) override;

    private:
        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::Exec> execFunctions[];
        static const FunctionEntry<FunctionTypes::ReadToHALValue> readValueFunctions[];
        static const FunctionEntry<FunctionTypes::WriteHALValue> writeValueFunctions[];
        static const FunctionEntry<FunctionTypes::BracketOpRead> bracketOpReadFunctions[];
        static const FunctionEntry<FunctionTypes::BracketOpWrite> bracketOpWriteFunctions[];
        static const FunctionEntry<FunctionTypes::ReadString> readStringFunctions[];
        static const FunctionEntry<FunctionTypes::WriteString> writeStringFunctions[];

        static HALOperationResult exec_reset(Device* device);
        static HALOperationResult exec_statsreset(Device* device);
        static HALOperationResult read_link(Device* device, HALValue& val);
        static HALOperationResult read_brightness(Device* device, HALValue& val);
        static HALOperationResult read_maxbrightness(Device* device, HALValue& val);
        static HALOperationResult read_fps(Device* device, HALValue& val);
        static HALOperationResult read_on(Device* device, HALValue& val);
        static HALOperationResult read_frameus(Device* device, HALValue& val);
        static HALOperationResult read_realfps(Device* device, HALValue& val);
        static HALOperationResult write_brightness(Device* device, const HALValue& val);
        static HALOperationResult write_maxbrightness(Device* device, const HALValue& val);
        static HALOperationResult write_fps(Device* device, const HALValue& val);
        static HALOperationResult write_on(Device* device, const HALValue& val);
        static HALOperationResult bracketRead_param(Device* device, const HALValue& subscript, HALValue& out);
        static HALOperationResult bracketWrite_param(Device* device, const HALValue& subscript, const HALValue& val);
        static HALOperationResult readString_status(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs);
        static HALOperationResult writeString_param(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs);

        // from the cfg (DALHAL_FX_RP2040_JSON_Schema.cpp)
        uint8_t uartPort = 0;
        uint8_t rxPin = 0;
        uint8_t txPin = 0;
        uint32_t baud = 2000000;
        int runPin = -1;
        char swdUid[24] = {};          // the SWD_BRIDGE on the same RP2040, empty = none
        uint8_t brightness = 255;
        uint8_t maxBrightness = 32;
        uint8_t fps = 50;
        bool on = true;

        Drivers::UART_Port* port = nullptr;
#if defined(DALHAL_BACKEND_PC)
        FX_RP2040_Sim* sim = nullptr;
#endif
        Drivers::FX_Link::FrameReceiver rx;

        // the SWD_BRIDGE (found by swdUid at the first loop): the link waits while it flashes the RP2040
        SWD_Bridge* swdBridge = nullptr;
        bool swdLookedUp = false;
        bool swdWaiting = false;
        bool swdPause();

        // the request in flight
        bool busy = false;
        uint8_t reqType = 0;
        uint8_t seq = 0;
        uint8_t tries = 0;
        uint32_t sentMs = 0;
        uint8_t txFrame[Drivers::FX_Link::MAX_ENCODED];
        int txLen = 0;

        // what has to be sent
        bool linkUp = false;
        bool needInfo = true;          // PING (also the link check while down)
        int8_t discoverIndex = -1;     // next PARAM_GET of the discovery, -1 = done
        bool needSettings = false;
        uint8_t paramsToSend = 0;      // bit per param index: written here, to send
        bool needStatsReset = false;
        uint32_t lastPingMs = 0;
        uint32_t lastStatusMs = 0;
        uint32_t downSinceMs = 0;
        uint32_t lastResetMs = 0;
        uint32_t resetUntilMs = 0;     // RUN held low until

        // from the RP2040
        uint8_t protoVersion = 0, fxbVersion = 0, nChannels = 0;
        uint16_t ledsPerCh = 0;
        uint32_t fwVersion = 0;
        char fwName[24] = {};
        bool haveBootId = false;
        uint16_t bootId = 0;
        uint8_t resetReason = 0xFF, state = 0, effectLoaded = 0, realFps = 0, settingsSet = 0;
        uint16_t frameUsAvg = 0, frameUsMax = 0, rpCrcErrors = 0;
        uint8_t lastErr[4] = {};
        uint32_t uptimeS = 0;
        uint8_t appliedBrightness = 0, appliedMaxBrightness = 0, appliedFps = 0, appliedFlags = 0;
        uint8_t nParam = 0;
        struct Param {
            char name[DALHAL_FX_RP2040_PARAM_NAME];
            int32_t value, min, max;
            bool set;                  // written here (kept and sent again after a reboot of the RP2040)
        } params[DALHAL_FX_RP2040_MAX_PARAMS] = {};

        // link counters
        uint32_t requests = 0, timeouts = 0, naks = 0, linkDowns = 0, hardResets = 0, rebootsSeen = 0;
        uint8_t lastNak[4] = {};

        void start();
        void sendRequest(uint8_t type, const Drivers::FX_Link::Writer& w);
        void resend();
        void pumpRx();
        void onAnswer(uint8_t type, const uint8_t* p, int n);
        void nextRequest(uint32_t now);
        void setLink(bool up);
        void startSync();
        void handleRunPin(uint32_t now);
        void writeBytes(const uint8_t* data, int len);
        int findParam(const char* name, size_t len) const;
        HALOperationResult setParam(int index, int32_t value);
        static HALOperationResult toByte(const HALValue& val, uint32_t lo, uint32_t hi, uint8_t& out);
    };

}

#endif

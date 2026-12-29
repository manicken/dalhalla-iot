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
      "fx": "/fx/rainbow.fxb",                         optional: an FX VM effect (FXB) in LittleFS, sent to the RP2040
      "brightness": 255, "maxbrightness": 32, "fps": 50, "on": true,
      "skip": 0, "reverse": false,                     optional, the wiring: the first LEDs of every strand kept dark,
                                                       reverse = fed from the ground (the effect's i = 0 stays the top)
      "colorOrder": "GRB",                             optional, the byte order of the LED type: one for every strand,
                                                       or a list from strand 0 ("GRB,RBG,RBG"; the strands after it
                                                       GRB). GRB RGB RBG GBR BRG BGR; applied by the RP2040 when it
                                                       builds the bit planes, the effects stay the same
      "timing": "ws2812" }                             optional, the bit timing of all strands: ws2812 (800 kHz) or
                                                       apa106 (APA106 / PT9823: T1H 1.36 us), a PIO program each
  - one request at a time, 50 ms timeout, 3 tries; PING every second while the link is down
  - when the link comes up, and after every reboot of the RP2040 (bootId in STATUS changed): the params of the
    running effect are read (names, ranges), then the settings and the params written here are sent again
  - STATUS once a second (the heartbeat)
  - "swd": "<uid of an SWD_BRIDGE>" (optional): while that bridge flashes the RP2040 the link and the RUN reset
    pause; afterwards the link starts over (docs/FX_RP2040.md, docs/SWD_BRIDGE.md)
  - "fx": the .fxb is sent with FX_BEGIN/FX_DATA/FX_END when the link comes up and the RP2040 does not run it
    already (STATUS effectCrc), after every reboot of the RP2040, and on #fx/<path>; #fxdefault goes back to the
    built-in effect. A rejected FXB is not sent again until the next #fx/<path> (the error is in the status).
  - #ops (read string): the op table of the FX VM of the RP2040, read with OPS_GET page by page and streamed to the
    client that asked as one block "fx/ops" with the request id of the command (asynchronous answer,
    CommandExecutor::Detach); nothing of it is kept here
    POWER and TEST come later
  pc_sim has no UART: the device talks to a built-in RP2040 model (DALHAL_FX_RP2040_Sim.cpp).
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_BACKEND_ESPIDF) || defined(DALHAL_BACKEND_PC) || defined(DALHAL_PLATFORM_TEENSY4)
#define DALHAL_DEVICE_FX_RP2040
#endif

#if defined(DALHAL_DEVICE_FX_RP2040)

#include <cstdint>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Drivers/UART/DALHAL_UART_Port.h>
#include <DALHAL/Drivers/FX_Link/DALHAL_FX_LinkFrame.h>
#include <DALHAL/API/DALHAL_CommandExecutor.h> // AsyncReply

#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>
#if USING_REACTIVE(FX_RP2040)
#include "DALHAL_FX_RP2040_Reactive.h"
using FX_RP2040_DeviceBase = DALHAL::FX_RP2040_Reactive;
#else
using FX_RP2040_DeviceBase = DALHAL::Device;
#endif

#define DALHAL_FX_RP2040_MAX_PARAMS 8
#define DALHAL_FX_RP2040_PARAM_NAME 16
#define DALHAL_FX_RP2040_FXB_MAX    16384   // the largest .fxb sent (the RP2040 firmware takes 16 KB)
#define DALHAL_FX_RP2040_CHUNK      504     // FX_DATA bytes per request (FX_LINK_PROTOCOL.md 5.1)

namespace DALHAL {

    namespace JsonSchema { namespace FX_RP2040 { struct Extractors; } } // forward declaration
    class SWD_Bridge;
    class BlockStreamer;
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

        /** the cfg colorOrder ("GRB", or "GRB,RBG,..." from strand 0) as FX_ORDER codes of the RP2040 firmware
         *  (0 = GRB, the default); count = the strands in the list (1 name = all 16). false when a name is unknown
         *  or the list is too long (then out / count are not valid) */
        static bool ParseColorOrder(const char* text, uint8_t (&out)[16], uint8_t& count);
        /** "GRB", "RGB", ... of a code, "?" when unknown */
        static const char* ColorOrderName(uint8_t code);
        // the bit timing (cfg "timing", #timing): 0 = ws2812, 1 = apa106 (SETTINGS flags bit 2); -1 = unknown name
        static constexpr const char* TIMING_NAMES[] = {"ws2812", "apa106", nullptr};
        static int ParseTiming(const char* name);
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
        static HALOperationResult readString_ops(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs);
        static HALOperationResult writeString_param(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs);
        static HALOperationResult writeString_fx(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs);
        static HALOperationResult writeString_order(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs);
        static HALOperationResult writeString_timing(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs);
        static HALOperationResult exec_fxdefault(Device* device);

        // from the cfg (DALHAL_FX_RP2040_JSON_Schema.cpp)
        uint8_t uartPort = 0;
        uint8_t rxPin = 0;
        uint8_t txPin = 0;
        uint32_t baud = 2000000;
        int runPin = -1;
        char swdUid[24] = {};          // the SWD_BRIDGE on the same RP2040, empty = none
        char fxPath[64] = {};          // the FX VM effect (.fxb in LittleFS), empty = the built-in effect
        uint8_t brightness = 255;
        uint8_t maxBrightness = 32;
        uint8_t fps = 50;              // asked now: cfg, then the fps of a loaded effect, #fps (e.g. from HASS)
        uint8_t cfgFps = 50;           // the cfg value: for the built-in effect and effects without their own fps
        bool on = true;
        uint16_t skip = 0;             // the wiring (cfg): LEDs at the start of every strand kept dark
        bool reverse = false;          // the wiring (cfg): the strands are fed from the far end of the effect
        uint8_t colorOrder[16] = {};   // the LED type (cfg "colorOrder"): the byte order of every strand, 0 = GRB
        uint8_t colorOrderCount = 0;   // strands with an order to send (0: all GRB, the short SETTINGS)
        uint8_t timing = 0;            // the bit timing of all strands (cfg "timing"): 0 ws2812, 1 apa106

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

        // the FX VM effect: Check = ask STATUS whether the RP2040 runs it already, Pending = send it
        enum class FxState : uint8_t { None, Check, Pending, Sending, Loaded, Failed };
        FxState fxState = FxState::None;
        uint8_t* fxBuf = nullptr;      // the .fxb while it is sent (at most DALHAL_FX_RP2040_FXB_MAX bytes)
        uint32_t fxSize = 0, fxCrc = 0, fxOff = 0;
        bool fxKeepParams = false;     // a resend (reboot of the RP2040): the params written here stay
        bool needFxDefault = false;
        uint8_t fxFps = 0;             // the fps of the effect file (FXB header byte 32), 0 = not set
        bool fxApplyFps = false;       // a new effect was chosen (cfg, #fx): its fps is set when it runs
        void fxApplyEffectFps();
        uint8_t fxRestarts = 0;
        char fxName[32] = {};
        char fxError[64] = {};
        uint32_t rpEffectCrc = 0;
        uint16_t opCount = 0;
        uint32_t opHash = 0;

        // #ops: the op table streamed from OPS_GET answers to the client that asked (only while it runs)
        AsyncReply opsReply;
        BlockStreamer* opsStream = nullptr;
        uint16_t opsNext = 0;          // first index of the next OPS_GET
        uint16_t opsRows = 0;          // rows written so far
        void opsBegin(uint32_t count);
        void opsFinish(const char* error);
        bool fxLoadFile();
        void fxDrop();
        void fxFail(const char* msg);
        void paramsNewEffect();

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
        uint32_t pioStalls = 0, framesOut = 0; // the output of the RP2040: frames where the PIO ran dry mid-frame, frames sent
        bool haveOutStats = false;     // false: an older RP2040 firmware without them
        uint8_t appliedBrightness = 0, appliedMaxBrightness = 0, appliedFps = 0, appliedFlags = 0;
        uint16_t appliedSkip = 0;
        uint8_t appliedOrder[16] = {}; // the byte orders as the RP2040 applied them
        uint8_t appliedOrderCount = 0; // 0: none in the answer (older RP2040 firmware, or none sent: all GRB)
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

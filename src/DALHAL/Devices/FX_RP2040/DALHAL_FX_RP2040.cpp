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

// FX_RP2040, see DALHAL_FX_RP2040.h

#include "DALHAL_FX_RP2040.h"
#if defined(DALHAL_DEVICE_FX_RP2040)

#include <Arduino.h> // millis, pinMode, digitalWrite
#include <cstring>
#include <cstdio>

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include <DALHAL/Core/Manager/DALHAL_DeviceManager.h>
#include <DALHAL/Core/Types/DALHAL_UID_Path.h>
#include <DALHAL/Devices/SWD_Bridge/DALHAL_SWD_Bridge.h>

#include "DALHAL_FX_RP2040_JSON_Schema.h"
#if defined(DALHAL_BACKEND_PC)
#include "DALHAL_FX_RP2040_Sim.h"
#endif

#define DALHAL_FX_RP2040_TIMEOUT_MS      50    // one answer
#define DALHAL_FX_RP2040_TRIES           3     // a request is sent this many times before the link counts as down
#define DALHAL_FX_RP2040_PING_MS         1000  // PING while the link is down
#define DALHAL_FX_RP2040_STATUS_MS       1000  // STATUS while the link is up (the heartbeat)
#define DALHAL_FX_RP2040_RESET_AFTER_MS  10000 // link down this long: RUN low (hard reset), when runpin is set
#define DALHAL_FX_RP2040_RESET_EVERY_MS  60000 // at most one hard reset per minute
#define DALHAL_FX_RP2040_RESET_LOW_MS    100

namespace DALHAL {

    namespace L = Drivers::FX_Link;

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase FX_RP2040::RegistryDefine = {
        Create,
        &JsonSchema::FX_RP2040::Root,
        DALHAL_REACTIVE_EVENT_TABLE(FX_RP2040),
        &FX_RP2040::FunctionTable
    };

    Device* FX_RP2040::Create(DeviceCreateContext& context) { return new FX_RP2040(context); }

    // ---------------------------------------------------------------- functions

    HALOperationResult FX_RP2040::toByte(const HALValue& val, uint32_t lo, uint32_t hi, uint8_t& out) {
        if (val.isNumber() == false) return HALOperationResult::WriteValueNaN;
        const int32_t v = val.toInt();
        if (v < (int32_t)lo || v > (int32_t)hi) return HALOperationResult::WriteValueOutOfRange;
        out = (uint8_t)v;
        return HALOperationResult::Success;
    }

    HALOperationResult FX_RP2040::exec_reset(Device* device) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        if (self.runPin < 0) return HALOperationResult::ExecutionFailed;
        const uint32_t now = millis();
        self.lastResetMs = now;
        self.resetUntilMs = now + DALHAL_FX_RP2040_RESET_LOW_MS;
        if (self.resetUntilMs == 0) self.resetUntilMs = 1;
        self.hardResets++;
        pinMode(self.runPin, OUTPUT);
        digitalWrite(self.runPin, LOW);
        return HALOperationResult::Success;
    }

    HALOperationResult FX_RP2040::exec_statsreset(Device* device) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        self.needStatsReset = true;
        self.requests = self.timeouts = self.naks = 0;
        memset(self.lastNak, 0, sizeof(self.lastNak));
        return HALOperationResult::Success;
    }

    // ---------------------------------------------------------------- SWD_BRIDGE

    /** true while the SWD_BRIDGE (cfg "swd") flashes the RP2040: no link and no RUN reset meanwhile; when it is
        done the link starts over (the RP2040 restarted) */
    bool FX_RP2040::swdPause() {
        if (swdUid[0] == '\0') return false;
        if (!swdLookedUp) { // all devices exist at the first loop
            swdLookedUp = true;
            UIDPath path(swdUid);
            Device* dev = nullptr;
            if (DeviceManager::findDevice(path, dev) == DeviceFindResult::Success && dev != nullptr &&
                dev->GetRegistryDefine() == &SWD_Bridge::RegistryDefine) {
                swdBridge = static_cast<SWD_Bridge*>(dev);
            } else {
                GlobalLogger.Error(F("FX_RP2040 - swd: no SWD_BRIDGE with uid "), swdUid);
            }
        }
        if (swdBridge == nullptr) return false;
        if (swdBridge->Busy()) {
            if (!swdWaiting) {
                swdWaiting = true;
                GlobalLogger.Info(F("FX_RP2040 - the RP2040 is flashed over SWD, the link waits"));
                if (resetUntilMs != 0) { resetUntilMs = 0; pinMode(runPin, INPUT); } // never RUN low while flashing
            }
            return true;
        }
        if (swdWaiting) {
            swdWaiting = false;
            busy = false;
            haveBootId = false; // a new boot, not an unexpected reboot
            if (linkUp) setLink(false);
            downSinceMs = millis();
            lastPingMs = 0;
        }
        return false;
    }

    HALOperationResult FX_RP2040::read_link(Device* device, HALValue& val) {
        val = (uint32_t)(static_cast<FX_RP2040&>(*device).linkUp ? 1 : 0);
        return HALOperationResult::Success;
    }
    HALOperationResult FX_RP2040::read_brightness(Device* device, HALValue& val) {
        val = (uint32_t)static_cast<FX_RP2040&>(*device).brightness;
        return HALOperationResult::Success;
    }
    HALOperationResult FX_RP2040::read_maxbrightness(Device* device, HALValue& val) {
        val = (uint32_t)static_cast<FX_RP2040&>(*device).maxBrightness;
        return HALOperationResult::Success;
    }
    HALOperationResult FX_RP2040::read_fps(Device* device, HALValue& val) {
        val = (uint32_t)static_cast<FX_RP2040&>(*device).fps;
        return HALOperationResult::Success;
    }
    HALOperationResult FX_RP2040::read_on(Device* device, HALValue& val) {
        val = (uint32_t)(static_cast<FX_RP2040&>(*device).on ? 1 : 0);
        return HALOperationResult::Success;
    }
    HALOperationResult FX_RP2040::read_frameus(Device* device, HALValue& val) {
        const FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        if (!self.linkUp) return HALOperationResult::DataNotReady;
        val = (uint32_t)self.frameUsAvg;
        return HALOperationResult::Success;
    }
    HALOperationResult FX_RP2040::read_realfps(Device* device, HALValue& val) {
        const FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        if (!self.linkUp) return HALOperationResult::DataNotReady;
        val = (uint32_t)self.realFps;
        return HALOperationResult::Success;
    }

    HALOperationResult FX_RP2040::write_brightness(Device* device, const HALValue& val) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        const HALOperationResult r = toByte(val, 0, 255, self.brightness);
        if (r == HALOperationResult::Success) self.needSettings = true;
        return r;
    }
    HALOperationResult FX_RP2040::write_maxbrightness(Device* device, const HALValue& val) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        const HALOperationResult r = toByte(val, 0, 255, self.maxBrightness);
        if (r == HALOperationResult::Success) self.needSettings = true;
        return r;
    }
    HALOperationResult FX_RP2040::write_fps(Device* device, const HALValue& val) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        const HALOperationResult r = toByte(val, 1, 100, self.fps);
        if (r == HALOperationResult::Success) self.needSettings = true;
        return r;
    }
    HALOperationResult FX_RP2040::write_on(Device* device, const HALValue& val) {
        if (val.isNumber() == false) return HALOperationResult::WriteValueNaN;
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        self.on = val.toInt() != 0;
        self.needSettings = true;
        return HALOperationResult::Success;
    }

    HALOperationResult FX_RP2040::setParam(int index, int32_t value) {
        if (index < 0 || index >= DALHAL_FX_RP2040_MAX_PARAMS) return HALOperationResult::BracketOpSubscriptOutOffRange;
        if (discoverIndex < 0 && linkUp && index >= nParam) return HALOperationResult::BracketOpSubscriptOutOffRange;
        Param& p = params[index];
        if (index < nParam && (value < p.min || value > p.max)) return HALOperationResult::WriteValueOutOfRange;
        p.value = value;
        p.set = true;
        paramsToSend |= (uint8_t)(1u << index);
        return HALOperationResult::Success;
    }

    HALOperationResult FX_RP2040::bracketRead_param(Device* device, const HALValue& subscript, HALValue& out) {
        const FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        if (subscript.isNumber() == false) return HALOperationResult::InvalidArgument;
        const int32_t i = subscript.toInt();
        if (i < 0 || i >= DALHAL_FX_RP2040_MAX_PARAMS || (i >= self.nParam && !self.params[i].set))
            return HALOperationResult::BracketOpSubscriptOutOffRange;
        out = self.params[i].value;
        return HALOperationResult::Success;
    }

    HALOperationResult FX_RP2040::bracketWrite_param(Device* device, const HALValue& subscript, const HALValue& val) {
        if (subscript.isNumber() == false) return HALOperationResult::InvalidArgument;
        if (val.isNumber() == false) return HALOperationResult::WriteValueNaN;
        return static_cast<FX_RP2040&>(*device).setParam(subscript.toInt(), val.toInt());
    }

    int FX_RP2040::findParam(const char* name, size_t len) const {
        for (int i = 0; i < nParam; i++)
            if (strlen(params[i].name) == len && strncmp(params[i].name, name, len) == 0) return i;
        return -1;
    }

    /* static */ // "name/value", e.g. hal/write/string/tree#param/rotate/4096
    HALOperationResult FX_RP2040::writeString_param(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        const char* s = zcStrParameters.start;
        const char* e = zcStrParameters.end;
        const char* slash = s;
        while (slash < e && *slash != '/' && *slash != '=') slash++;
        if (slash == s || slash >= e - 1) return HALOperationResult::InvalidArgument;
        const int idx = self.findParam(s, (size_t)(slash - s));
        if (idx < 0) return HALOperationResult::InvalidArgument; // unknown name (or the link is not up yet)
        // the value: an optional sign and digits
        const char* v = slash + 1;
        bool neg = false;
        if (*v == '-' || *v == '+') { neg = (*v == '-'); v++; }
        if (v >= e) return HALOperationResult::InvalidArgument;
        int64_t value = 0;
        for (; v < e; v++) {
            if (*v < '0' || *v > '9') return HALOperationResult::InvalidArgument;
            value = value * 10 + (*v - '0');
            if (value > 0x7FFFFFFF) return HALOperationResult::WriteValueOutOfRange;
        }
        const HALOperationResult r = self.setParam(idx, (int32_t)(neg ? -value : value));
        if (r == HALOperationResult::Success) {
            sbs.write_jsonString(F("param"), self.params[idx].name);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("value"), self.params[idx].value);
        }
        return r;
    }

    static const char* resetReasonName(uint8_t r) {
        switch (r) {
            case 0: return "power-on";
            case 1: return "watchdog";
            case 2: return "run-pin";
            case 3: return "swd";
            default: return "unknown";
        }
    }

    /* static */
    HALOperationResult FX_RP2040::readString_status(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs) {
        (void)zcStrParameters;
        const FX_RP2040& self = static_cast<const FX_RP2040&>(*device);
        sbs.write_jsonBool(F("link"), self.linkUp);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("fw"), self.fwName);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fwVersion"), self.fwVersion);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("protoVersion"), (uint32_t)self.protoVersion);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fxbVersion"), (uint32_t)self.fxbVersion);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("channels"), (uint32_t)self.nChannels);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("ledsPerChannel"), (uint32_t)self.ledsPerCh);
        // the settings: asked here, and as the RP2040 applied them (it caps maxbrightness to its built-in maximum)
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("brightness"), (uint32_t)self.brightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("maxbrightness"), (uint32_t)self.maxBrightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fps"), (uint32_t)self.fps);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("on"), self.on);
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("applied"));
        sbs.write_json_object_begin();
        sbs.write_jsonBool(F("set"), self.settingsSet != 0);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("brightness"), (uint32_t)self.appliedBrightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("maxbrightness"), (uint32_t)self.appliedMaxBrightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fps"), (uint32_t)self.appliedFps);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("on"), (self.appliedFlags & 1) != 0);
        sbs.write_json_object_end();
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("params"));
        sbs.write_json_array_begin();
        for (int i = 0; i < self.nParam; i++) {
            if (i > 0) sbs.write_json_value_separator();
            sbs.write_json_object_begin();
            sbs.write_jsonString(F("name"), self.params[i].name);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("value"), self.params[i].value);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("min"), self.params[i].min);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("max"), self.params[i].max);
            sbs.write_json_object_end();
        }
        sbs.write_json_array_end();
        // the STATUS of the RP2040
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("bootId"), (uint32_t)self.bootId);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("resetReason"), resetReasonName(self.resetReason));
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("state"), (uint32_t)self.state);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("effectLoaded"), self.effectLoaded != 0);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("frameUsAvg"), (uint32_t)self.frameUsAvg);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("frameUsMax"), (uint32_t)self.frameUsMax);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("realFps"), (uint32_t)self.realFps);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("uptimeS"), self.uptimeS);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("rpCrcErrors"), (uint32_t)self.rpCrcErrors);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("rpLastError"), (uint32_t)self.lastErr[0]);
        // this side of the link
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("requests"), self.requests);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("timeouts"), self.timeouts);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("naks"), self.naks);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("lastNak"), (uint32_t)self.lastNak[0]);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("crcErrors"), self.rx.CrcErrors());
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("linkDowns"), self.linkDowns);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("rebootsSeen"), self.rebootsSeen);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("hardResets"), self.hardResets);
        if (self.swdUid[0] != '\0') { sbs.write_json_value_separator(); sbs.write_jsonBool(F("swdFlashing"), self.swdWaiting); }
        return HALOperationResult::Success;
    }

#if defined(DALHAL_BACKEND_PC)
    static HALOperationResult exec_simreboot(Device* device);
    static HALOperationResult exec_simunplug(Device* device);
    static HALOperationResult exec_simplug(Device* device);
#endif

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::Exec> FX_RP2040::execFunctions[] = {
        DALHAL_FUNCTION_ENTRY("reset", FX_RP2040::exec_reset, "hard reset of the RP2040 (RUN low 100 ms), needs runpin"),
        DALHAL_FUNCTION_ENTRY("statsreset", FX_RP2040::exec_statsreset, "reset the counters here and on the RP2040"),
#if defined(DALHAL_BACKEND_PC)
        DALHAL_FUNCTION_ENTRY("simreboot", exec_simreboot, "pc_sim: the simulated RP2040 reboots (new bootId, defaults)"),
        DALHAL_FUNCTION_ENTRY("simunplug", exec_simunplug, "pc_sim: the simulated RP2040 stops answering"),
        DALHAL_FUNCTION_ENTRY("simplug", exec_simplug, "pc_sim: the simulated RP2040 answers again"),
#endif
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadToHALValue> FX_RP2040::readValueFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(FX_RP2040::read_link, "1 = the RP2040 answers"),
        DALHAL_FUNCTION_ENTRY("link", FX_RP2040::read_link, "1 = the RP2040 answers"),
        DALHAL_FUNCTION_ENTRY("brightness", FX_RP2040::read_brightness, "brightness 0-255 (capped by maxbrightness)"),
        DALHAL_FUNCTION_ENTRY("maxbrightness", FX_RP2040::read_maxbrightness, "the brightness cap 0-255 (the RP2040 also has its own built-in maximum)"),
        DALHAL_FUNCTION_ENTRY("fps", FX_RP2040::read_fps, "frames per second asked"),
        DALHAL_FUNCTION_ENTRY("on", FX_RP2040::read_on, "1 = the LEDs are on"),
        DALHAL_FUNCTION_ENTRY("frameus", FX_RP2040::read_frameus, "render time of a frame on the RP2040, us (average)"),
        DALHAL_FUNCTION_ENTRY("realfps", FX_RP2040::read_realfps, "frames shown by the RP2040 in the last second"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteHALValue> FX_RP2040::writeValueFunctions[] = {
        DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("brightness", FX_RP2040::write_brightness, "brightness 0-255 (capped by maxbrightness)", FunctionValueType::_UInt_),
        DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("maxbrightness", FX_RP2040::write_maxbrightness, "the brightness cap 0-255", FunctionValueType::_UInt_),
        DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("fps", FX_RP2040::write_fps, "frames per second 1-100", FunctionValueType::_UInt_),
        DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("on", FX_RP2040::write_on, "1/0: LEDs on/off (the effect keeps running)", FunctionValueType::_UInt_),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::BracketOpRead> FX_RP2040::bracketOpReadFunctions[] = {
        DALHAL_FUNCTION_ENTRY("param", FX_RP2040::bracketRead_param, "an effect param by index (the names: the status string)"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::BracketOpWrite> FX_RP2040::bracketOpWriteFunctions[] = {
        DALHAL_FUNCTION_ENTRY("param", FX_RP2040::bracketWrite_param, "an effect param by index"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadString> FX_RP2040::readStringFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(FX_RP2040::readString_status, "JSON: link, RP2040 info, settings (asked/applied), effect params, status, counters"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteString> FX_RP2040::writeStringFunctions[] = {
        DALHAL_FUNCTION_ENTRY("param", FX_RP2040::writeString_param, "an effect param by name: <name>/<value>"),
    };

    constexpr DeviceFunctionTable FX_RP2040::FunctionTable = {
        DALHAL_FUNCTION_TABLE_ENTRY(execFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(readValueFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(writeValueFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(bracketOpReadFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(bracketOpWriteFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(readStringFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(writeStringFunctions),
    };

#if defined(DALHAL_BACKEND_PC)
    static HALOperationResult exec_simreboot(Device* device) {
        FX_RP2040_Sim* sim = FX_RP2040_Sim::Of(device);
        if (sim == nullptr) return HALOperationResult::ExecutionFailed;
        sim->Reboot();
        return HALOperationResult::Success;
    }
    static HALOperationResult exec_simunplug(Device* device) {
        FX_RP2040_Sim* sim = FX_RP2040_Sim::Of(device);
        if (sim == nullptr) return HALOperationResult::ExecutionFailed;
        sim->SetConnected(false);
        return HALOperationResult::Success;
    }
    static HALOperationResult exec_simplug(Device* device) {
        FX_RP2040_Sim* sim = FX_RP2040_Sim::Of(device);
        if (sim == nullptr) return HALOperationResult::ExecutionFailed;
        sim->SetConnected(true);
        return HALOperationResult::Success;
    }
#endif

    // ---------------------------------------------------------------- device

    FX_RP2040::FX_RP2040(DeviceCreateContext& context) : FX_RP2040_DeviceBase(context.deviceType) {
        JsonSchema::FX_RP2040::Extractors::Apply(context, this); // the cfg values (DALHAL_FX_RP2040_JSON_Schema.cpp)
        start();
    }

    void FX_RP2040::start() {
        if (runPin >= 0) pinMode(runPin, INPUT); // released: the pull-up of RUN on the RP2040 board
        needSettings = true;
#if defined(DALHAL_BACKEND_PC)
        sim = new FX_RP2040_Sim(this);
#else
        port = Drivers::UART_Port::Open(uartPort, rxPin, txPin, baud, 2048, 1024);
        if (port == nullptr) { GlobalLogger.Error(F("FX_RP2040 - the UART could not start (see the log)")); return; }
#endif
        downSinceMs = millis();
    }

    FX_RP2040::~FX_RP2040() {
        if (runPin >= 0) pinMode(runPin, INPUT);
        delete port;
#if defined(DALHAL_BACKEND_PC)
        delete sim;
#endif
    }

    void FX_RP2040::writeBytes(const uint8_t* data, int len) {
#if defined(DALHAL_BACKEND_PC)
        if (sim) sim->Receive(data, (size_t)len);
#else
        if (port) port->Write(data, (size_t)len);
#endif
    }

    void FX_RP2040::sendRequest(uint8_t type, const L::Writer& w) {
        seq++;
        reqType = type;
        txLen = L::BuildFrame(type, seq, w.buf, w.len, txFrame);
        tries = 0;
        busy = true;
        requests++;
        resend();
    }

    void FX_RP2040::resend() {
        tries++;
        sentMs = millis();
        writeBytes(txFrame, txLen);
    }

    void FX_RP2040::pumpRx() {
        uint8_t buf[64];
        for (;;) {
            size_t n = 0;
#if defined(DALHAL_BACKEND_PC)
            if (sim) n = sim->Read(buf, sizeof(buf));
#else
            if (port) n = port->Read(buf, sizeof(buf));
#endif
            if (n == 0) return;
            for (size_t i = 0; i < n; i++) {
                if (!rx.Push(buf[i])) continue;
                if (!busy || rx.Seq() != seq) continue; // late answer of an old request
                const uint8_t t = rx.Type();
                if (t != (uint8_t)(reqType | L::ANSWER) && t != L::NAK) continue;
                busy = false;
                onAnswer(t, rx.Payload(), rx.PayloadLen());
            }
        }
    }

    void FX_RP2040::setLink(bool up) {
        if (up == linkUp) return;
        linkUp = up;
        if (up) {
            GlobalLogger.Info(F("FX_RP2040 - link up: "), fwName);
        } else {
            linkDowns++;
            downSinceMs = millis();
            needInfo = true;
            discoverIndex = -1;
            GlobalLogger.Warn(F("FX_RP2040 - link down (no answer)"));
        }
#if HAS_REACTIVE_STATE_CHANGE(FX_RP2040)
        triggerStateChange();
#endif
    }

    /** after the link came up or the RP2040 rebooted: read the params, send the settings and the params set here */
    void FX_RP2040::startSync() {
        discoverIndex = 0;
        needSettings = true;
        paramsToSend = 0;
        for (int i = 0; i < DALHAL_FX_RP2040_MAX_PARAMS; i++) if (params[i].set) paramsToSend |= (uint8_t)(1u << i);
    }

    void FX_RP2040::onAnswer(uint8_t type, const uint8_t* p, int n) {
        L::Reader r(p, n);
        if (type == L::NAK) {
            const uint8_t code = (uint8_t)r.u8();
            if (reqType == L::PARAM_GET && code == L::NAK_BAD_INDEX && discoverIndex >= 0) {
                nParam = (uint8_t)discoverIndex; // the end of the param list
                discoverIndex = -1;
                return;
            }
            naks++;
            lastNak[0] = code; lastNak[1] = (uint8_t)r.u8();
            const uint32_t rec = r.u16(); lastNak[2] = (uint8_t)rec; lastNak[3] = (uint8_t)(rec >> 8);
            if (reqType == L::PARAM_GET) discoverIndex = -1;
            char codeStr[4] = { (char)('0' + code / 100 % 10), (char)('0' + code / 10 % 10), (char)('0' + code % 10), 0 };
            GlobalLogger.Warn(F("FX_RP2040 - NAK of the RP2040, code "), codeStr);
            return;
        }
        switch (reqType) {
            case L::PING: {
                protoVersion = (uint8_t)r.u8(); fxbVersion = (uint8_t)r.u8(); nChannels = (uint8_t)r.u8();
                ledsPerCh = (uint16_t)r.u16();
                r.u16(); r.u32(); // opCount, opHash: for the FX VM
                fwVersion = r.u32();
                r.str(fwName, sizeof(fwName));
                needInfo = false;
                if (!linkUp) { setLink(true); startSync(); lastStatusMs = 0; }
                break;
            }
            case L::PARAM_GET: {
                if (discoverIndex < 0 || discoverIndex >= DALHAL_FX_RP2040_MAX_PARAMS) { discoverIndex = -1; break; }
                Param& prm = params[discoverIndex];
                const int32_t value = (int32_t)r.u32();
                prm.min = (int32_t)r.u32();
                prm.max = (int32_t)r.u32();
                r.str(prm.name, sizeof(prm.name));
                if (!prm.set) prm.value = value;
                else if (prm.value < prm.min) prm.value = prm.min;
                else if (prm.value > prm.max) prm.value = prm.max;
                discoverIndex++;
                if (discoverIndex >= DALHAL_FX_RP2040_MAX_PARAMS) { nParam = DALHAL_FX_RP2040_MAX_PARAMS; discoverIndex = -1; }
                break;
            }
            case L::PARAM_SET:
                break; // the value as clamped by the RP2040 is not needed: the range is known from the discovery
            case L::SETTINGS:
                appliedBrightness = (uint8_t)r.u8(); appliedMaxBrightness = (uint8_t)r.u8();
                appliedFps = (uint8_t)r.u8(); appliedFlags = (uint8_t)r.u8();
                settingsSet = 1;
                break;
            case L::STATUS: {
                const uint16_t id = (uint16_t)r.u16();
                resetReason = (uint8_t)r.u8(); state = (uint8_t)r.u8(); effectLoaded = (uint8_t)r.u8();
                r.u32(); // effectCrc
                frameUsAvg = (uint16_t)r.u16(); frameUsMax = (uint16_t)r.u16(); realFps = (uint8_t)r.u8();
                r.u8(); // limited
                settingsSet = (uint8_t)r.u8();
                rpCrcErrors = (uint16_t)r.u16();
                for (int i = 0; i < 4; i++) lastErr[i] = (uint8_t)r.u8();
                uptimeS = r.u32();
                if (haveBootId && id != bootId) {
                    rebootsSeen++;
                    GlobalLogger.Warn(F("FX_RP2040 - the RP2040 rebooted, reset reason: "), resetReasonName(resetReason));
                    startSync();
                } else if (!settingsSet && !needSettings) {
                    needSettings = true; // the RP2040 lost them some other way
                }
                haveBootId = true;
                bootId = id;
                break;
            }
            default:
                break;
        }
    }

    void FX_RP2040::nextRequest(uint32_t now) {
        L::Writer w;
        if (!linkUp) {
            if ((uint32_t)(now - lastPingMs) < DALHAL_FX_RP2040_PING_MS) return;
            lastPingMs = now;
            sendRequest(L::PING, w);
            return;
        }
        if (needInfo) { sendRequest(L::PING, w); return; }
        if (discoverIndex >= 0) { w.u8((uint32_t)discoverIndex); sendRequest(L::PARAM_GET, w); return; }
        if (needSettings) {
            needSettings = false;
            w.u8(brightness); w.u8(maxBrightness); w.u8(fps); w.u8(on ? 1 : 0);
            sendRequest(L::SETTINGS, w);
            return;
        }
        if (paramsToSend) {
            int i = 0;
            while (!(paramsToSend & (1u << i))) i++;
            paramsToSend &= (uint8_t)~(1u << i);
            if (i < nParam) {
                w.u8((uint32_t)i); w.u32((uint32_t)params[i].value);
                sendRequest(L::PARAM_SET, w);
                return;
            }
        }
        if (needStatsReset) { needStatsReset = false; sendRequest(L::STATS_RESET, w); return; }
        if (lastStatusMs == 0 || (uint32_t)(now - lastStatusMs) >= DALHAL_FX_RP2040_STATUS_MS) {
            lastStatusMs = now ? now : 1;
            sendRequest(L::STATUS, w);
        }
    }

    void FX_RP2040::handleRunPin(uint32_t now) {
        if (runPin < 0) return;
        if (resetUntilMs != 0) {
            if ((int32_t)(now - resetUntilMs) >= 0) { resetUntilMs = 0; pinMode(runPin, INPUT); downSinceMs = now; }
            return;
        }
        if (linkUp || (uint32_t)(now - downSinceMs) < DALHAL_FX_RP2040_RESET_AFTER_MS) return;
        if (hardResets != 0 && (uint32_t)(now - lastResetMs) < DALHAL_FX_RP2040_RESET_EVERY_MS) return;
        GlobalLogger.Warn(F("FX_RP2040 - no answer, hard reset of the RP2040 (RUN)"));
        exec_reset(this);
    }

    void FX_RP2040::loop() {
#if defined(DALHAL_BACKEND_PC)
        if (sim == nullptr) return;
        sim->Loop();
#else
        if (port == nullptr) return;
#endif
        if (swdPause()) return; // the RP2040 is flashed over SWD: no link meanwhile
        const uint32_t now = millis();
        pumpRx();
        if (busy && (uint32_t)(now - sentMs) >= DALHAL_FX_RP2040_TIMEOUT_MS) {
            timeouts++;
            const uint8_t maxTries = linkUp ? DALHAL_FX_RP2040_TRIES : 1; // while down: one PING a second
            if (tries < maxTries) resend();
            else { busy = false; setLink(false); }
        }
        handleRunPin(now);
        if (!busy && resetUntilMs == 0) nextRequest(now);
    }

    void FX_RP2040::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("uart"), (uint32_t)uartPort);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("rxpin"), (uint32_t)rxPin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("txpin"), (uint32_t)txPin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("baud"), baud);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("runpin"), (int32_t)runPin);
        if (swdUid[0] != '\0') { sbs.write_json_value_separator(); sbs.write_jsonString(F("swd"), swdUid); }
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("brightness"), (uint32_t)brightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("maxbrightness"), (uint32_t)maxBrightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fps"), (uint32_t)fps);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("on"), on);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("link"), linkUp);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("linkDowns"), linkDowns);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("timeouts"), timeouts);
    }

}

#endif

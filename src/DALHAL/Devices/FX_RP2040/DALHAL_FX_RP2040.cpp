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
#include <cstdlib>
#if !defined(DALHAL_BACKEND_PC)
#include <LittleFS.h>
#endif
#include <DALHAL/FX/fxvm.h> // fxvm_crc32

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/API/DALHAL_BlockStreamer.h>

#include <DALHAL/Core/Manager/DALHAL_DeviceManager.h>
#include <DALHAL/Core/Types/DALHAL_UID_Path.h>
#include <DALHAL/Devices/SWD_Bridge/DALHAL_SWD_Bridge.h> // defines DALHAL_DEVICE_SWD_BRIDGE when the SWD driver exists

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

    // ---------------------------------------------------------------- FX VM effect

    /** the whole .fxb into fxBuf (it is small, at most DALHAL_FX_RP2040_FXB_MAX), with its size and CRC-32 */
    bool FX_RP2040::fxLoadFile() {
        if (fxBuf != nullptr) return true;
        uint32_t size = 0;
#if defined(DALHAL_BACKEND_PC)
        FILE* f = fopen(fxPath[0] == '/' ? fxPath + 1 : fxPath, "rb"); // the sim runs in the folder of the LittleFS files
        if (f == nullptr) { fxFail("file not found"); return false; }
        fseek(f, 0, SEEK_END);
        size = (uint32_t)ftell(f);
        fseek(f, 0, SEEK_SET);
#else
        File f = LittleFS.open(fxPath, "r");
        if (!f) { fxFail("file not found"); return false; }
        size = (uint32_t)f.size();
#endif
        bool ok = size > 0 && size <= DALHAL_FX_RP2040_FXB_MAX;
        if (ok) {
            fxBuf = (uint8_t*)malloc(size);
            ok = fxBuf != nullptr;
        }
        uint32_t got = 0;
#if defined(DALHAL_BACKEND_PC)
        if (ok) got = (uint32_t)fread(fxBuf, 1, size, f);
        fclose(f);
#else
        if (ok) got = (uint32_t)f.read(fxBuf, size);
        f.close();
#endif
        if (!ok || got != size) {
            fxDrop();
            fxFail(size == 0 ? "the file is empty" : (size > DALHAL_FX_RP2040_FXB_MAX ? "the file is too big" : "the file could not be read"));
            return false;
        }
        fxSize = size;
        fxCrc = fxvm_crc32(0, fxBuf, size);
        // the fps of the effect (FX_VM_SPEC.md 4, header byte 32; 0 = not set; older loaders ignore it)
        fxFps = (size > 32 && fxBuf[0] == 'F' && fxBuf[1] == 'X' && fxBuf[2] == 'B') ? fxBuf[32] : 0;
        if (fxFps > 100) fxFps = 100;
        return true;
    }

    void FX_RP2040::fxDrop() {
        free(fxBuf);
        fxBuf = nullptr;
    }

    void FX_RP2040::fxFail(const char* msg) {
        fxDrop();
        fxApplyFps = false; // the old effect runs on: its fps stays
        fxState = FxState::Failed;
        strncpy(fxError, msg, sizeof(fxError) - 1);
        fxError[sizeof(fxError) - 1] = '\0';
        GlobalLogger.Error(F("FX_RP2040 - effect not loaded: "), fxError);
        GlobalLogger.Error(F("    file "), fxPath);
    }

    /** a new effect (cfg, #fx) runs on the RP2040: its fps, else the cfg fps, is asked from now on (only when it
        was chosen, not when the same effect is sent again after a reboot of the RP2040: an #fps written meanwhile,
        e.g. from HASS, stays). The SETTINGS answer gives the StateChange that HASS entities read the new value with. */
    void FX_RP2040::fxApplyEffectFps() {
        if (!fxApplyFps) return;
        fxApplyFps = false;
        const uint8_t f = fxFps != 0 ? fxFps : cfgFps;
        if (f == fps) return;
        fps = f;
        needSettings = true;
        char s[24];
        snprintf(s, sizeof(s), "%u%s", (unsigned)f, fxFps != 0 ? " (of the effect)" : " (cfg)");
        GlobalLogger.Info(F("FX_RP2040 - fps "), s);
    }

    /** a new effect runs on the RP2040: read its params again; the values written here are dropped, except when
        the same effect was only sent again (fxKeepParams) */
    void FX_RP2040::paramsNewEffect() {
        nParam = 0;
        discoverIndex = 0;
        paramsToSend = 0;
        for (int i = 0; i < DALHAL_FX_RP2040_MAX_PARAMS; i++) {
            if (!fxKeepParams) params[i].set = false;
            if (params[i].set) paramsToSend |= (uint8_t)(1u << i);
        }
    }

    /* static */ // "<path>", e.g. hal/write/string/tree#fx/fx/rainbow.fxb (the leading / is optional)
    HALOperationResult FX_RP2040::writeString_fx(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        const size_t len = (size_t)(zcStrParameters.end - zcStrParameters.start);
        const bool slash = len > 0 && zcStrParameters.start[0] == '/';
        if (len == 0 || len + (slash ? 0 : 1) >= sizeof(self.fxPath)) return HALOperationResult::InvalidArgument;
        char path[sizeof(self.fxPath)];
        size_t o = 0;
        if (!slash) path[o++] = '/';
        memcpy(path + o, zcStrParameters.start, len);
        path[o + len] = '\0';
        self.fxDrop();
        memcpy(self.fxPath, path, sizeof(path));
        self.fxError[0] = '\0';
        self.fxName[0] = '\0';
        self.fxKeepParams = false;
        self.fxRestarts = 0;
        if (!self.fxLoadFile()) return HALOperationResult::ExecutionFailed;
        self.fxApplyFps = true;   // the error is logged and in the status
        self.fxState = FxState::Pending;   // sent at the next free slot of the link
        sbs.write_jsonString(F("fx"), self.fxPath);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("size"), self.fxSize);
        return HALOperationResult::Success;
    }

    HALOperationResult FX_RP2040::exec_fxdefault(Device* device) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        self.fxDrop();
        self.fxPath[0] = '\0';
        self.fxName[0] = '\0';
        self.fxError[0] = '\0';
        self.fxState = FxState::None;
        self.needFxDefault = true;
        self.fxFps = 0;
        self.fxApplyFps = true;   // the built-in effect: the cfg fps
        self.fxApplyEffectFps();
        return HALOperationResult::Success;
    }

    // ---------------------------------------------------------------- SWD_BRIDGE

    /** true while the SWD_BRIDGE (cfg "swd") flashes the RP2040: no link and no RUN reset meanwhile; when it is
        done the link starts over (the RP2040 restarted) */
    bool FX_RP2040::swdPause() {
#if defined(DALHAL_DEVICE_SWD_BRIDGE)
        if (swdUid[0] == '\0') return false;
        if (!swdLookedUp) { // all devices exist at the first loop
            swdLookedUp = true;
            // FindRef checks the type against the schema's refTypes (SWD_BRIDGE) and logs when it fails
            swdBridge = static_cast<SWD_Bridge*>(DeviceManager::FindRef(swdUid, JsonSchema::FX_RP2040::swdField, "FX_RP2040 swd"));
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
#else
        return false; // no SWD_BRIDGE in this build
#endif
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

    /* static */ // "GRB,RBG,..." as the cfg field colorOrder, e.g. hal/write/string/tree#order/RBG; not stored (the cfg is)
    HALOperationResult FX_RP2040::writeString_order(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        char text[16 * 4 + 1];
        const size_t len = (size_t)(zcStrParameters.end - zcStrParameters.start);
        if (len == 0 || len >= sizeof(text)) return HALOperationResult::InvalidArgument;
        memcpy(text, zcStrParameters.start, len);
        text[len] = '\0';
        uint8_t order[16];
        uint8_t count = 0;
        if (!ParseColorOrder(text, order, count)) return HALOperationResult::InvalidArgument;
        memcpy(self.colorOrder, order, sizeof(order));
        self.colorOrderCount = count;
        self.needSettings = true; // sent with SETTINGS, the answer fills applied.colorOrder
        sbs.write_jsonString(F("colorOrder"), text);
        return HALOperationResult::Success;
    }

    constexpr const char* FX_RP2040::TIMING_NAMES[]; // the definition (C++11/14 need it when it is used by address)

    int FX_RP2040::ParseTiming(const char* name) {
        if (name == nullptr || *name == '\0') return 0;
        for (int k = 0; TIMING_NAMES[k] != nullptr; k++) {
            const char* a = name;
            const char* b = TIMING_NAMES[k];
            while (*a != '\0' && *b != '\0' && (*a | 0x20) == *b) { a++; b++; } // the names: lower case letters and digits
            if (*a == '\0' && *b == '\0') return k;
        }
        return -1;
    }

    /* static */ // "ws2812" or "apa106", e.g. hal/write/string/tree#timing/apa106; not stored (the cfg is)
    HALOperationResult FX_RP2040::writeString_timing(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs) {
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        char text[8];
        const size_t len = (size_t)(zcStrParameters.end - zcStrParameters.start);
        if (len == 0 || len >= sizeof(text)) return HALOperationResult::InvalidArgument;
        memcpy(text, zcStrParameters.start, len);
        text[len] = '\0';
        const int t = ParseTiming(text);
        if (t < 0) return HALOperationResult::InvalidArgument;
        self.timing = (uint8_t)t;
        self.needSettings = true; // flags bit 2 of SETTINGS, the answer fills applied.timing
        sbs.write_jsonString(F("timing"), TIMING_NAMES[t]);
        return HALOperationResult::Success;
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
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("cfgFps"), (uint32_t)self.cfgFps);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("on"), self.on);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("skip"), (uint32_t)self.skip);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("reverse"), self.reverse);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("timing"), TIMING_NAMES[self.timing ? 1 : 0]);
        // the byte order of every strand (the LED type), strand 0 first
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("colorOrder"));
        sbs.write_json_array_begin();
        for (uint8_t c = 0; c < 16; c++) {
            if (c > 0) sbs.write_json_value_separator();
            sbs.write_jsonQuoted(ColorOrderName(self.colorOrder[c]));
        }
        sbs.write_json_array_end();
        // the LEDs per strand the effect gets (n): the strands minus the skipped ones
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("leds"), (uint32_t)(self.ledsPerCh > self.skip ? self.ledsPerCh - self.skip : (self.ledsPerCh ? 1u : 0u)));
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("applied"));
        sbs.write_json_object_begin();
        sbs.write_jsonBool(F("set"), self.settingsSet != 0);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("brightness"), (uint32_t)self.appliedBrightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("maxbrightness"), (uint32_t)self.appliedMaxBrightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fps"), (uint32_t)self.appliedFps);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("on"), (self.appliedFlags & 1) != 0);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("skip"), (uint32_t)self.appliedSkip);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("reverse"), (self.appliedFlags & 2) != 0);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("timing"), TIMING_NAMES[(self.appliedFlags & 4) ? 1 : 0]); // an older RP2040 firmware clears bit 2
        // as applied: the strands after the list are GRB (an older RP2040 firmware sends none: GRB everywhere)
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("colorOrder"));
        sbs.write_json_array_begin();
        for (uint8_t c = 0; c < 16; c++) {
            if (c > 0) sbs.write_json_value_separator();
            sbs.write_jsonQuoted(ColorOrderName(c < self.appliedOrderCount ? self.appliedOrder[c] : 0));
        }
        sbs.write_json_array_end();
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
        {
            static const char* const fxStates[] = { "none", "check", "pending", "sending", "loaded", "failed" };
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("fx"));
            sbs.write_json_object_begin();
            sbs.write_jsonString(F("path"), self.fxPath);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), fxStates[(int)self.fxState]);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("name"), self.fxName);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fps"), (uint32_t)self.fxFps); // 0 = the effect has none
            if (self.fxState == FxState::Sending) {
                sbs.write_json_value_separator(); sbs.write_jsonNumber(F("sent"), self.fxOff);
                sbs.write_json_value_separator(); sbs.write_jsonNumber(F("size"), self.fxSize);
            }
            sbs.write_json_value_separator(); sbs.write_jsonString(F("error"), self.fxError);
            char crc[11];
            snprintf(crc, sizeof(crc), "0x%08X", (unsigned)self.rpEffectCrc);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("rpCrc"), crc);
            sbs.write_json_object_end();
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("opCount"), (uint32_t)self.opCount);
            // the op table of the RP2040 (FX_VM_SPEC.md 2.3): the GUI compiler compares it with its own
            snprintf(crc, sizeof(crc), "0x%08X", (unsigned)self.opHash);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("opHash"), crc);
        }
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("frameUsAvg"), (uint32_t)self.frameUsAvg);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("frameUsMax"), (uint32_t)self.frameUsMax);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("realFps"), (uint32_t)self.realFps);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("uptimeS"), self.uptimeS);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("rpCrcErrors"), (uint32_t)self.rpCrcErrors);
        if (self.haveOutStats) { // the PIO ran out of data mid-frame (a glitch on the LEDs), of the frames sent out
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("pioStalls"), self.pioStalls);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("framesOut"), self.framesOut);
        }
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
        DALHAL_FUNCTION_ENTRY("fxdefault", FX_RP2040::exec_fxdefault, "back to the built-in effect of the RP2040 (forgets #fx until the next one or a reload)"),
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

    /* static */
    HALOperationResult FX_RP2040::readString_ops(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs) {
        (void)zcStrParameters;
        FX_RP2040& self = static_cast<FX_RP2040&>(*device);
        const char* error = nullptr;
        if (!self.linkUp) error = "link down";
        else if (self.opsReply.Active()) error = "busy: #ops runs already";
        else if (!CommandExecutor::Detach(self.opsReply)) error = "needs the WebSocket API (an asynchronous answer)";
        if (error != nullptr) {
            sbs.write_jsonString(F("error"), error);
            return HALOperationResult::Success;
        }
        self.opsNext = 0;
        self.opsRows = 0;
        sbs.write_jsonString(F("ops"), "pending");
        sbs.write_json_value_separator(); sbs.write_jsonString(F("tag"), "fx/ops");
        return HALOperationResult::Success;
    }

    /** the first OPS_GET answer: the block starts */
    void FX_RP2040::opsBegin(uint32_t count) {
        opsStream = new BlockStreamer(opsReply.cb, "fx/ops", BlockStreamer::DataType::Json);
        StringBuilderStreamer& sbs = opsStream->writer();
        char hash[12];
        snprintf(hash, sizeof(hash), "0x%08X", (unsigned)opHash);
        sbs.write_json_object_begin();
        sbs.write_jsonString(F("fw"), fwName);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fxbVersion"), (uint32_t)fxbVersion);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("opCount"), count);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("opHash"), hash);
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("ops"));
        sbs.write_json_array_begin();
    }

    /** the end of #ops: the block is closed (with the error, if any) and the request id is freed */
    void FX_RP2040::opsFinish(const char* error) {
        if (!opsReply.Active()) return;
        if (opsStream == nullptr) opsBegin(opCount);
        StringBuilderStreamer& sbs = opsStream->writer();
        sbs.write_json_array_end();
        if (error != nullptr) { sbs.write_json_value_separator(); sbs.write_jsonString(F("error"), error); }
        sbs.write_json_object_end();
        delete opsStream; // sends the rest and end_chunked
        opsStream = nullptr;
        CommandExecutor::Release(opsReply);
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadString> FX_RP2040::readStringFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(FX_RP2040::readString_status, "JSON: link, RP2040 info, settings (asked/applied), effect params, status, counters"),
        DALHAL_FUNCTION_ENTRY("ops", FX_RP2040::readString_ops, "the op table of the FX VM of the RP2040: answers ops pending, then streams the table as the block fx/ops with the same request id (WebSocket only)"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteString> FX_RP2040::writeStringFunctions[] = {
        DALHAL_FUNCTION_ENTRY("param", FX_RP2040::writeString_param, "an effect param by name: <name>/<value>"),
        DALHAL_FUNCTION_ENTRY("fx", FX_RP2040::writeString_fx, "load an FX VM effect: fx/<path of an .fxb in LittleFS>"),
        DALHAL_FUNCTION_ENTRY("timing", FX_RP2040::writeString_timing, "the bit timing of all strands, as timing of the cfg: timing/ws2812 or timing/apa106 (until a reload)"),
        DALHAL_FUNCTION_ENTRY("order", FX_RP2040::writeString_order, "the colour byte order (LED type), as colorOrder of the cfg: order/RGB or order/GRB,RBG (until a reload)"),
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

    // ---------------------------------------------------------------- the byte order of the LED types

    // the FX_ORDER_* codes of the RP2040 firmware (fx_core.h): the index is the code, 0 = GRB
    static const char* const COLOR_ORDER_NAMES[] = {"GRB", "RGB", "RBG", "GBR", "BRG", "BGR"};
    static const uint8_t COLOR_ORDER_COUNT = sizeof(COLOR_ORDER_NAMES) / sizeof(COLOR_ORDER_NAMES[0]);

    const char* FX_RP2040::ColorOrderName(uint8_t code) {
        return code < COLOR_ORDER_COUNT ? COLOR_ORDER_NAMES[code] : "?";
    }

    bool FX_RP2040::ParseColorOrder(const char* text, uint8_t (&out)[16], uint8_t& count) {
        memset(out, 0, sizeof(out));
        count = 0;
        if (text == nullptr || *text == '\0') return true; // none: all GRB
        const char* s = text;
        while (true) {
            while (*s == ' ') s++;
            const char* e = s;
            while (*e != '\0' && *e != ',' && *e != ' ') e++;
            int code = -1;
            for (uint8_t k = 0; k < COLOR_ORDER_COUNT; k++) {
                const char* nm = COLOR_ORDER_NAMES[k];
                if (e - s == 3 && (s[0] & ~0x20) == nm[0] && (s[1] & ~0x20) == nm[1] && (s[2] & ~0x20) == nm[2]) { code = k; break; } // either case
            }
            if (code < 0 || count >= 16) return false;
            out[count++] = (uint8_t)code;
            while (*e == ' ') e++;
            if (*e == '\0') break;
            if (*e != ',') return false;
            s = e + 1;
        }
        if (count == 1) { // one name: every strand
            for (uint8_t c = 1; c < 16; c++) out[c] = out[0];
            count = out[0] == 0 ? 0 : 16; // all GRB: nothing to send (older RP2040 firmware keeps working)
        } else {
            uint8_t last = count; // trailing GRB entries need not be sent (the strands after the list are GRB)
            while (last > 0 && out[last - 1] == 0) last--;
            count = last;
        }
        return true;
    }

    // ---------------------------------------------------------------- device

    FX_RP2040::FX_RP2040(DeviceCreateContext& context) : FX_RP2040_DeviceBase(context.deviceType) {
        JsonSchema::FX_RP2040::Extractors::Apply(context, this); // the cfg values (DALHAL_FX_RP2040_JSON_Schema.cpp)
        start();
    }

    void FX_RP2040::start() {
        if (runPin >= 0) pinMode(runPin, INPUT); // released: the pull-up of RUN on the RP2040 board
        needSettings = true;
        cfgFps = fps;
        fxApplyFps = fxPath[0] != '\0'; // the effect of the cfg: its fps when it runs
        if (fxPath[0] != '\0' && fxPath[0] != '/') { // the cfg path without the leading /
            memmove(fxPath + 1, fxPath, sizeof(fxPath) - 2);
            fxPath[0] = '/';
            fxPath[sizeof(fxPath) - 1] = '\0';
        }
#if defined(DALHAL_BACKEND_PC)
        sim = new FX_RP2040_Sim(this);
#else
        port = Drivers::UART_Port::Open(uartPort, rxPin, txPin, baud, 2048, 1024);
        if (port == nullptr) { GlobalLogger.Error(F("FX_RP2040 - the UART could not start (see the log)")); return; }
#endif
        downSinceMs = millis();
    }

    FX_RP2040::~FX_RP2040() {
        opsFinish("device stopped");
        if (runPin >= 0) pinMode(runPin, INPUT);
        fxDrop();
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
            if (fxState == FxState::Sending) fxState = FxState::Pending; // sent again from the start
            opsFinish("link down");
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
        // the effect: STATUS tells whether the RP2040 runs it already (effectCrc), else it is sent
        // (Pending = a new #fx waits for the link: it stays a new effect)
        if (fxPath[0] != '\0' && (fxState == FxState::None || fxState == FxState::Loaded || fxState == FxState::Check)) {
            fxState = FxState::Check;
            fxKeepParams = true;
        }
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
            if (reqType == L::OPS_GET) { // bad_index: past the last op, the table is complete
                opsFinish(code == L::NAK_BAD_INDEX ? nullptr : "NAK of the RP2040");
                return;
            }
            naks++;
            lastNak[0] = code; lastNak[1] = (uint8_t)r.u8();
            const uint32_t rec = r.u16(); lastNak[2] = (uint8_t)rec; lastNak[3] = (uint8_t)(rec >> 8);
            if (reqType == L::PARAM_GET) discoverIndex = -1;
            char codeStr[4] = { (char)('0' + code / 100 % 10), (char)('0' + code / 10 % 10), (char)('0' + code % 10), 0 };
            GlobalLogger.Warn(F("FX_RP2040 - NAK of the RP2040, code "), codeStr);
            if (reqType == L::FX_BEGIN || reqType == L::FX_DATA || reqType == L::FX_END) {
                if (code == L::NAK_BAD_OFFSET && fxRestarts < 3) { fxRestarts++; fxState = FxState::Pending; return; }
                char msg[96];
                if (code == L::NAK_FXB_REJECTED)
                    snprintf(msg, sizeof(msg), "rejected by the RP2040: check %u, record %u (FX_VM_SPEC.md 6)", (unsigned)lastNak[1], (unsigned)rec);
                else if (code == L::NAK_TOO_BIG) snprintf(msg, sizeof(msg), "too big for the RP2040");
                else if (code == L::NAK_CRC) snprintf(msg, sizeof(msg), "CRC error in the transfer");
                else snprintf(msg, sizeof(msg), "NAK %u from the RP2040", (unsigned)code);
                fxFail(msg);
            }
            return;
        }
        switch (reqType) {
            case L::PING: {
                protoVersion = (uint8_t)r.u8(); fxbVersion = (uint8_t)r.u8(); nChannels = (uint8_t)r.u8();
                ledsPerCh = (uint16_t)r.u16();
                opCount = (uint16_t)r.u16(); opHash = r.u32(); // the op table of its FX VM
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
            case L::OPS_GET: {
                if (!opsReply.Active()) break; // #ops ended meanwhile (link down)
                const uint32_t count = r.u16();
                const uint32_t rows = r.u8();
                if (opsStream == nullptr) opsBegin(count);
                StringBuilderStreamer& sbs = opsStream->writer();
                uint32_t last = opsNext;
                for (uint32_t k = 0; k < rows; k++) {
                    const uint32_t index = r.u8(), flags = r.u8(), fp = r.u16();
                    char name[24], sig[24];
                    r.str(name, sizeof(name));
                    r.str(sig, sizeof(sig));
                    if (opsRows++ != 0) sbs.write_json_value_separator();
                    sbs.write_json_object_begin();
                    sbs.write_jsonNumber(F("index"), index);
                    sbs.write_json_value_separator(); sbs.write_jsonString(F("name"), name);
                    sbs.write_json_value_separator(); sbs.write_jsonString(F("sig"), sig);
                    sbs.write_json_value_separator(); sbs.write_jsonNumber(F("flags"), flags);
                    sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fp"), fp);
                    sbs.write_json_object_end();
                    last = index;
                }
                opsNext = (uint16_t)(last + 1);
                if (rows == 0 || opsNext >= count) opsFinish(nullptr);
                break;
            }
            case L::PARAM_SET:
                break; // the value as clamped by the RP2040 is not needed: the range is known from the discovery
            case L::FX_BEGIN:
                if (r.u32() < fxSize) fxFail("too big for the RP2040");
                break;
            case L::FX_DATA:
                fxOff = r.u32(); // the next offset the RP2040 expects
                break;
            case L::FX_END: {
                r.u8(); // nParam: read by the discovery
                r.str(fxName, sizeof(fxName));
                fxState = FxState::Loaded;
                fxDrop();
                GlobalLogger.Info(F("FX_RP2040 - effect loaded: "), fxName);
                fxApplyEffectFps();
                paramsNewEffect();
                break;
            }
            case L::FX_DEFAULT:
                fxKeepParams = false;
                paramsNewEffect();
                break;
            case L::SETTINGS:
                appliedBrightness = (uint8_t)r.u8(); appliedMaxBrightness = (uint8_t)r.u8();
                appliedFps = (uint8_t)r.u8(); appliedFlags = (uint8_t)r.u8();
                appliedSkip = (uint16_t)r.u16(); // only in the long form (skip/reverse), else 0
                appliedOrderCount = 0;           // the byte orders as applied (only when sent)
                memset(appliedOrder, 0, sizeof(appliedOrder));
                while (r.ok && r.pos < r.len && appliedOrderCount < 16) appliedOrder[appliedOrderCount++] = (uint8_t)r.u8();
                settingsSet = 1;
#if HAS_REACTIVE_STATE_CHANGE(FX_RP2040)
                triggerStateChange(); // the settings run: HASS entities on brightness, fps, on read them again
#endif
                break;
            case L::STATUS: {
                const uint16_t id = (uint16_t)r.u16();
                resetReason = (uint8_t)r.u8(); state = (uint8_t)r.u8(); effectLoaded = (uint8_t)r.u8();
                rpEffectCrc = r.u32();
                frameUsAvg = (uint16_t)r.u16(); frameUsMax = (uint16_t)r.u16(); realFps = (uint8_t)r.u8();
                r.u8(); // limited
                settingsSet = (uint8_t)r.u8();
                rpCrcErrors = (uint16_t)r.u16();
                for (int i = 0; i < 4; i++) lastErr[i] = (uint8_t)r.u8();
                uptimeS = r.u32();
                haveOutStats = r.pos + 8 <= r.len; // newer RP2040 firmware: the output stats
                if (haveOutStats) { pioStalls = r.u32(); framesOut = r.u32(); }
                if (haveBootId && id != bootId) {
                    rebootsSeen++;
                    GlobalLogger.Warn(F("FX_RP2040 - the RP2040 rebooted, reset reason: "), resetReasonName(resetReason));
                    startSync();
                } else if (!settingsSet && !needSettings) {
                    needSettings = true; // the RP2040 lost them some other way
                }
                haveBootId = true;
                bootId = id;
                if (fxState == FxState::Check) {
                    if (fxLoadFile()) {
                        if (effectLoaded && rpEffectCrc == fxCrc) { fxState = FxState::Loaded; fxDrop(); fxApplyEffectFps(); } // it runs already
                        else fxState = FxState::Pending;
                    }
                } else if (fxState == FxState::Loaded && (!effectLoaded || rpEffectCrc != fxCrc)) {
                    fxState = FxState::Check; // lost on the RP2040 without a reboot seen here: check and send again
                    fxKeepParams = true;
                }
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
        // the effect first: the params discovered before it would be the ones of the old effect
        if (fxState == FxState::Check) { lastStatusMs = now ? now : 1; sendRequest(L::STATUS, w); return; }
        if (needFxDefault) { needFxDefault = false; sendRequest(L::FX_DEFAULT, w); return; }
        if (fxState == FxState::Pending) {
            if (!fxLoadFile()) return;
            fxOff = 0;
            fxState = FxState::Sending;
            w.u32(fxSize); w.u32(fxCrc);
            sendRequest(L::FX_BEGIN, w);
            return;
        }
        if (fxState == FxState::Sending) {
            if (fxOff < fxSize) {
                const uint32_t n = fxSize - fxOff < DALHAL_FX_RP2040_CHUNK ? fxSize - fxOff : DALHAL_FX_RP2040_CHUNK;
                w.u32(fxOff);
                for (uint32_t i = 0; i < n; i++) w.u8(fxBuf[fxOff + i]);
                sendRequest(L::FX_DATA, w);
            } else {
                sendRequest(L::FX_END, w);
            }
            return;
        }
        if (discoverIndex >= 0) { w.u8((uint32_t)discoverIndex); sendRequest(L::PARAM_GET, w); return; }
        if (needSettings) {
            needSettings = false;
            w.u8(brightness); w.u8(maxBrightness); w.u8(fps); w.u8((on ? 1 : 0) | (reverse ? 2 : 0) | (timing ? 4 : 0)); // bit 2: an older RP2040 firmware ignores it (ws2812)
            // the long form only when used: older RP2040 firmware takes 4 bytes (6 with skip, no byte orders)
            if (skip != 0 || reverse || colorOrderCount != 0) w.u16(skip);
            for (uint8_t c = 0; c < colorOrderCount; c++) w.u8(colorOrder[c]); // strand 0.., the rest GRB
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
        if (opsReply.Active()) { w.u16(opsNext); sendRequest(L::OPS_GET, w); return; }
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
        if (fxPath[0] != '\0') { sbs.write_json_value_separator(); sbs.write_jsonString(F("fx"), fxPath); }
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("brightness"), (uint32_t)brightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("maxbrightness"), (uint32_t)maxBrightness);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("fps"), (uint32_t)fps);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("on"), on);
        if (skip != 0) { sbs.write_json_value_separator(); sbs.write_jsonNumber(F("skip"), (uint32_t)skip); }
        if (reverse) { sbs.write_json_value_separator(); sbs.write_jsonBool(F("reverse"), true); }
        if (timing) { sbs.write_json_value_separator(); sbs.write_jsonString(F("timing"), TIMING_NAMES[1]); }
        if (colorOrderCount != 0) {
            char text[16 * 4] = "";
            size_t n = 0;
            bool allSame = colorOrderCount == 16;
            for (uint8_t c = 1; allSame && c < 16; c++) allSame = colorOrder[c] == colorOrder[0];
            const uint8_t shown = allSame ? 1 : colorOrderCount; // all the same: one name, as in the cfg
            for (uint8_t c = 0; c < shown; c++) n += (size_t)snprintf(text + n, sizeof(text) - n, c ? ",%s" : "%s", ColorOrderName(colorOrder[c]));
            sbs.write_json_value_separator(); sbs.write_jsonString(F("colorOrder"), text);
        }
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("link"), linkUp);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("linkDowns"), linkDowns);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("timeouts"), timeouts);
    }

}

#endif

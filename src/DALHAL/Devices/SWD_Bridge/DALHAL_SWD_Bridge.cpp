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

// SWD_BRIDGE, see DALHAL_SWD_Bridge.h

#include "DALHAL_SWD_Bridge.h"
#if defined(DALHAL_DEVICE_SWD_BRIDGE)

#include <Arduino.h> // pinMode
#include <cstring>
#include <cstdio>

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/API/WebSocket/DALHAL_WebSocketAPI_Backend.h> // WebSocketAPI::Broadcast of the current backend

#include "DALHAL_SWD_Bridge_JSON_Schema.h"

#define DALHAL_SWD_BRIDGE_SLICE_MS 20 // flash work per loop()

namespace DALHAL {

    namespace R = Drivers::SWD::RP2040;

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase SWD_Bridge::RegistryDefine = {
        Create,
        &JsonSchema::SWD_Bridge::Root,
        nullptr, // no reactive events
        &SWD_Bridge::FunctionTable
    };

    Device* SWD_Bridge::Create(DeviceCreateContext& context) { return new SWD_Bridge(context); }

    static void hex32(char* out, size_t n, uint32_t v) { snprintf(out, n, "0x%08X", (unsigned)v); }

    /** the timing of the last flash update as a JSON object: ms per phase, the file reading, the data blocks over SWD
        with the real SWD clock, all SWD cycles and the WAIT answers */
    static int formatTiming(char* out, size_t cap, const R::Flasher::Timing& t) {
        using S = R::Flasher::State;
        auto ph = [&](S s) { return (unsigned)t.phaseMs[(uint8_t)s]; };
        return snprintf(out, cap,
            "{\"rescue\":%u,\"connect\":%u,\"prepare\":%u,\"erase\":%u,\"program\":%u,\"finish\":%u,\"verify\":%u,\"restart\":%u,"
            "\"fileMs\":%u,\"swdDataMs\":%u,\"swdDataKhz\":%u,\"swdCycles\":%u,\"swdWaits\":%u}",
            ph(S::Rescue), ph(S::Connect), ph(S::Prepare), ph(S::Erase), ph(S::Program), ph(S::Finish), ph(S::Verify), ph(S::Restart),
            (unsigned)t.fileMs, (unsigned)t.dataMs, (unsigned)(t.dataMs ? t.dataCycles / t.dataMs : 0),
            (unsigned)t.cycles, (unsigned)t.waits);
    }

    // ---------------------------------------------------------------- functions

    HALOperationResult SWD_Bridge::exec_abort(Device* device) {
        SWD_Bridge& self = static_cast<SWD_Bridge&>(*device);
        if (!self.flasher.Busy()) return HALOperationResult::ExecutionFailed;
        self.flasher.Abort("aborted (#abort)");
        return HALOperationResult::Success;
    }

    HALOperationResult SWD_Bridge::read_busy(Device* device, HALValue& val) {
        val = (uint32_t)(static_cast<SWD_Bridge&>(*device).flashWasBusy ? 1 : 0);
        return HALOperationResult::Success;
    }

    /* static */ // hal/read/string/swd#probe: the IDs over SWD, the target keeps running
    HALOperationResult SWD_Bridge::readString_probe(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs) {
        (void)zcStrParameters;
        SWD_Bridge& self = static_cast<SWD_Bridge&>(*device);
        if (self.flashWasBusy) {
            sbs.write_jsonBool(F("ok"), false);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("error"), "a flash update is running");
            return HALOperationResult::Success;
        }
        self.port.Begin(self.swclkPin, self.swdioPin);
        const uint32_t c0 = self.port.Cycles();
        const R::ProbeResult r = R::Probe(self.dap);
        const uint32_t cycles = self.port.Cycles() - c0;
        self.port.End(); // both pins back to inputs
        char h[12];
        sbs.write_jsonBool(F("ok"), r.ack == Drivers::SWD::Ack::OK);
        if (r.ack != Drivers::SWD::Ack::OK) {
            sbs.write_json_value_separator(); sbs.write_jsonString(F("error"), r.error);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("ack"), Drivers::SWD::AckToString(r.ack));
        }
        hex32(h, sizeof(h), r.dpidr0); sbs.write_json_value_separator(); sbs.write_jsonString(F("core0Dpidr"), h);
        hex32(h, sizeof(h), r.dpidr1); sbs.write_json_value_separator(); sbs.write_jsonString(F("core1Dpidr"), h);
        hex32(h, sizeof(h), r.chipId); sbs.write_json_value_separator(); sbs.write_jsonString(F("chipId"), h);
        hex32(h, sizeof(h), r.cpuid);  sbs.write_json_value_separator(); sbs.write_jsonString(F("cpuid"), h);
        if (r.ack == Drivers::SWD::Ack::OK) {
            sbs.write_json_value_separator(); sbs.write_jsonBool(F("rp2040"), (r.chipId & 0x0FFFFFFF) == 0x00002927);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("revision"), (uint32_t)(r.chipId >> 28));
            sbs.write_json_value_separator(); sbs.write_jsonBool(F("halted"), r.halted);
        }
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("swdCycles"), cycles);
        return HALOperationResult::Success;
    }

    /* static */ // hal/write/string/swd#flash/fx/rp2040.uf2: writes the image (file system path) to the target
    HALOperationResult SWD_Bridge::writeString_flash(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs) {
        SWD_Bridge& self = static_cast<SWD_Bridge&>(*device);
        char path[64];
        const size_t len = zcStrParameters.Length();
        if (len == 0 || len + 2 > sizeof(path)) return HALOperationResult::InvalidArgument;
        size_t o = 0;
        if (zcStrParameters.start[0] != '/') path[o++] = '/';
        memcpy(path + o, zcStrParameters.start, len);
        path[o + len] = '\0';
        if (self.flashWasBusy) {
            sbs.write_jsonString(F("error"), "a flash update is running already");
            return HALOperationResult::ExecutionFailed;
        }
        self.port.Begin(self.swclkPin, self.swdioPin);
        if (!self.flasher.Start(path, self.runPin)) {
            self.port.End();
            sbs.write_jsonString(F("error"), self.flasher.Error());
            return HALOperationResult::ExecutionFailed;
        }
        self.flashWasBusy = true;
        GlobalLogger.Info(F("SWD_BRIDGE - flash update started: "), path);
        sbs.write_jsonString(F("flash"), "started");
        sbs.write_json_value_separator(); sbs.write_jsonString(F("path"), path);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("size"), self.flasher.ImageSize());
        return HALOperationResult::Success;
    }

    /* static */
    HALOperationResult SWD_Bridge::readString_status(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs) {
        (void)zcStrParameters;
        const SWD_Bridge& self = static_cast<const SWD_Bridge&>(*device);
        sbs.write_jsonString(F("target"), "rp2040");
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("busy"), self.flashWasBusy);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("flashCount"), self.flashCount);
        // the last flash update
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("flash"));
        sbs.write_json_object_begin();
        sbs.write_jsonString(F("state"), R::Flasher::StateToString(self.flasher.GetState()));
        if (self.flasher.GetState() != R::Flasher::State::Idle) {
            sbs.write_json_value_separator(); sbs.write_jsonString(F("path"), self.flasher.Path());
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("size"), self.flasher.ImageSize());
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("done"), self.flasher.Done());
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("ms"), self.flasher.ElapsedMs());
            sbs.write_json_value_separator(); sbs.write_jsonString(F("error"), self.flasher.Error());
            char tbuf[320];
            const int tn = formatTiming(tbuf, sizeof(tbuf), self.flasher.GetTiming());
            if (tn > 0 && (size_t)tn < sizeof(tbuf)) {
                sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("timing"));
                sbs.write(tbuf, (size_t)tn);
            }
        }
        sbs.write_json_object_end();
#if defined(DALHAL_BACKEND_PC)
        if (self.sim) {
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("sim"));
            sbs.write_json_object_begin();
            sbs.write_jsonNumber(F("rescues"), self.sim->rescues);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("reboots"), self.sim->reboots);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("romCalls"), self.sim->romCalls);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("protocolErrors"), self.sim->protocolErrors);
            sbs.write_json_value_separator(); sbs.write_jsonBool(F("appRunning"), self.sim->appRunning);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("violation"), self.sim->violation);
            char h[12];
            hex32(h, sizeof(h), self.sim->FlashCrc32(self.flasher.ImageSize()));
            sbs.write_json_value_separator(); sbs.write_jsonString(F("flashCrc32"), h);
            sbs.write_json_object_end();
        }
#endif
        return HALOperationResult::Success;
    }

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::Exec> SWD_Bridge::execFunctions[] = {
        DALHAL_FUNCTION_ENTRY("abort", SWD_Bridge::exec_abort, "stop a running flash update (the target then has no valid firmware)"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadToHALValue> SWD_Bridge::readValueFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(SWD_Bridge::read_busy, "1 = a flash update is running"),
        DALHAL_FUNCTION_ENTRY("busy", SWD_Bridge::read_busy, "1 = a flash update is running"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadString> SWD_Bridge::readStringFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(SWD_Bridge::readString_status, "JSON: target, busy, the last flash update"),
        DALHAL_FUNCTION_ENTRY("probe", SWD_Bridge::readString_probe, "JSON: the IDs read over SWD; the target keeps running"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteString> SWD_Bridge::writeStringFunctions[] = {
        DALHAL_FUNCTION_ENTRY("flash", SWD_Bridge::writeString_flash, "write a firmware image to the target: <file system path of a .uf2 or .bin>"),
    };

    constexpr DeviceFunctionTable SWD_Bridge::FunctionTable = {
        DALHAL_FUNCTION_TABLE_ENTRY(execFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(readValueFunctions),
        EmptyFunctionTable<FunctionTypes::WriteHALValue>,
        EmptyFunctionTable<FunctionTypes::BracketOpRead>,
        EmptyFunctionTable<FunctionTypes::BracketOpWrite>,
        DALHAL_FUNCTION_TABLE_ENTRY(readStringFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(writeStringFunctions),
    };

    // ---------------------------------------------------------------- device

    SWD_Bridge::SWD_Bridge(DeviceCreateContext& context) : Device(context.deviceType) {
        JsonSchema::SWD_Bridge::Extractors::Apply(context, this); // the cfg values (DALHAL_SWD_Bridge_JSON_Schema.cpp)
        if (runPin >= 0) pinMode(runPin, INPUT); // released: the pull-up of RUN on the target board
#if defined(DALHAL_BACKEND_PC)
        sim = new Drivers::SWD::RP2040SimTarget();
        port.SetSimTarget(sim);
#endif
    }

    SWD_Bridge::~SWD_Bridge() {
        port.End();
        if (runPin >= 0) pinMode(runPin, INPUT);
#if defined(DALHAL_BACKEND_PC)
        delete sim;
#endif
    }

    /** a JSON string value: quotes and backslashes escaped, control characters dropped */
    static size_t appendJsonStr(char* out, size_t pos, size_t cap, const char* s) {
        for (; s && *s && pos + 3 < cap; s++) {
            const char c = *s;
            if ((unsigned char)c < 0x20) continue;
            if (c == '"' || c == '\\') out[pos++] = '\\';
            out[pos++] = c;
        }
        out[pos] = '\0';
        return pos;
    }

    /** the result of a flash update to all WebSocket clients:
        {"type":"swd_flash","uid":"swd","state":"done|failed","path":"...","size":n,"done":n,"ms":n,"error":"...",
         "timing":{...}} */
    void SWD_Bridge::broadcastResult() {
        char msg[768];
        const std::string uidStr = decodeUID(uid);
        size_t p = (size_t)snprintf(msg, sizeof(msg), "{\"type\":\"swd_flash\",\"uid\":\"");
        p = appendJsonStr(msg, p, sizeof(msg), uidStr.c_str());
        p += (size_t)snprintf(msg + p, sizeof(msg) - p, "\",\"state\":\"%s\",\"path\":\"", R::Flasher::StateToString(flasher.GetState()));
        p = appendJsonStr(msg, p, sizeof(msg), flasher.Path());
        p += (size_t)snprintf(msg + p, sizeof(msg) - p, "\",\"size\":%u,\"done\":%u,\"ms\":%u,\"error\":\"",
                              (unsigned)flasher.ImageSize(), (unsigned)flasher.Done(), (unsigned)flasher.ElapsedMs());
        p = appendJsonStr(msg, p, sizeof(msg), flasher.Error());
        p += (size_t)snprintf(msg + p, sizeof(msg) - p, "\",\"timing\":");
        const int tn = formatTiming(msg + p, sizeof(msg) - p, flasher.GetTiming());
        if (tn <= 0 || p + (size_t)tn + 2 > sizeof(msg)) return; // can not happen with the sizes above
        p += (size_t)tn;
        msg[p++] = '}'; msg[p] = '\0';
        WebSocketAPI::Broadcast(msg);
    }

    /** runs the flasher while it is busy: steps for up to DALHAL_SWD_BRIDGE_SLICE_MS per loop, so the other
        devices still run in between (one Step is about 1 KB, the loop cadence would else set the speed) */
    void SWD_Bridge::flashLoop() {
        if (flasher.Busy()) {
            const uint32_t t0 = millis();
            do { flasher.Step(); } while (flasher.Busy() && (uint32_t)(millis() - t0) < DALHAL_SWD_BRIDGE_SLICE_MS);
            if (flasher.Busy()) return;
        }
        flashWasBusy = false;
        flashCount++;
#if defined(DALHAL_BACKEND_PC)
        if (sim && runPin >= 0) sim->RunReset(); // the sim does not see the RUN pin
#endif
        if (flasher.GetState() == R::Flasher::State::Done) {
            char msg[96];
            snprintf(msg, sizeof(msg), "%s (%u bytes, %u ms)", flasher.Path(), (unsigned)flasher.ImageSize(), (unsigned)flasher.ElapsedMs());
            GlobalLogger.Info(F("SWD_BRIDGE - flash update done, the target restarts: "), msg);
        } else {
            GlobalLogger.Error(F("SWD_BRIDGE - flash update failed: "), flasher.Error());
            flasher.ReleaseAfterFailure(); // starts what is in the flash again (the old firmware when the erase did not start)
        }
        port.End();
        broadcastResult();
    }

    void SWD_Bridge::loop() {
        if (flashWasBusy) flashLoop();
    }

    void SWD_Bridge::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("swclk"), (uint32_t)swclkPin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("swdio"), (uint32_t)swdioPin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("runpin"), (int32_t)runPin);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("target"), "rp2040");
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("busy"), flashWasBusy);
    }

}

#endif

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

#include "DALHAL_HA_DeviceEntity.h"

#include <Arduino.h> // millis

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_DeviceDiscovery.h>
#include <DALHAL/Core/Types/DALHAL_OperationResult.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

namespace DALHAL {

    HA_DeviceEntity::HA_DeviceEntity(HA_CreateFunctionContext& context) : HA_Device(context), mqttClient(context.mqttClient) {}

    HA_DeviceEntity::~HA_DeviceEntity() {
        delete fbStateEvent;
    }

    HA_DeviceEntity* HA_DeviceEntity::findHassDevice(const ZeroCopyString& zcHassUid) {
        if (zcHassUid.Equals(this->hass_uid.c_str())) {
            return this;
        }
        return nullptr;
    }

    HALOperationResult HA_DeviceEntity::ha_apply(const ZeroCopyString& zcVal) {
        return HALOperationResult::UnsupportedOperation;
    }

    bool HA_DeviceEntity::HassRestoreState(const ZeroCopyString& zcVal) {
        if (!restoreEnabled || !restoreWaiting || restoreDone) return false; // restore off, not in the window, or already restored
        restoreDone = true;
        resendPending = false; // ha_apply sends the state
        const std::string msg = hass_uid + " = " + zcVal.ToString();
        GlobalLogger.Info(F("HASS - restore from the broker: "), msg.c_str());
        const HALOperationResult res = ha_apply(zcVal);
        if (res != HALOperationResult::Success) {
            GlobalLogger.Warn(F("HASS - restore failed: "), (hass_uid + " " + DALHAL::ToStdString(HALOperationResultToString(res))).c_str());
        }
        return true;
    }

    // ── availability and diagnostics ───────────────────────────────────────────────────────────────────────────

    void HA_DeviceEntity::SetOnline(bool online, HALOperationResult why) {
        if (online == wasOnline) return;
        HA_DeviceDiscovery::SetAvailability(mqttClient, hass_uid.c_str(), wasOnline, online);
        if (wasOnline != online) {
            GlobalLogger.Error(online ? F("HASS - could not send availability online: ") : F("HASS - could not send availability offline: "), hass_uid.c_str());
            return;
        }
        if (online) {
            GlobalLogger.Info(F("HASS - online: "), hass_uid.c_str());
        } else {
            std::string msg = hass_uid + " (the read of the source failed: " + DALHAL::ToStdString(HALOperationResultToString(why)) + ")";
            GlobalLogger.Warn(F("HASS - offline: "), msg.c_str());
        }
    }

    void HA_DeviceEntity::ReadDone(HALOperationResult res) {
        statReads++;
        if (res != HALOperationResult::Success) {
            statReadFails++;
            lastReadRes = res;
            SetOnline(false, res);
        } else {
            SetOnline(true);
        }
    }

    bool HA_DeviceEntity::PublishState(const HALValue& val) {
        const bool ok = HA_DeviceDiscovery::SendState(mqttClient, hass_uid.c_str(), val);
        if (ok) { statSent++; lastSendMs = millis(); }
        else {
            statSendFails++;
            GlobalLogger.Error(F("HASS - could not send the state: "), hass_uid.c_str());
        }
        return ok;
    }

    bool HA_DeviceEntity::PublishState(const char* state_cStr, uint32_t length) {
        const bool ok = HA_DeviceDiscovery::SendState(mqttClient, hass_uid.c_str(), state_cStr, length);
        if (ok) { statSent++; lastSendMs = millis(); }
        else {
            statSendFails++;
            GlobalLogger.Error(F("HASS - could not send the state: "), hass_uid.c_str());
        }
        return ok;
    }

    void HA_DeviceEntity::PrintAvailabilityStats(StringBuilderStreamer& sbs) {
        sbs.write_json_value_separator(); sbs.write_jsonString(F("hass_uid"), hass_uid.c_str());
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("online"), wasOnline);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("reads"), statReads);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("readFails"), statReadFails);
        if (statReadFails != 0) {
            sbs.write_json_value_separator(); sbs.write_jsonString(F("lastReadError"), HALOperationResultToString(lastReadRes));
        }
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("sent"), statSent);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("sendFails"), statSendFails);
        if (statSent != 0) {
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("lastSentAgoMs"), (uint32_t)(millis() - lastSendMs));
        }
    }

    // ── command feedback ────────────────────────────────────────────────────────────────────────────────────────────

    void HA_DeviceEntity::FeedbackSetup(Device* target) {
        delete fbStateEvent;
        fbStateEvent = nullptr;
        fbTarget = target;
        if (fbTarget == nullptr) return;
        ZeroCopyString zcEvent("StateChange");
        if (fbTarget->Get_ReactiveEvent(zcEvent, &fbStateEvent) != HALOperationResult::Success) {
            fbStateEvent = nullptr; // the target gives no state feedback: the commanded state is published at once
        }
        fbReportSeq = DeviceReports::Seq(fbTarget);
    }

    void HA_DeviceEntity::FeedbackBegin(const char* command) {
        fbCommand = (command != nullptr) ? command : "";
        fbReportSeq = DeviceReports::Seq(fbTarget);
        fbStartMs = millis();
        fbPending = false;
    }

    bool HA_DeviceEntity::newReport(DeviceReports::Level& level, std::string& text) {
        if (fbTarget == nullptr) return false;
        const uint32_t seq = DeviceReports::Seq(fbTarget);
        if (seq == fbReportSeq) return false;
        fbReportSeq = seq;
        return DeviceReports::Last(fbTarget, level, text);
    }

    void HA_DeviceEntity::FeedbackAfter(HALOperationResult res) {
        DeviceReports::Level level;
        std::string text;
        const bool reported = newReport(level, text);
        if (res != HALOperationResult::Success) {
            // refused at once: the explanation of the target if it gave one, else the result code
            PublishTargetState();
            if (reported) { SendAttributes(DeviceReports::LevelToString(level == DeviceReports::Level::Info ? DeviceReports::Level::Error : level), text.c_str()); }
            else { SendAttributes("error", ("the target answered: " + ToStdString(HALOperationResultToString(res))).c_str()); }
            fbPending = false;
            return;
        }
        if (fbStateEvent == nullptr) {
            // no state feedback from the target: the command was given, that is all that is known
            if (reported) { SendAttributes(DeviceReports::LevelToString(level), text.c_str()); }
            else { SendAttributes("ok", "done (the target gives no feedback)"); }
            fbPending = false;
            return;
        }
        if (reported && level != DeviceReports::Level::Info) {
            // e.g. "already at set": nothing is driven, no StateChange will come
            PublishTargetState();
            SendAttributes(DeviceReports::LevelToString(level), text.c_str());
            fbPending = false;
            return;
        }
        fbPending = true; // the answer comes with the StateChange of the target, a report, or the timeout
    }

    void HA_DeviceEntity::FeedbackLoop() {
        const bool stateChanged = (fbStateEvent != nullptr) && fbStateEvent->CheckForEvent();
        DeviceReports::Level level;
        std::string text;
        const bool reported = newReport(level, text);

        if (stateChanged) {
            PublishTargetState(); // also a change that was not commanded from HASS (script, button, cfg reload)
        }
        if (!fbPending) {
            // a report that is not the answer to a command of this entity (another entity on the same target, a
            // script, a button): consumed (newReport), not sent, the attributes keep the answer of the last command
            return;
        }
        if (stateChanged) {
            fbPending = false;
            if (reported) { SendAttributes(level == DeviceReports::Level::Info ? "ok" : DeviceReports::LevelToString(level), text.c_str()); }
            else { SendAttributes("ok", "done"); }
            return;
        }
        if (reported) {
            // the command ended without a state change (timeout, already there, ...)
            fbPending = false;
            PublishTargetState();
            SendAttributes(DeviceReports::LevelToString(level), text.c_str());
            return;
        }
        if ((millis() - fbStartMs) > DALHAL_HA_FEEDBACK_TIMEOUT_MS) {
            fbPending = false;
            PublishTargetState();
            SendAttributes("error", "no answer from the target (no state change and no report within " DALHAL_HA_FEEDBACK_TIMEOUT_STR ")");
        }
    }

    namespace {
        void appendJsonString(std::string& out, const char* s) {
            out += '"';
            for (; s != nullptr && *s != '\0'; ++s) {
                const char c = *s;
                if (c == '"' || c == '\\') { out += '\\'; out += c; }
                else if (c == '\n') { out += "\\n"; }
                else if (c == '\r') { out += "\\r"; }
                else if (c == '\t') { out += "\\t"; }
                else if ((unsigned char)c < 0x20) { out += ' '; }
                else { out += c; }
            }
            out += '"';
        }
    }

    bool HA_DeviceEntity::SendAttributes(const char* result, const char* message) {
        std::string json = "{\"result\":";
        appendJsonString(json, result);
        json += ",\"message\":";
        appendJsonString(json, message);
        json += ",\"command\":";
        appendJsonString(json, fbCommand.c_str());
        json += '}';
        const bool ok = HA_DeviceDiscovery::SendAttributes(mqttClient, hass_uid.c_str(), json);
        if (!ok) {
            GlobalLogger.Error(F("could not send the command answer (attributes) to HASS: "), hass_uid.c_str());
        }
        return ok;
    }

}

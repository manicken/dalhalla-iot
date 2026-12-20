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

#pragma once

#include <PubSubClient.h>
#include <string>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_CachedDeviceAccess.h>
#include <DALHAL/Core/Types/DALHAL_DeviceReport.h>
#include <DALHAL/Core/Reactive/DALHAL_ReactiveEvent.h>
#include "DALHAL_HA_Device.h"

namespace DALHAL {

    class HA_DeviceEntity : public HA_Device {
    public:

        HA_DeviceEntity(HA_CreateFunctionContext& context);
        
        PubSubClient& mqttClient;
        std::string hass_uid;
        /** a feedback entity (sensor <hass_uid>_fb) was sent with the discovery: its config topic is kept by the
            cleanup (HomeAssistant::MqttOnPublishHeaderCallback) */
        bool hasFeedbackEntity = false;

        virtual HALOperationResult ha_apply(const ZeroCopyString& zcVal);

        HA_DeviceEntity* findHassDevice(const ZeroCopyString& zcHassUid) override;

        ~HA_DeviceEntity() override;

        void HassResend() override { wasOnline = false; resendPending = true; }
        // all entities wait in the window (one without restore on the same target would else send the old state)
        void HassRestore(bool begin) override { restoreWaiting = begin; restoreDone = false; }
        /** the retained state of this entity at the broker, received in the restore window: applied to the target
            as a command from HASS (switch, number), at most once per window; false = not restored here */
        bool HassRestoreState(const ZeroCopyString& zcVal);

    protected:
        // ── availability and diagnostics (sensor, binary sensor: the entities with an availability_topic) ───────
        // "online"/"offline" is retained, so HASS finds it at the broker after its own restart; HassResend() sends
        // it and the state again. The counters are shown in hal/config/list (PrintAvailabilityStats).
        bool wasOnline = false;
        bool resendPending = false;
        uint32_t statReads = 0;
        uint32_t statReadFails = 0;
        uint32_t statSent = 0;
        uint32_t statSendFails = 0;
        uint32_t lastSendMs = 0;
        HALOperationResult lastReadRes = HALOperationResult::Success;
        /** the availability when it changes; why = the read result that made it offline (logged) */
        void SetOnline(bool online, HALOperationResult why = HALOperationResult::Success);
        /** a read of the source: counted, and the availability follows it */
        void ReadDone(HALOperationResult res);
        /** the state to HASS, counted and logged when it fails */
        bool PublishState(const HALValue& val);
        bool PublishState(const char* state_cStr, uint32_t length);
        /** true once: HassResend() was called (consumed) */
        bool TakeResend() { if (restoreWaiting) { return false; } const bool r = resendPending; resendPending = false; return r; }
        /** set by the schema (switch, number: "restore", default true): the state is restored from the broker */
        bool restoreEnabled = false;
        /** in the restore window: the own state is not sent yet (it would overwrite the retained one) */
        bool restoreWaiting = false;
        /** restored in this window (a second retained state for the same entity is ignored) */
        bool restoreDone = false;
        void PrintAvailabilityStats(StringBuilderStreamer& sbs);

    protected:
        // ── command feedback to HomeAssistant (switch, number, button) ──────────────────────────────────────────────
        // A command from HASS is only started by the write to the target (a latching relay drives its coil for a
        // while), so the entity does not report the commanded state: it follows the target. Every command gets an
        // answer on the json_attributes_topic of the entity ({"result":"ok|info|warning|error","message":...,
        // "command":...}): the explanation when the state in HASS does not change (bounces back), and an empty
        // attribute means the DALHAL device itself did not answer. The message is the report of the target
        // (DeviceReports: "set reached after 85 ms", "already at set ...", "motion timeout ...").

        /** in begin() (all devices exist): the target and its StateChange event (none = no state feedback) */
        void FeedbackSetup(Device* target);
        /** before the write/exec: remembers the report seq of the target (a report posted during the write counts) */
        void FeedbackBegin(const char* command);
        /** after the write/exec: a failed write, or no state feedback: answered at once (the state is published by
            the caller); else the answer comes from FeedbackLoop() */
        void FeedbackAfter(HALOperationResult res);
        /** in loop(): the target StateChange (also changes not commanded from HASS) -> PublishTargetState(), a new
            report or no answer within DALHAL_HA_FEEDBACK_TIMEOUT_MS ends a pending command */
        void FeedbackLoop();
        /** the state of the target to HASS (read from it), called by FeedbackLoop(); nothing for a button */
        virtual void PublishTargetState() {}
        bool HasStateFeedback() const { return fbStateEvent != nullptr; }
        /** the json_attributes_topic payload; message = nullptr: the last report of the target when it is new */
        bool SendAttributes(const char* result, const char* message);

    private:
        Device* fbTarget = nullptr;
        ReactiveEvent* fbStateEvent = nullptr;
        uint32_t fbReportSeq = 0;
        uint32_t fbStartMs = 0;
        bool fbPending = false;
        std::string fbCommand;
        /** the new report of the target since FeedbackBegin, false = none */
        bool newReport(DeviceReports::Level& level, std::string& text);
    };

#ifndef DALHAL_HA_FEEDBACK_TIMEOUT_MS
/** a pending command (waits for the target StateChange) is answered with an error after this time; longer than the
    timeouts of the targets (LatchingRelay default 500 ms, Actuator 10 s), so their own explanation comes first */
#define DALHAL_HA_FEEDBACK_TIMEOUT_MS 15000
#define DALHAL_HA_FEEDBACK_TIMEOUT_STR "15 s" // for the message, keep in step with the value above
#endif
#ifndef DALHAL_HA_FEEDBACK_TIMEOUT_STR
#define DALHAL_HA_FEEDBACK_TIMEOUT_STR "the feedback timeout"
#endif

}
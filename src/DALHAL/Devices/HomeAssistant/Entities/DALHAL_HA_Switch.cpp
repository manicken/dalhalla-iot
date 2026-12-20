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

#include "DALHAL_HA_Switch.h"
#include <Arduino.h> // Serial

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_DeviceDiscovery.h>
#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_PubSubClient_JsonWriter.h>
#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_CountingPubSubClient.h>
#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_Constants.h>

#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Config_Strings.h>

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Core/JsonConfig/DALHAL_ArduinoJSON_ext.h>

#include <DALHAL/Devices/HomeAssistant/DALHAL_HA_CreateFunctionContext.h>

#include "DALHAL_HA_Switch_JSON_Schema.h"

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase HA_Switch::RegistryDefine = {
        Create,
        &JsonSchema::HA_Switch::Root,
        &HA_Switch::FunctionTable
    };
    
    /* override */
    const Registry::DefineBase* HA_Switch::GetRegistryDefine() {
        return &RegistryDefine;
    }

    constexpr FunctionEntry<FunctionTypes::ReadToHALValue> HA_Switch::readValueFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(HALValue_primary_read, "read from the target device, if it's defined")
    };

    constexpr FunctionEntry<FunctionTypes::WriteHALValue> HA_Switch::writeValueFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY_WITH_VAL_TYPE(HALValue_primary_write, "write the value to HomeAssistant, also write the value to target if it's defined", FunctionValueType::_Number_),
    };

    constexpr DeviceFunctionTable HA_Switch::FunctionTable = {
        EmptyFunctionTable<FunctionTypes::Exec>,

        DALHAL_FUNCTION_TABLE_ENTRY(readValueFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(writeValueFunctions),

        EmptyFunctionTable<FunctionTypes::BracketOpRead>,
        EmptyFunctionTable<FunctionTypes::BracketOpWrite>,

        EmptyFunctionTable<FunctionTypes::ReadString>,
        EmptyFunctionTable<FunctionTypes::WriteString>,
    };

    #define DALHAL_HA_SWITCH_PAYLOAD_OFF "OFF"
    #define DALHAL_HA_SWITCH_PAYLOAD_ON "ON"
    const char* HA_Switch::PAYLOAD_OFF = DALHAL_HA_SWITCH_PAYLOAD_OFF;
    const char* HA_Switch::PAYLOAD_ON = DALHAL_HA_SWITCH_PAYLOAD_ON;

    void HA_Switch::SendDeviceDiscovery(PubSubClient& mqtt, const HA_DD_Context& ctx) {
        HA_DeviceDiscovery::SendCommandTopicCfg(mqtt, ctx); // adds , before
        HA_DeviceDiscovery::SendAttributesTopicCfg(mqtt, ctx); // adds , before: the answer to each command (HA_DeviceEntity feedback)

        PSC_JsonWriter::printf_str(mqtt, ",\n" JSON("payload_on":"%s"), HA_Switch::PAYLOAD_ON);
        PSC_JsonWriter::printf_str(mqtt, ",\n" JSON("payload_off":"%s"), HA_Switch::PAYLOAD_OFF);

        HA_DeviceDiscovery::SendStateTopicCfg(mqtt, ctx); // adds , before
    }

    Device* HA_Switch::Create(DeviceCreateContext& context) {
        return new HA_Switch(static_cast<HA_CreateFunctionContext&>(context));
    }
    
    HA_Switch::HA_Switch(HA_CreateFunctionContext& context) : HA_DeviceEntity(context) {
        JsonSchema::HA_Switch::Extractors::Apply(context, this);
    }
    
    HA_Switch::~HA_Switch() {
        delete cda;
        delete cde;
    }

    void HA_Switch::PrintTo(StringBuilderStreamer& sbs) {
        //String ret = Device::ToString();
        Device::PrintTo(sbs);
        //return ret;
    }

    HALOperationResult HA_Switch::HALValue_primary_read(Device* device, HALValue& val) {
        HA_Switch& self = static_cast<HA_Switch&>(*device);
        if (self.cda != nullptr) {
            return self.cda->ReadSimple(val);
        }
        return HALOperationResult::UnsupportedOperation;
    }
    HALOperationResult HA_Switch::HALValue_primary_write(Device* device, const HALValue& val) {
        HA_Switch& self = static_cast<HA_Switch&>(*device);

        if (!val.isBoolCompatible()) {
            GlobalLogger.Error(F("HA_Switch::write !val.isBoolCompatible(): "), val.typeToString());
            return HALOperationResult::WriteValueNaN;
        }


        bool state = val.toBool();
        uint32_t state_cStr_Length = (state ? sizeof(DALHAL_HA_SWITCH_PAYLOAD_ON) : sizeof(DALHAL_HA_SWITCH_PAYLOAD_OFF)) - 1;
        const char* state_cStr = state ? DALHAL_HA_SWITCH_PAYLOAD_ON : DALHAL_HA_SWITCH_PAYLOAD_OFF;
        bool success = HA_DeviceDiscovery::SendState(self.mqttClient, self.hass_uid.c_str(), state_cStr, state_cStr_Length, true); // retained, as sendSwitchState

        if (success == false) { 
            return HALOperationResult::ExecutionFailed;
        }
        
        if (self.cda != nullptr) {
            return self.cda->WriteSimple(val);
        }
        return HALOperationResult::UnsupportedOperation;
    };

    void HA_Switch::begin() {
        FeedbackSetup(cda != nullptr ? cda->GetDevice() : (cde != nullptr ? cde->GetDevice() : nullptr)); // follows the StateChange of the target when it has one (LatchingRelay, Actuator, ...)
        resendPending = true; // the first state: without it HASS shows "unknown" (the flash / flash-off buttons) until the first command
    }

    void HA_Switch::loop() {
        if (TakeResend()) { PublishTargetState(); } // start, MQTT reconnect, HASS restart (birth message)
        FeedbackLoop();
    }

    namespace {
        bool sendSwitchState(PubSubClient& mqtt, const char* hass_uid, bool state) {
            const char* state_cStr = state ? DALHAL_HA_SWITCH_PAYLOAD_ON : DALHAL_HA_SWITCH_PAYLOAD_OFF;
            const uint32_t len = (state ? sizeof(DALHAL_HA_SWITCH_PAYLOAD_ON) : sizeof(DALHAL_HA_SWITCH_PAYLOAD_OFF)) - 1;
            return HA_DeviceDiscovery::SendState(mqtt, hass_uid, state_cStr, len, true); // retained: HASS finds it after its own restart
        }
    }

    /** the real state of the target (a latching relay: its feedback/latched position); nothing when it is not known
        (moving, timeout fault, unknown position): the state in HASS then stays, the attributes explain why */
    void HA_Switch::PublishTargetState() {
        if (momentary) { sendSwitchState(mqttClient, hass_uid.c_str(), false); return; }
        if (cda == nullptr) return;
        HALValue val;
        if (cda->ReadSimple(val) != HALOperationResult::Success) return;
        if (!val.isBoolCompatible()) return;
        const int32_t v = val.toInt();
        if (v != 0 && v != 1) return;
        if (sendSwitchState(mqttClient, hass_uid.c_str(), v == 1) == false) {
            GlobalLogger.Error(F("HA_Switch: could not send the state to HASS: "), hass_uid.c_str());
        }
    }

    HALOperationResult HA_Switch::ha_apply(const ZeroCopyString& zcVal) {
        const std::string command = zcVal.ToString();
        FeedbackBegin(command.c_str());
        // the target was not found when the cfg was loaded (unknown uid, or a device later in the cfg)
        if (momentary ? (cde == nullptr) : (cda == nullptr)) {
            GlobalLogger.Error(F("HA_Switch: no target device, command ignored: "), hass_uid.c_str());
            SendAttributes("error", "no target device (not found when the cfg was loaded)");
            return HALOperationResult::DeviceNotFound;
        }
        if (momentary) {
            sendSwitchState(mqttClient, hass_uid.c_str(), false);
            const HALOperationResult res = cde->Exec();
            FeedbackAfter(res);
            return res;
        }
        bool on;
        if (zcVal.Equals(HA_Switch::PAYLOAD_ON)) { on = true; }
        else if (zcVal.Equals(HA_Switch::PAYLOAD_OFF)) { on = false; }
        else {
            SendAttributes("error", "unknown command, expected ON or OFF");
            PublishTargetState();
            return HALOperationResult::UnsupportedCommand;
        }
        HALValue valState;
        valState.set(on);
        const HALOperationResult res = cda->WriteSimple(valState);
        if (res == HALOperationResult::Success && !HasStateFeedback()) {
            // no feedback from the target: the commanded state is all that is known (as before)
            if (sendSwitchState(mqttClient, hass_uid.c_str(), on) == false) {
                FeedbackAfter(res);
                return HALOperationResult::ExecutionFailed;
            }
        }
        // with feedback the state is published when the target reached it (FeedbackLoop), or the attributes say why not
        FeedbackAfter(res);
        return res;
    }

}
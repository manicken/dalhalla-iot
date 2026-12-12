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

#include "DALHAL_HA_DeviceDiscovery.h"

#include "DALHAL_PubSubClient_JsonWriter.h"

#include <cstdarg> // variadic
#include <cstring> // strlen
#include <string>

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_Constants.h>
#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_CountingPubSubClient.h>

#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
//#include <DALHAL/Core/JsonConfig/DALHAL_ArduinoJSON_ext.h>
#include <DALHAL/Support/DALHAL_Logger.h>

#include <System/DeviceUID.h> // getDeviceUID

namespace DALHAL
{
    uint32_t HA_DeviceDiscovery::failedSendCount = 0;


    void HA_DeviceDiscovery::SubscribeToCleanupTopic(PubSubClient& mqtt) {
        mqtt.subscribe_fmt(DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_CLEANUP_SUBSCRIBE_TOPIC_FMT, /*QoS*/0, DeviceUID::Get());
        if (DeviceUID::Overridden()) {
            // also subscribe to raw device id topics for cleanup
            // if using device id override
            char temp[13];
            DeviceUID::Get(temp);
            mqtt.subscribe_fmt(DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_CLEANUP_SUBSCRIBE_TOPIC_FMT, /*QoS*/0, temp);
        }
    }

    void HA_DeviceDiscovery::SubscribeToCommandTopic(PubSubClient& mqtt) {
        mqtt.subscribe_fmt(DALHAL_DEV_HOME_ASSISTANT_DD_COMMAND_SUBSCRIBE_TOPIC_FMT,/*QoS*/0, DeviceUID::Get());
    }
    /** used by both the dry run counter and the real send */
    void HA_DeviceDiscovery::SendDiscoveryPayload(PubSubClient& psc, const HA_DD_Context& ctx, HADiscoveryWriteFn entityWriter) {
        psc.write('{'); // start of json object
        psc.write('\n'); // easier debug prints
        //if (jsonObjGlobal.isNull() == false)
        HA_DeviceDiscovery::SendDeviceGroupData(psc, ctx);
        HA_DeviceDiscovery::SendBaseData(psc, ctx);
        if (entityWriter)
            entityWriter(psc, ctx);
        psc.write('}'); // end of json object
    }

    void HA_DeviceDiscovery::SendDiscovery(PubSubClient& mqtt, const HA_DD_Context& ctx, HADiscoveryWriteFn entityWriter) {
        if (ctx.cStr_hass_prev_uid != nullptr &&
            ctx.cStr_hass_prev_uid[0] != '\0' &&
            (strcmp(ctx.cStr_hass_prev_uid, ctx.cStr_hass_uid) != 0)) {
            RemoveCfgTopic(mqtt, ctx.cStr_type, ctx.cStr_hass_prev_uid);
            delay(250);
        }
        // first dry run to calculate payload size
        CountingPubSubClient dryRunPSC;
        SendDiscoveryPayload(dryRunPSC, ctx, entityWriter);

        // second real send 
        /*Serial.printf("\r\nHASS DD - prepare to send (payloadsize=%d):" DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_TOPIC_FMT "\r\n",
            dryRunPSC.count, ctx.cStr_type, unitDeviceUID_MSB, unitDeviceUID_LSB, ctx.cStr_deviceId, ctx.cStr_entity_uid
        );*/

        if (mqtt.connected() == false) {
            failedSendCount++;
            GlobalLogger.Error(F("could NOT Begin Publish discovery because of disconnected"));
            return; // no point of continue here
        }
        bool couldBeginPublish = mqtt.beginPublish_fmt(
            dryRunPSC.count, /*retained*/true,
            DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_TOPIC_FMT, 
            ctx.cStr_type, DeviceUID::Get(), ctx.cStr_hass_uid
        );
        
        const char* cfgTopicOut_cStrStart = mqtt.lastTxTopic();
        const char* cfgTopicOut_cStrEnd = cfgTopicOut_cStrStart + mqtt.lastTxTopicLength();
        ZeroCopyString zcCfgTopic(cfgTopicOut_cStrStart, cfgTopicOut_cStrEnd);

        if (couldBeginPublish == false) {
            failedSendCount++;
            GlobalLogger.Error(F("could NOT Begin Publish discovery:"), zcCfgTopic);
            return; // no point of continue here
        }
        SendDiscoveryPayload(mqtt, ctx, entityWriter);
        
        if (mqtt.endPublish()) {
            GlobalLogger.Info(F("sent discovery: "), zcCfgTopic);
        } else {
            failedSendCount++;
            GlobalLogger.Error(F("could NOT send discovery: "), zcCfgTopic);
        }
        
    }

    void HA_DeviceDiscovery::SendStateTopicCfg(PubSubClient& mqtt, const HA_DD_Context& ctx) {
        mqtt.printf(",\n" JSON("state_topic":) "\"" DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_FMT "\"", DeviceUID::Get(), ctx.cStr_hass_uid, DALHAL_DEV_HOME_ASSISTANT_DD_STATE_TOPIC_TAIL);
    }

    void HA_DeviceDiscovery::SendCommandTopicCfg(PubSubClient& mqtt, const HA_DD_Context& ctx) {
        mqtt.printf(",\n" JSON("command_topic":) "\"" DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_FMT "\"", DeviceUID::Get(), ctx.cStr_hass_uid, DALHAL_DEV_HOME_ASSISTANT_DD_COMMAND_TOPIC_TAIL);
    }

    void HA_DeviceDiscovery::SendAttributesTopicCfg(PubSubClient& mqtt, const HA_DD_Context& ctx) {
        mqtt.printf(",\n" JSON("json_attributes_topic":) "\"" DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_FMT "\"", DeviceUID::Get(), ctx.cStr_hass_uid, DALHAL_DEV_HOME_ASSISTANT_DD_ATTRIBUTES_TOPIC_TAIL);
    }

    namespace {
        /** the entity part of the feedback sensor (ctx.cStr_hass_uid = "<hass_uid of the command entity>_fb") */
        void SendFeedbackEntityCfg(PubSubClient& mqtt, const HA_DD_Context& ctx) {
            const size_t len = strlen(ctx.cStr_hass_uid);
            const size_t sfx = sizeof(DALHAL_DEV_HOME_ASSISTANT_DD_FEEDBACK_UID_SUFFIX) - 1;
            const int baseLen = (int)(len > sfx ? len - sfx : len); // the hass_uid of the command entity
            mqtt.printf(",\n\"state_topic\":\"" DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_ZEROCOPYSTR_FMT "\"",
                DeviceUID::Get(), baseLen, ctx.cStr_hass_uid, DALHAL_DEV_HOME_ASSISTANT_DD_ATTRIBUTES_TOPIC_TAIL);
            mqtt.printf(",\n\"json_attributes_topic\":\"" DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_ZEROCOPYSTR_FMT "\"",
                DeviceUID::Get(), baseLen, ctx.cStr_hass_uid, DALHAL_DEV_HOME_ASSISTANT_DD_ATTRIBUTES_TOPIC_TAIL);
            // the state of a HASS sensor is at most 255 characters
            mqtt.print(",\n\"value_template\":\"{{ (value_json.result ~ ': ' ~ value_json.message)[:255] }}\"");
            mqtt.print(",\n\"icon\":\"" DALHAL_DEV_HOME_ASSISTANT_DD_FEEDBACK_ICON "\"");
            // the same answer twice (e.g. the same timeout again) still updates "last updated" in HASS
            mqtt.print(",\n\"force_update\":true");
        }
    }

    void HA_DeviceDiscovery::SendFeedbackDiscovery(PubSubClient& mqtt, const HA_DD_Context& ctx) {
        if (ctx.cStr_hass_uid == nullptr) return;
        const std::string uid = std::string(ctx.cStr_hass_uid) + DALHAL_DEV_HOME_ASSISTANT_DD_FEEDBACK_UID_SUFFIX;
        std::string prevUid;
        if (ctx.cStr_hass_prev_uid != nullptr && ctx.cStr_hass_prev_uid[0] != '\0') {
            prevUid = std::string(ctx.cStr_hass_prev_uid) + DALHAL_DEV_HOME_ASSISTANT_DD_FEEDBACK_UID_SUFFIX;
        }
        const std::string name = std::string((ctx.cStr_name != nullptr) ? ctx.cStr_name : ctx.cStr_hass_uid) + DALHAL_DEV_HOME_ASSISTANT_DD_FEEDBACK_NAME_SUFFIX;
        JsonObject noExtraDiscovery; // the discovery extras of the command entity (device_class, ...) do not fit a sensor
        HA_DD_Context fbCtx(uid.c_str(), prevUid.empty() ? nullptr : prevUid.c_str(), "sensor", name.c_str(),
            ctx.cStr_groupID, ctx.cStr_groupName, noExtraDiscovery);
        SendDiscovery(mqtt, fbCtx, SendFeedbackEntityCfg);
    }

    bool HA_DeviceDiscovery::SendAttributes(PubSubClient& mqtt, const char* hass_uid_cStr, const std::string& json) {
        // retained: the feedback entity shows the answer to the last command also after a restart of HASS
        bool res = mqtt.beginPublish_fmt(json.length(), /*retained*/true,
            DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_FMT,
            DeviceUID::Get(),
            hass_uid_cStr,
            DALHAL_DEV_HOME_ASSISTANT_DD_ATTRIBUTES_TOPIC_TAIL
        );
        if (res == false) {
            return false;
        }
        if (mqtt.write((const uint8_t*)json.data(), json.length()) != json.length()) { return false; }
        return mqtt.endPublish();
    }

    void HA_DeviceDiscovery::SendAvailabilityTopicCfg(PubSubClient& mqtt, const HA_DD_Context& ctx) {
        mqtt.printf(",\n" JSON("availability_topic":) "\"" DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_FMT "\"", DeviceUID::Get(), ctx.cStr_hass_uid, DALHAL_DEV_HOME_ASSISTANT_DD_STATUS_TOPIC_TAIL);
        
        mqtt.write(','); mqtt.write('\n'); PSC_JsonWriter::kv(mqtt, "payload_available", DALHAL_DEV_HOME_ASSISTANT_DD_AVAILABILITY_ONLINE); 
        mqtt.write(','); mqtt.write('\n'); PSC_JsonWriter::kv(mqtt, "payload_not_available", DALHAL_DEV_HOME_ASSISTANT_DD_AVAILABILITY_OFFLINE);
    }

    void HA_DeviceDiscovery::SendBaseData(PubSubClient& mqtt, const HA_DD_Context& ctx) {

        // optional parameters
        if (ctx.jsonObj_discovery.size() != 0) {
            PSC_JsonWriter::SendAllItems(mqtt, ctx.jsonObj_discovery);
            mqtt.write(',');
            mqtt.write('\n');
        }
        
        mqtt.printf(JSON("unique_id":) "\"" DALHAL_DEV_HOME_ASSISTANT_DD_UNIQUE_ID_FMT "\",\n", DeviceUID::Get(), ctx.cStr_hass_uid);
        if (ctx.cStr_hass_prev_uid != nullptr && ctx.cStr_hass_prev_uid[0] != '\0') { // quick zero length check
            mqtt.printf(JSON("previous_unique_id":) "\"" DALHAL_DEV_HOME_ASSISTANT_DD_UNIQUE_ID_FMT "\",\n", DeviceUID::Get(), ctx.cStr_hass_prev_uid);
        }
        PSC_JsonWriter::kv(mqtt, "name", ctx.cStr_name);
    }

    void HA_DeviceDiscovery::SendDeviceGroupData(PubSubClient& mqtt, const HA_DD_Context& ctx) {
        const char* jsonFmt = JSON(
            "device": {\n
            "identifiers": ["%s"],\n
            "name": "%s"},\n
        );
        mqtt.printf(jsonFmt, ctx.cStr_groupID, ctx.cStr_groupName);
        // vs
        //PSC_JsonWriter::printf_str(mqtt, jsonFmt, ctx.cStr_groupID, ctx.cStr_groupName);
    }


    void HA_DeviceDiscovery::SetAvailability(PubSubClient& mqtt, const char* hass_uid_cStr, bool& wasOnline, bool online) {
        if (online == wasOnline) return;
        
        uint32_t pLength = (online ? sizeof(DALHAL_DEV_HOME_ASSISTANT_DD_AVAILABILITY_ONLINE)
                : sizeof(DALHAL_DEV_HOME_ASSISTANT_DD_AVAILABILITY_OFFLINE)) - 1;

        // retained: HASS reads the availability at the broker after its own restart (else the entity stays
        // "unavailable" until the availability changes again)
        mqtt.beginPublish_fmt(pLength, /*retained*/true, 
            DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_FMT, 

            DeviceUID::Get(), 
            hass_uid_cStr, 
            DALHAL_DEV_HOME_ASSISTANT_DD_STATUS_TOPIC_TAIL
        );
        
        mqtt.print(online ? DALHAL_DEV_HOME_ASSISTANT_DD_AVAILABILITY_ONLINE
                : DALHAL_DEV_HOME_ASSISTANT_DD_AVAILABILITY_OFFLINE);
        
        bool success = mqtt.endPublish();

        if (success) {
            wasOnline = online;
        }
    }

    bool HA_DeviceDiscovery::SendState(PubSubClient& mqtt, const char* hass_uid_cStr, const HALValue val, bool retained/* = false*/) {
        CountingPubSubClient count_psc; // use this to avoid placing value string on heap just to know it's size
        PrintHALValue(val, count_psc); // this allways success so no need to check if the print was success

        bool res = mqtt.beginPublish_fmt(count_psc.count, retained, 
            DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_FMT, 

            DeviceUID::Get(),
            hass_uid_cStr,
            DALHAL_DEV_HOME_ASSISTANT_DD_STATE_TOPIC_TAIL
        );
        if (res == false) {
            return false;
        }
        if (PrintHALValue(val, mqtt) == 0) { return false; }

        return mqtt.endPublish();
    }

    bool HA_DeviceDiscovery::SendState(PubSubClient& mqtt, const char* hass_uid_cStr, const char* state_cStr, uint32_t state_cStr_length, bool retained/* = false*/) {
        
        bool res = mqtt.beginPublish_fmt(state_cStr_length, retained, 
            DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_FMT, 

            DeviceUID::Get(),
            hass_uid_cStr,
            DALHAL_DEV_HOME_ASSISTANT_DD_STATE_TOPIC_TAIL
        );
        if (res == false) {
            return false;
        }
        if (mqtt.printf("%.*s", (int)state_cStr_length, state_cStr) /* precision must be int */ == 0) { return false; }
        return mqtt.endPublish();
    }

    bool HA_DeviceDiscovery::SendState(PubSubClient& mqtt, const ZeroCopyString& hass_uid_zcStr, const ZeroCopyString& state_zcStr, bool retained/* = false*/) {
        
        bool res = mqtt.beginPublish_fmt(state_zcStr.Length(), retained, 
            DALHAL_DEV_HOME_ASSISTANT_DD_ENTITY_TOPIC_ZEROCOPYSTR_FMT, 

            DeviceUID::Get(),
            hass_uid_zcStr.Length(),
            hass_uid_zcStr.start,
            DALHAL_DEV_HOME_ASSISTANT_DD_STATE_TOPIC_TAIL
        );
        if (res == false) {
            return false;
        }
        if (mqtt.printf("%.*s",state_zcStr.Length(), state_zcStr.start) == 0) { return false; }
        return mqtt.endPublish();
    }

    bool HA_DeviceDiscovery::RemoveCfgTopic(PubSubClient& mqtt, const ZeroCopyString& zcStr_type, const ZeroCopyString& zcStr_hass_uid, const ZeroCopyString* zcStr_deviceUID) {
        const ZeroCopyString zcDev = (zcStr_deviceUID != nullptr) ? *zcStr_deviceUID : ZeroCopyString(DeviceUID::Get());
        bool res = mqtt.beginPublish_fmt(0, true,
            DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_TOPIC_HEAD "/%.*s/" DALHAL_DEV_HOME_ASSISTANT_DD_BASENAME "_%.*s/%.*s/" DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_TOPIC_TAIL,
            (int)zcStr_type.Length(), zcStr_type.start,
            (int)zcDev.Length(), zcDev.start,
            (int)zcStr_hass_uid.Length(), zcStr_hass_uid.start
        );
        if (res == false) {
            return false;
        }
        if (mqtt.endPublish() == false) return false;
        // the retained availability of the removed entity goes too (no topic left behind at the broker)
        if (mqtt.beginPublish_fmt(0, true, DALHAL_DEV_HOME_ASSISTANT_DD_BASENAME "/%.*s/%.*s/" DALHAL_DEV_HOME_ASSISTANT_DD_STATUS_TOPIC_TAIL,
                (int)zcDev.Length(), zcDev.start, (int)zcStr_hass_uid.Length(), zcStr_hass_uid.start)) {
            mqtt.endPublish();
        }
        return true;
    }

} // namespace DALHAL

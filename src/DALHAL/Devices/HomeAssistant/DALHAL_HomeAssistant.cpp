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

#include "DALHAL_HomeAssistant.h"
#include <System/Network/Network.h>
#include <Arduino.h>

#include <PubSubClient.h>
#include <PubSubClient_ErrorStrings.h>
#include <cstring> // memcmp

#include <DALHAL/Devices/HomeAssistant/DALHAL_HA_DeviceTypeReg.h>
#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_Constants.h>
#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_DeviceDiscovery.h>

#include <DALHAL/Support/DALHAL_Logger.h>
//#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Config_Strings.h>
//#include <DALHAL/Core/JsonConfig/DALHAL_ArduinoJSON_ext.h>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include "Core/DALHAL_HA_Device.h"
#include "Core/DALHAL_HA_DeviceEntity.h"
#include <System/DeviceUID.h> // getDeviceUID

#include "DALHAL_HomeAssistant_JSON_Schema.h"

#if defined(ESP32)
#include <lwip/sockets.h>
#include <lwip/etharp.h>
#include <lwip/netif.h>
#include <lwip/tcpip.h>
#include <errno.h>
#include <string.h>
#endif

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase HomeAssistant::RegistryDefine = {
        &HA_DeviceRegistry,
        Create,
        &JsonSchema::HomeAssistant::Root,
        /*nullptr*/ /* no events available */
    };
    
    /* override */
    const Registry::DefineBase* HomeAssistant::GetRegistryDefine() {
        return &RegistryDefine;
    }

    Device* HomeAssistant::Create(DeviceCreateContext& context) {
        return new HomeAssistant(context);
    }
    
    HomeAssistant::HomeAssistant(DeviceCreateContext& context) : Device(context.deviceType) {
        mqttClient.setClient(tcpClient);
        uint32_t failedSendCountBefore = HA_DeviceDiscovery::failedSendCount;
        JsonSchema::HomeAssistant::Extractors::Apply(context, this);
        discoveryFailedAtCreate = (HA_DeviceDiscovery::failedSendCount != failedSendCountBefore);

        mqttClient.setOnPublishHeaderCallback(this, MqttOnPublishHeaderCallback);
        mqttClient.setOnErrorCallback(this, MqttOnErrorCallback);
    }

    void HomeAssistant::ConfigureMqttClient() {
        if (Network::HostByName(host.c_str(), ip)) {
            // Successfully resolved
            mqttClient.setServer(ip, port);
        } else {
            Serial.printf("Failed to resolve %s, will retry later\n", host.c_str());
            // Optionally, store host string for next retry attempt
            mqttClient.setServer(host.c_str(), port); // last-resort attempt
            // could also have retry when doing automatic reconnect
        }
    }

    static const char* MqttStateToString(int state) {
        switch (state) {
            case MQTT_CONNECTION_TIMEOUT:      return "-4 connection timeout (no CONNACK from broker)";
            case MQTT_CONNECTION_LOST:         return "-3 connection lost";
            case MQTT_CONNECT_FAILED:          return "-2 TCP connect failed (broker unreachable, wrong host/port or WiFi down)";
            case MQTT_DISCONNECTED:            return "-1 disconnected";
            case MQTT_CONNECTED:               return "0 connected";
            case MQTT_CONNECT_BAD_PROTOCOL:    return "1 bad protocol version";
            case MQTT_CONNECT_BAD_CLIENT_ID:   return "2 client id rejected";
            case MQTT_CONNECT_UNAVAILABLE:     return "3 broker unavailable";
            case MQTT_CONNECT_BAD_CREDENTIALS: return "4 bad username/password";
            case MQTT_CONNECT_UNAUTHORIZED:    return "5 not authorized";
            default:                           return "unknown state";
        }
    }

#if defined(ESP32)
    /**
     * Remote diagnostics for MQTT_CONNECT_FAILED (-2), as WiFiClient only prints the real
     * reason (errno) to the serial port. Does a raw TCP connect and logs the errno to GlobalLogger.
     * Blocks for max timeoutMs, so it should not be called on every reconnect attempt.
     */
    static void LogTcpConnectDiagnostics(const std::string& host, IPAddress ip, uint16_t port) {
        const uint32_t timeoutMs = 3000;
        char msg[200];
        IPAddress target = ip;
        if ((uint32_t)target == 0 && target.fromString(host.c_str()) == false) {
            snprintf(msg, sizeof(msg), "host '%s' is not resolved", host.c_str());
            GlobalLogger.Error(F("HASS MQTT diag -"), msg);
            return;
        }
        int fd = lwip_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fd < 0) {
            int err = errno;
            snprintf(msg, sizeof(msg), "socket() failed errno=%d (%s), likely out of sockets", err, strerror(err));
            GlobalLogger.Error(F("HASS MQTT diag -"), msg);
            return;
        }
        lwip_fcntl(fd, F_SETFL, lwip_fcntl(fd, F_GETFL, 0) | O_NONBLOCK);

        struct sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        addr.sin_addr.s_addr = (uint32_t)target;

        int err = 0;
        if (lwip_connect(fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
            err = errno;
            if (err == EINPROGRESS) {
                fd_set wset;
                FD_ZERO(&wset);
                FD_SET(fd, &wset);
                struct timeval tv = { (long)(timeoutMs / 1000), (long)((timeoutMs % 1000) * 1000) };
                int sel = lwip_select(fd + 1, nullptr, &wset, nullptr, &tv);
                if (sel == 0) {
                    err = ETIMEDOUT;
                } else if (sel < 0) {
                    err = errno;
                } else {
                    socklen_t len = sizeof(err);
                    lwip_getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
                }
            }
        }
        lwip_close(fd);

        // which MAC the ESP has in its ARP cache for the target, to detect IP conflicts
        char macStr[18] = "not in ARP cache";
        {
            ip4_addr_t ip4;
            ip4.addr = (uint32_t)target;
            struct eth_addr* ethRet = nullptr;
            const ip4_addr_t* ipRet = nullptr;
#if LWIP_TCPIP_CORE_LOCKING
            LOCK_TCPIP_CORE();
#endif
            for (struct netif* nif = netif_list; nif != nullptr; nif = nif->next) {
                if (etharp_find_addr(nif, &ip4, &ethRet, &ipRet) >= 0 && ethRet != nullptr) {
                    snprintf(macStr, sizeof(macStr), "%02X:%02X:%02X:%02X:%02X:%02X",
                        ethRet->addr[0], ethRet->addr[1], ethRet->addr[2], ethRet->addr[3], ethRet->addr[4], ethRet->addr[5]);
                    break;
                }
            }
#if LWIP_TCPIP_CORE_LOCKING
            UNLOCK_TCPIP_CORE();
#endif
        }

        String localIp = Network::LocalIP().toString();
        if (err == 0) {
            snprintf(msg, sizeof(msg), "raw TCP to %s:%u OK from %s (fd=%d, arp mac=%s), so the problem is inside WiFiClient/PubSubClient", target.toString().c_str(), port, localIp.c_str(), fd, macStr);
            GlobalLogger.Info(F("HASS MQTT diag -"), msg);
        } else {
            snprintf(msg, sizeof(msg), "raw TCP to %s:%u from %s failed errno=%d (%s) fd=%d arp mac=%s", target.toString().c_str(), port, localIp.c_str(), err, strerror(err), fd, macStr);
            GlobalLogger.Error(F("HASS MQTT diag -"), msg);
        }
    }
#endif

    void HomeAssistant::Connect() {
        const char* clientIdStr = DeviceUID::Get();
        GlobalLogger.Info(F("HASS MQTT - connecting using clientId:"), clientIdStr);// Serial.println(clientIdStr);
        if (username.length() != 0 && password.length() != 0) { // the default connect is using CleanSession = true
            if (mqttClient.connect(clientIdStr, username.c_str(), password.c_str()) == false) {
                GlobalLogger.Error(F("ERROR - HASS MQTT - could not connect using credentials, reason:"), MqttStateToString(mqttClient.state()));
            }
        } else {
            if (mqttClient.connect(clientIdStr) == false) { // the default connect is using CleanSession = true
                GlobalLogger.Error(F("ERROR - HASS MQTT - could not connect without credentials, reason:"), MqttStateToString(mqttClient.state()));
            }
        }
#if defined(ESP32)
        if (mqttClient.connected() == false && mqttClient.state() == MQTT_CONNECT_FAILED) {
            // run on first failure and then about once a minute (reconnect interval is 10s), as it blocks for up to 3s
            static uint32_t connectFailedCount = 0;
            if ((connectFailedCount++ % 6) == 0) {
                LogTcpConnectDiagnostics(host, ip, port);
            }
        }
#endif
        if (mqttClient.connected()) {
            GlobalLogger.Info(F("HASS MQTT - connected to brooker"));
            // connect uses CleanSession = true so the broker forgets all subscriptions on every reconnect,
            // without this the switches etc. would stop receiving commands after the first reconnect
            // (initializedOnce == false means begin() has not run yet, and it will subscribe itself)
            connectCount++;
            if (initializedOnce) {
                Subscribe();
                ResendAll(F("reconnected to the broker"));
                RestoreBegin();
            }
            if (discoveryFailedAtCreate) {
                discoveryFailedAtCreate = false;
                // discovery is only sent at creation and is retained, so HA still uses the previously retained cfg
                GlobalLogger.Warn(F("HASS - discovery could not be sent at startup, new/changed entities are not published to HA, run hal/config/reload to publish them"));
            }
        }
    }

    void HomeAssistant::MqttOnPubishCompleteCallback(void* context, char* topic, uint16_t topicLength, uint8_t* payloadData, uint32_t payload_len) {
        //HomeAssistant& self = *static_cast<HomeAssistant*>(context);
        ZeroCopyString zcTopic(topic, topic + topicLength);
        if (zcTopic.Equals(DALHAL_DEV_HOME_ASSISTANT_BIRTH_TOPIC)) {
            const ZeroCopyString zcPayload((const char*)payloadData, (const char*)payloadData + payload_len);
            HomeAssistant& self = *static_cast<HomeAssistant*>(context);
            if (zcPayload.Equals(DALHAL_DEV_HOME_ASSISTANT_BIRTH_ONLINE)) {
                self.birthCount++;
                self.ResendAll(F("HASS sent online (it restarted)"));
            } else {
                GlobalLogger.Info(F("HASS - status: "), zcPayload);
            }
            return;
        }
        // preserve original topic view for later logging
        ZeroCopyString zcTmp = zcTopic;
        ZeroCopyString zcHead = zcTmp.SplitOffHead('/');
        ZeroCopyString zcTail = zcTmp.SplitOffTail('/');
        if (zcHead.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_BASENAME)) && 
            zcTail.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_COMMAND_TOPIC_TAIL)))
        {
            ZeroCopyString zcEntityID = zcTmp.SplitOffTail('/');

            HA_DeviceEntity* item = static_cast<HomeAssistant*>(context)->findHassDevice(zcEntityID);

            if (item == nullptr) {
                GlobalLogger.Warn(F("PSCP Complete CB - could not find device with hass_uid on HA MQTT topic: "), zcTopic);
                return;
            }
            const ZeroCopyString zcPayload((const char*)payloadData, (const char*)payloadData+payload_len);

            HALOperationResult res = item->ha_apply(zcPayload);

            if (res != HALOperationResult::Success) {
                // really need to modify so that the second parameter given to GlobalLogger.Error can be annother FlashStringHelper
                // or maybe a given struct so that the type can be given
                GlobalLogger.Error(F("PSCP Complete CB - item->exec fail:"), DALHAL::ToStdString(HALOperationResultToString(res)).c_str() );
            }

        } else if (zcHead.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_TOPIC_HEAD)) &&
                   zcTail.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_TOPIC_TAIL)))
        {
            ZeroCopyString zcEntityID = zcTmp.SplitOffTail('/');
            
            Serial.print(F("PSCP Complete CB - rx cleanup check for:"));
            Serial.write((const char*)zcEntityID.start, zcEntityID.Length());
            Serial.println();

        } else {
            // failsafe warning, this will likely never happend
            GlobalLogger.Warn(F("PSCP Complete CB - ignoring message of HA MQTT topic: "), zcTopic);
        }
    }

    void HomeAssistant::MqttOnRestoreCompleteCallback(void* context, char* topic, uint16_t topicLength, uint8_t* payloadData, uint32_t payload_len) {
        HomeAssistant& self = *static_cast<HomeAssistant*>(context);
        // dalhal/<deviceID>/<hass_uid>/state
        ZeroCopyString zcTmp(topic, topic + topicLength);
        zcTmp.SplitOffTail('/'); // state
        ZeroCopyString zcEntityID = zcTmp.SplitOffTail('/');
        HA_DeviceEntity* item = self.findHassDevice(zcEntityID);
        if (item == nullptr) { return; } // a state left at the broker by an entity that is no longer in the cfg
        const ZeroCopyString zcPayload((const char*)payloadData, (const char*)payloadData + payload_len);
        if (item->HassRestoreState(zcPayload)) { self.restoreCount++; } // ignored by entities that do not restore
        // the window counts from the last state: a write can block (a 433 send takes a few hundred ms), the next
        // retained states are then still in the TCP buffer
        self.restoreStartMs = millis();
    }

    void HomeAssistant::RestoreBegin() {
        for (int i=0;i<deviceCount;i++) {
            static_cast<HA_Device*>(devices[i])->HassRestore(true);
        }
        restoreActive = true;
        restoreStartMs = millis();
        mqttClient.subscribe_fmt(DALHAL_DEV_HOME_ASSISTANT_DD_BASENAME "/%s/+/" DALHAL_DEV_HOME_ASSISTANT_DD_STATE_TOPIC_TAIL, /*QoS*/0, DeviceUID::Get());
    }

    void HomeAssistant::RestoreEnd() {
        restoreActive = false;
        char topic[96];
        snprintf(topic, sizeof(topic), DALHAL_DEV_HOME_ASSISTANT_DD_BASENAME "/%s/+/" DALHAL_DEV_HOME_ASSISTANT_DD_STATE_TOPIC_TAIL, DeviceUID::Get());
        mqttClient.unsubscribe(topic);
        for (int i=0;i<deviceCount;i++) {
            static_cast<HA_Device*>(devices[i])->HassRestore(false); // the ones without a retained state send their own now
        }
    }

    PubSubClientPacketReceiver HomeAssistant::MqttOnPublishHeaderCallback(void* context, char* topic, uint16_t topicLength, uint32_t payloadLength, PSC_PublishFlags flags) {
        //Serial.println(F("PubSubClientPacketReceiver HomeAssistant::MqttOnPublishHeaderCallback"));
        //Serial.printf("\r\nPSC HEAD CB - topic= %.*s retain=%d\r\n", topicLength, topic, flags.RETAIN());
        HomeAssistant& self = *static_cast<HomeAssistant*>(context);
        // topic length is already provided by the MQTT protocol
        ZeroCopyString zcTopic(topic, topic + topicLength);
        if (zcTopic.Equals(DALHAL_DEV_HOME_ASSISTANT_BIRTH_TOPIC)) { // "online" / "offline" of HASS
            if (self.mqttClient.getBufferSize() < (MQTT_MAX_HEADER_SIZE + topicLength + payloadLength)) {
                return PubSubClientPacketReceiver(PubSubClientPayloadSink::Discard, nullptr);
            }
            return PubSubClientPacketReceiver(PubSubClientPayloadSink::Buffer, MqttOnPubishCompleteCallback);
        }
        // preserve original topic view for later logging
        ZeroCopyString zcTmp = zcTopic;
        ZeroCopyString zcHead = zcTmp.SplitOffHead('/');
        ZeroCopyString zcTail = zcTmp.SplitOffTail('/');
        //Serial.printf("PSCPRx CB topic head: >>>%.*s<<<\r\n", zcHead.Length(), zcHead.start);
        //Serial.printf("PSCPRx CB topic tail: >>>%.*s<<<\r\n", zcTail.Length(), zcTail.start);
        if (zcHead.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_BASENAME)) &&
            zcTail.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_STATE_TOPIC_TAIL)))
        {
            // restore: only the retained state the broker sends after the subscribe; the own (live) publishes come
            // back without the retain flag while subscribed and are dropped
            if (self.restoreActive && flags.RETAIN() && payloadLength != 0 &&
                self.mqttClient.getBufferSize() >= (MQTT_MAX_HEADER_SIZE + topicLength + payloadLength)) {
                return PubSubClientPacketReceiver(PubSubClientPayloadSink::Buffer, MqttOnRestoreCompleteCallback);
            }
            return PubSubClientPacketReceiver(PubSubClientPayloadSink::Discard, nullptr);
        }
        if (zcHead.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_BASENAME)) &&
            zcTail.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_COMMAND_TOPIC_TAIL)))
        {
            // first check if payload can fit into internal buffer
            // if it can not fit the payload is discarded
            // this can be fixed in the future if needed by providing a external buffer
            // however with the current implementation it's almost unlikely to happend
            if (self.mqttClient.getBufferSize() < (MQTT_MAX_HEADER_SIZE + topicLength + payloadLength)) {
                GlobalLogger.Error(F("PSCP HEAD CB - the internal buffersize can not fit the command payload"), zcTopic);
                return PubSubClientPacketReceiver(PubSubClientPayloadSink::Discard, nullptr);
            }
            return PubSubClientPacketReceiver(PubSubClientPayloadSink::Buffer, MqttOnPubishCompleteCallback);

        } else if (zcHead.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_TOPIC_HEAD)) &&
                   zcTail.Equals(F(DALHAL_DEV_HOME_ASSISTANT_DD_CONFIG_TOPIC_TAIL)))
        {
            if (flags.RETAIN() == false) {
                GlobalLogger.Warn(F("PSCP HEAD CB - 'cleanup' topic did not have RETAIN FLAG SET: "), zcTopic);
            }
            if (payloadLength == 0) {
                // cleanup allready done
                return PubSubClientPacketReceiver(PubSubClientPayloadSink::Discard, nullptr);
            }
            // Expected topic format:
            // <homeassistant_const_string>/<type>/dalhal_<deviceID>/<entityID>/config
            // Subscribed topic:
            // <homeassistant_const_string>/+/dalhal_<deviceID>/+/config
            // 
            // The structure of <deviceID> is defined by DALHAL_HA_DeviceDiscovery 
            ZeroCopyString zcEntityID = zcTmp.SplitOffTail('/');
            ZeroCopyString zcType = zcTmp.SplitOffHead('/');

            // what is left is "dalhal_<deviceID>" (the deviceID has no '/')
            zcTmp.SplitOffHead('_'); // just discard dalhal fixed string
            const ZeroCopyString zcDeviceUID = zcTmp;
            bool overriddenRemove = false;
            if (DeviceUID::Overridden() && zcDeviceUID.Equals(DeviceUID::Get()) == false) {
                // this mean that the deviceID is overriden
                // and this topic (of the raw device id) need to be 'removed'
                overriddenRemove = true;
            }


            const HA_DeviceEntity* item = nullptr;
            if (!overriddenRemove) {
                item = self.findHassDevice(zcEntityID);
                // the feedback sensor "<hass_uid>_fb" of a command entity: kept while that entity exists and has one
                const size_t sfxLen = sizeof(DALHAL_DEV_HOME_ASSISTANT_DD_FEEDBACK_UID_SUFFIX) - 1;
                const size_t idLen = zcEntityID.Length();
                if (item == nullptr && idLen > sfxLen &&
                    memcmp(zcEntityID.start + (idLen - sfxLen), DALHAL_DEV_HOME_ASSISTANT_DD_FEEDBACK_UID_SUFFIX, sfxLen) == 0) {
                    const ZeroCopyString zcBaseID(zcEntityID.start, idLen - sfxLen);
                    const HA_DeviceEntity* base = self.findHassDevice(zcBaseID);
                    if (base != nullptr && base->hasFeedbackEntity) { item = base; }
                }
            }
            if (item == nullptr) {
                // logged: an entity that "disappears" from HASS shows up here (its hass_uid was not found in the cfg)
                bool success = HA_DeviceDiscovery::RemoveCfgTopic(self.mqttClient, zcType, zcEntityID, &zcDeviceUID);
                if (success) {
                    self.cleanupRemoved++;
                    self.lastCleanupRemoved = zcTopic.ToString();
                    GlobalLogger.Warn(overriddenRemove ? F("HASS cleanup - removed the config of the old device id: ")
                                                       : F("HASS cleanup - removed the config of an entity that is not in the cfg: "), zcTopic);
                } else {
                    GlobalLogger.Error(F("HASS cleanup - could not remove the config: "), zcTopic);
                }
            }

        } else {
            // failsafe warning, this will likely never happend
            GlobalLogger.Warn(F("PSCP HEAD CB - ignoring message of HA MQTT topic: "), zcTopic);
        }
        // default if not specified above
        return PubSubClientPacketReceiver(PubSubClientPayloadSink::Discard, nullptr);
    }

    void HomeAssistant::MqttOnErrorCallback(void* context, PubSubClientResult error, PubSubClientErrorType type) {
        if (type == PubSubClientErrorType::FramingError) {
            HomeAssistant& self = *static_cast<HomeAssistant*>(context);
            self.Connect(); // also re-subscribes
        }
        GlobalLogger.Error(PubSubClientErrorToString(error));
    }

    HomeAssistant::~HomeAssistant() {
        if (devices) {
            for (int i=0;i<deviceCount;i++) {
                delete devices[i];
            }
            delete[] devices;
        }
    }

    void HomeAssistant::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);

        sbs.write_json_value_separator();
        sbs.write_jsonString(F("host"), host.c_str()); 
        
        sbs.write_json_value_separator();
        sbs.write_jsonNumber(F("port"), port);

        // diagnostics
        sbs.write_json_value_separator(); sbs.write_jsonString(F("deviceId"), DeviceUID::Get());
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("connected"), mqttClient.connected());
        sbs.write_json_value_separator(); sbs.write_jsonString(F("mqttState"), MqttStateToString(mqttClient.state()));
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("connects"), connectCount);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("hassBirths"), birthCount);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("restored"), restoreCount);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("discoveryFails"), HA_DeviceDiscovery::failedSendCount);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("cleanupRemoved"), cleanupRemoved);
        if (cleanupRemoved != 0) {
            sbs.write_json_value_separator(); sbs.write_jsonString(F("lastCleanupRemoved"), lastCleanupRemoved.c_str());
        }
        
        sbs.write_json_value_separator();
        sbs.write_jsonMemberStart(F("items"));
        sbs.write_json_array_begin();
        
        for (int i = 0; i < deviceCount; ++i) {
            if (i > 0) { sbs.write_json_value_separator(); }
            sbs.write_json_object_begin();
            devices[i]->PrintTo(sbs);
            sbs.write_json_object_end();
        }
        sbs.write_json_array_end();
    }

    void HomeAssistant::loop() {
        if (!devices) return;
        if (Network::IsUp() == false) { return; } // need some timer to print this otherwise it will just flood the Serial port Serial.println("network not up, skipping HomeAssistant task"); }
        if (mqttClient.connected() == false) {
            
            unsigned long now = millis();
            if (now - lastReconnectAttempt >= reconnectInterval) {
                lastReconnectAttempt = now;
                GlobalLogger.Info(F("HASS - MQTT connection is down, trying to reconnect"));
                Connect();
            }
            return;
        }
        mqttClient.loop();

        if (restoreActive && (millis() - restoreStartMs) >= DALHAL_HA_RESTORE_WINDOW_MS) {
            RestoreEnd();
        }

        for (int i=0;i<deviceCount;i++) {
            devices[i]->loop();
        }

    }

    void HomeAssistant::begin() {
        if (!devices) return;
        for (int i=0;i<deviceCount;i++) {
            devices[i]->begin();
        }
        if (mqttClient.connected()) {
            Subscribe();
            RestoreBegin();
        }
        initializedOnce = true;
    }

    void HomeAssistant::Subscribe() {
        HA_DeviceDiscovery::SubscribeToCommandTopic(mqttClient);
        HA_DeviceDiscovery::SubscribeToCleanupTopic(mqttClient);
        // the birth message of HASS: "online" after its start (it forgets the availability that was not retained)
        mqttClient.subscribe(DALHAL_DEV_HOME_ASSISTANT_BIRTH_TOPIC);
    }

    void HomeAssistant::ResendAll(const __FlashStringHelper* why) {
        GlobalLogger.Info(F("HASS - availability and states are sent again: "), DALHAL::ToStdString(why).c_str());
        for (int i=0;i<deviceCount;i++) {
            static_cast<HA_Device*>(devices[i])->HassResend();
        }
    }

    DeviceFindResult HomeAssistant::findDevice(UIDPath& path, Device*& outDevice) {
        return Device::findInArray(devices, deviceCount, path, this, outDevice);
    }

    HA_DeviceEntity* HomeAssistant::findHassDevice(const ZeroCopyString& zcHassUid) {
        if (devices == nullptr || deviceCount == 0) { return nullptr; }
        
        for (int i=0;i<deviceCount;++i) {
            HA_DeviceEntity* item = static_cast<HA_Device*>(devices[i])->findHassDevice(zcHassUid);
            //const HA_DeviceEntity* item = devices[i]->findHassDevice(zcHassUid);
            if (item != nullptr) return item;
        }
        
        return nullptr;
    }

    // debug entry
    /*HALOperationResult HomeAssistant::exec_ddTest(Device* device) {
        //if (cmd.EqualsIC(F("ddTest"))) {
            StaticJsonDocument<256> jsonDoc;
            JsonObject root = jsonDoc.to<JsonObject>();
            root["unit_of_measurement"] = "°C";
            root["device_class"] = "temperature";

            HA_DD_Context ha_dd_ctx = {"uid", "deviceId", "sensor", "deviceName", "groupID", "groupName", root};  
            DALHAL::HA_DeviceDiscovery::SendDiscovery(static_cast<HomeAssistant*>(device)->mqttClient, ha_dd_ctx, nullptr);
            return HALOperationResult::Success;
        //}
        //return HALOperationResult::UnsupportedCommand;
    }*/

}
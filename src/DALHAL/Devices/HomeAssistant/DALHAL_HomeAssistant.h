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

#include <Arduino.h> // IPAddress, byte

#include <string>

#include <System/Network/Network.h>
#include <PubSubClient.h>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

#include "Core/DALHAL_HA_Device.h"

#include <DALHAL/Devices/HomeAssistant/Core/DALHAL_HA_Constants.h>

#define DALHAL_HOME_ASSISTANT_DEFAULT_PORT 1883

#ifndef DALHAL_HA_RESTORE_WINDOW_MS
/** how long after a connect the retained states are waited for (the broker sends them right after the subscribe) */
#define DALHAL_HA_RESTORE_WINDOW_MS 2000
#endif

namespace DALHAL {

    namespace JsonSchema { namespace HomeAssistant { struct Extractors; } } // forward declaration

    class HomeAssistant : public Device {
        friend struct JsonSchema::HomeAssistant::Extractors; // allow access to private memebers of this class from the schema extractor

    public: // public static fields and exposed external structures
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

    private:
        //std::string deviceID;
        std::string username;
        std::string password;
        std::string host; // just for debug???
        IPAddress ip;
        uint32_t port;

        Network::TcpClient tcpClient;
        PubSubClient mqttClient;

        Device** devices = nullptr;
        int deviceCount = 0;

        bool initializedOnce = false;
        /** set when any entity discovery could not be sent at creation, warned about on next connect */
        bool discoveryFailedAtCreate = false;

        // diagnostics (hal/config/list)
        uint32_t connectCount = 0;      // successful connects to the broker
        uint32_t birthCount = 0;        // "online" from HASS (homeassistant/status)
        uint32_t cleanupRemoved = 0;    // retained configs the cleanup removed
        std::string lastCleanupRemoved; // the topic of the last one

        /** HASS restarted or a new connection: every entity sends its availability and state again */
        void ResendAll(const __FlashStringHelper* why);
        void Subscribe();

        // ── restore: after every MQTT connect the retained states of the own switches/numbers are read back from the
        // broker (subscribe dalhal/<id>/+/state for DALHAL_HA_RESTORE_WINDOW_MS) and written to their targets
        bool restoreActive = false;
        uint32_t restoreStartMs = 0;
        uint32_t restoreCount = 0;      // diagnostics: states restored since start
        void RestoreBegin();
        void RestoreEnd();
        static void MqttOnRestoreCompleteCallback(void* ctx, char* topic, uint16_t topicLength, uint8_t* payloadData, uint32_t payload_len);

        unsigned long lastReconnectAttempt = 0;
        const unsigned long reconnectInterval = 10000; // 10 seconds

        void mqttCallback(char* topic, byte* payload, unsigned int length);
        static PubSubClientPacketReceiver MqttOnPublishHeaderCallback(void* ctx, char* t, uint16_t tl, uint32_t pl, PSC_PublishFlags f);
        static void MqttOnErrorCallback(void* context, PubSubClientResult error, PubSubClientErrorType type);
        static void MqttOnPubishCompleteCallback(void* ctx, char* topic, uint16_t topicLength, uint8_t* payloadData, uint32_t payload_len);

        void ConfigureMqttClient();
        void Connect();

        bool CheckIfDeviceWith_HassUID_Exist(const ZeroCopyString& zcUid);
        
    public:
        HomeAssistant(DeviceCreateContext& context);
        ~HomeAssistant() override;

        const Registry::DefineBase* GetRegistryDefine() override;
        
        void begin() override;
        void loop() override;

        //HALOperationResult exec_ddTest(Device* device); // to be maybe implemented in future or simply removed
        
        DeviceFindResult findDevice(UIDPath& path, Device*& outDevice) override;
        HA_DeviceEntity* findHassDevice(const ZeroCopyString& zcHassUid);

        
        void PrintTo(StringBuilderStreamer& sbs) override;
        
    };
}
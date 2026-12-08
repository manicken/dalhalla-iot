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

#include "App.h"
#include <System/Platform/Platform.h>
#if defined(DALHAL_BACKEND_ARDUINO) || defined(DALHAL_BACKEND_ESPIDF)

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <TimeLib.h>

#include <DALHAL/DALHAL.h>
#include <DALHAL/API/DALHAL_CommandExecutor.h>
#include <DALHAL/API/WebSocket/DALHAL_WebSocketAPI_Backend.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
#include <DALHAL/Drivers/HearbeatLed.h>
#include <DALHAL/Devices/System/DALHAL_BootDisplay.h>
#if defined(DALHAL_PLATFORM_ESP32)
#include <DALHAL/Drivers/SD/DALHAL_SD_Card.h>
#include <DALHAL/Devices/System/DALHAL_SystemConfig.h>
#include <Support/Time_ext.h>
#include <System/RecoveryUpdater.h>
#endif
#include <Scheduler/Scheduler.h>
#include <System/Network/Network.h>
#include <System/Info.h>
#include <Support/NTP.h>

namespace App {

    static Hooks hooks;

    // ---------------- scheduler functions (the "function" of a schedule in the cfg) ----------------

    static void Timer_SyncTime() {
        Serial.println(F("Timer_SyncTime"));
        NTP::NTPConnect();
        tmElements_t now2;
        breakTime(time(nullptr), now2);
        int year = (int)now2.Year + 1970;
        setTime(now2.Hour + 1, now2.Minute, now2.Second, now2.Day, now2.Month, year);
    }

    static void Alarm_SendToHalCmdExec(const OnTickExtParameters* param) {
        Serial.println(F("Alarm_SendToHalCmdExec"));
        const AsStringParameter* casted_param = static_cast<const AsStringParameter*>(param);
        if (casted_param != nullptr) {
            DALHAL::ZeroCopyString zcCmd(casted_param->str.c_str());
            DALHAL::CommandExecutor::execute(zcCmd, nullptr);
        }
    }

    static Scheduler::NameToFunction nameToFunctionList[] = {
    //   name         , onTick            , onTickExt
        {"ntp_sync"   , &Timer_SyncTime   , nullptr                  },
        {"halcmd"     , nullptr           , &Alarm_SendToHalCmdExec },
    };

    // ---------------- network ----------------

    /** link independent: on every down -> up of the network the network services are (re)started */
    static void onNetworkEvent(Network::Event event) {
        if (event != Network::Event::Up) {
            Serial.println(F("network/status/down"));
            DALHAL::BootDisplay::Print("network down");
            return;
        }
        {
            const IPAddress ip = Network::LocalIP();
            char text[24];
            snprintf(text, sizeof(text), "IP %u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
            DALHAL::BootDisplay::Print(text);
        }
        DALHAL::WebSocketAPI::setup(); // keeps a running server
        NTP::NTPConnect();
        ArduinoOTA.begin();            // espota, "pio run -t upload" with the IP as upload_port
#if defined(DALHAL_PLATFORM_ESP32)
        RecoveryUpdater::ConfirmApp(); // a new firmware is reachable: no rollback to the updater any more
#endif
        Scheduler::setup(nameToFunctionList, sizeof(nameToFunctionList) / sizeof(nameToFunctionList[0]));
        Info::startTime = now();
#if defined(DALHAL_PLATFORM_ESP32)
        // the start times of the device on the SD card (when one was found at boot), the time is from NTP now
        if (FS_Json::FsType* sd = Drivers::SD_Card::Fs()) {
            File log = sd->open("/StartTimes.log", "a");
            if (log) { log.println(Time_ext::GetTimeAsString(now()).c_str()); log.close(); }
        }
#endif
        Backend::OnNetworkUp();
        if (hooks.onNetworkUp) hooks.onNetworkUp();
    }

    // ---------------- setup / loop ----------------

    void Setup(const Hooks& h) {
        hooks = h;
        Network::PreInit();
        DALHAL::GPIO_manager::triStateAvailablePins();

        // after a crash only the ways in are started, not DALHAL (it is what crashed)
        if (Platform::ResetWasCrash(true)) {
            Backend::OnCrash(); // never returns
        }
        if (hooks.afterCrashCheck) hooks.afterCrashCheck();

        Serial.println(F("\r\n!!!!!Start of MAIN Setup!!!!!\r\n"));
        Info::PrintHeapInfo();

        Backend::MountFS(); // the same partition and mount point on every ESP backend: the same LittleFS image
#if defined(DALHAL_PLATFORM_ESP32)
        // /sys/cfg.json: SD card, SPI buses, W5500 (docs/SYSTEM_CONFIG.md), before the network (W5500) and the cfg:
        // its items lock their pins; without the file the board defaults (SD autodetect, W5500 build flags)
        DALHAL::SystemConfig::Load();
        RecoveryUpdater::SyncSettings(); // the W5500 wiring for the recovery updater (NVS)
#if defined(DALHAL_BACKEND_ESPIDF)
        // with the recovery updater the app receives no firmware: an espota invitation restarts into the updater,
        // which answers the next try of the host (espota.py tries 10 times, 10 s each)
        if (RecoveryUpdater::Available()) {
            ArduinoOTA.onInvitation([]() {
                if (!RecoveryUpdater::Request()) return false;
                Platform::Restart();
            });
        }
#endif
#endif

        // WiFi credentials are the ones stored in NVS (shared by the Arduino and ESP-IDF firmware)
        Network::SetEventCallback(onNetworkEvent);
        DALHAL::BootDisplay::Print("network connecting");
        Network::Begin(); // waits for the first IP (at most 8 s), its Up event shows the IP on the boot display
        if (!Network::IsUp()) DALHAL::BootDisplay::Print("no network yet, keeps trying");

        HeartbeatLed::setup();
        Backend::RegisterWebRoutes();
        DALHAL::BootDisplay::Print("loading hal cfg");
        DALHAL::begin(); // config, devices, scripts, WebSocket API + frontend on port 80; the boot display lets
                         // go right before the devices are created (DeviceManager::BeforeCreateDevices)

        Info::PrintHeapInfo();
        Serial.println(F("\r\n!!!!!End of MAIN Setup!!!!!\r\n"));
    }

    void Loop() {
        ArduinoOTA.handle();
        HeartbeatLed::task();
        Scheduler::HandleAlarms();
        DALHAL::loop(); // command queue, devices, script engine, SerialAPI
        Network::Loop();
    }

}

#endif

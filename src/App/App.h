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

/**
 * The firmware itself: what is started, in which order, and the main loop. One copy for every target, the targets
 * only have a thin entry point around it:
 *   Arduino   src/main.cpp                   setup() { App::Setup(); }  loop() { App::Loop(); }
 *   ESP-IDF   targets/esp-idf/main/app_main  App::Setup(); while (true) { App::Loop(); vTaskDelay(1); }
 * (pc_sim still has its own loop in pc_simulation/main_pc.cpp, it has no OTA / web server port yet.)
 *
 * The few things that differ per backend are App::Backend (App_Arduino.cpp, App_ESPIDF.cpp).
 */
namespace App {

    /** optional additions of a target, they run at fixed places of App::Setup() */
    struct Hooks {
        /** after the crash check (so a crash still goes to failsafe before anything else), before the rest:
         *  e.g. the console, OTA callbacks, a status display */
        void (*afterCrashCheck)() = nullptr;
        /** every time the network comes up, after the shared services are (re)started */
        void (*onNetworkUp)() = nullptr;
    };

    void Setup(const Hooks& hooks = Hooks());

    /** one pass of the main loop, the target calls it as often as it can */
    void Loop();

    /** implemented once per backend */
    namespace Backend {
        /** after a crash: the ways in only (network, OTA, web server, /fs, /reset), never returns */
        void OnCrash();
        /** mounts LittleFS (cfg.json, scripts, the /fs routes) */
        void MountFS();
        /** /fs/..., /reset ... on the port 80 server, before DALHAL::begin() adds the WebSocket and the frontend */
        void RegisterWebRoutes();
        /** the backend part of a network up: the web server */
        void OnNetworkUp();
    }

}

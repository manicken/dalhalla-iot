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

    // this file is for testing Rule Engine on PC environment

    #include <iostream>
    #include <string>
    #include <cstdint>
    #include <cstring>
    #include <fstream>
    #include <vector>
    #include <stack>
    #include <string_view>
    #include <filesystem>

    #include <DALHAL/Core/Manager/DALHAL_DeviceManager.h>
    #include <DALHAL/API/DALHAL_CommandExecutor.h>
    #if !defined(DALHAL_MINIMAL)
    #include <DALHAL/ScriptEngine/DALHAL_SCRIPT_ENGINE.h>
    #endif
#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__) // use this to avoid getting vscode error here
   // #include "ports/DALHAL_REST/DALHAL_REST.h"
#endif
    #include <DALHAL_WebSocketAPI_PC.h>
    #include <DALHAL/Support/ConvertHelper.h>
    #include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
    #include <ArduinoJson.h>
    #include "commandLoop.h"

    //#include "test_mqtt.h"



    int main(int argc, char* argv[]) {
        int test = 5;
        int test2 = 0-1 * test;
        test2 *= 1;
        std::cout << "********************************************************************" << std::endl;
#if defined(_WIN32)
        std::cout << "* Dalhalla IoT development simulator - Running on Windows (MinGW)  *" << std::endl;
#elif defined(__linux__)
        std::cout << "* Dalhalla IoT development simulator - Running on Linux            *" << std::endl;
#endif
        std::cout << "********************************************************************" << std::endl;

        // options: --www=live (default, the GUI files from APIFrontendFiles/ on disk: edit + F5), --www=embedded
        // (the files built into the exe, as on the device), --www=<dir>;
        // --fs=<dir>: the simulated LittleFS (hal/cfg.json, scripts/, api/), default targets/pc/fs of the repo
        // (DALHAL_PC_FS_DIR, set by the build), --fs=. the working directory; the first other argument = one shot test
        const char* oneShot = nullptr;
        const char* fsDir = nullptr;
        for (int i = 1; i < argc; i++) {
            if (strncmp(argv[i], "--www=", 6) == 0) {
#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
                DALHAL::WebSocketAPI::SetFrontendSource(argv[i] + 6);
#endif
            } else if (strncmp(argv[i], "--fs=", 5) == 0) {
                fsDir = argv[i] + 5;
            } else if (oneShot == nullptr) {
                oneShot = argv[i];
            }
        }
#if defined(DALHAL_PC_FS_DIR)
        if (fsDir == nullptr) fsDir = DALHAL_PC_FS_DIR;
#endif
        if (fsDir != nullptr) { // the simulated LittleFS is the working directory: every file path is relative to it
            std::error_code ec;
            std::filesystem::current_path(fsDir, ec);
            if (ec) std::cout << "--fs=" << fsDir << ": " << ec.message() << ", the working directory is used\n";
        }
        {
            std::error_code ec;
            std::cout << "* FS (LittleFS): " << std::filesystem::current_path(ec).generic_string() << std::endl;
        }

        if (oneShot != nullptr) {
            // one shot tests
            parseCommand(oneShot, true); // true mean one short test
            DALHAL::DeviceManager::CleanUp();
            return 0;
        }
        
        std::cout << "\n****** Starting REST api server:\n";
#if defined(_WIN32) || defined(__linux__) || defined(__APPLE__) // use this to avoid getting vscode error here
        DALHAL::WebSocketAPI::setup();
#endif
        
        std::cout << "\n****** Init DALHAL Manager\n";
        DALHAL::DeviceManager::init();
        DALHAL::ScriptEngine::ValidateAndLoadAllActiveScripts();
        std::cout << "\n****** Starting commandLoop thread\n";
        std::thread cmdThread(commandLoop); // start command input thread from commandLoop that is in commandLoop.h
        
        //test_mqtt::setup();
        long lastmillis = 0;
        while (running) { // running is in commandLoop.h
            // process Async Requests queue
            DALHAL::CommandExecutor::ProcessPending(); // the queued WebSocket commands, with request ids
            DALHAL::DeviceManager::loop();
            long currmillis = millis();
            if (currmillis-lastmillis > 100) {
                lastmillis = currmillis;
                if (DALHAL::ScriptEngine::ScriptBlocks::running)
                    DALHAL::ScriptEngine::ScriptBlocks::Exec(); // runs the scriptengine
            }
            //test_mqtt::loop();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        cmdThread.join(); // wait for command thread to finish
        std::cout << "Exited cleanly.\n" << std::flush;
        DALHAL::DeviceManager::CleanUp();
        return 0;
    }
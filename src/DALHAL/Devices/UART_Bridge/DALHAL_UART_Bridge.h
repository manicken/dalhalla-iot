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

/**
  UART_BRIDGE: a UART port reachable from the network (the TCP2UART and WEBSOCKET2UART of TODO.txt in one device)
    { "type": "UART_BRIDGE", "uid": "ser", "uart": 2, "rxpin": 32, "txpin": 33, "baud": 115200,
      "tcpPort": 2323, "ws": true, "maxClients": 4 }
  - raw TCP: a byte stream on tcpPort (as ser2net), 0 = off
  - WebSocket: ws://<ip>/uart/<uid> ("ws": false = off). Binary frames are the raw data both ways, text frames
    are commands, answered with a text frame (JSON):
      status        {"uid","baud","tcpPort","tcp","ws","toUart","toNet","dropped"}
      baud <n>      changes the baud rate until a restart / cfg reload (the cfg value then again)
      discard       throws away what was received and not sent yet
      help          the commands
  - several clients (TCP and WebSocket together, at most maxClients): what the UART receives goes to all of them,
    all may send. A client that can not take the data at once (TCP send buffer full) loses it ("dropped").
  ESP-IDF only (esp_http_server WebSocket + lwIP sockets).
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_BACKEND_ESPIDF)

#define DALHAL_DEVICE_UART_BRIDGE
#define DALHAL_UART_BRIDGE_MAX_CLIENTS 8 // TCP + WebSocket together, the upper limit of maxClients

#include <cstddef>
#include <cstdint>
#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Drivers/UART/DALHAL_UART_Port.h>

namespace DALHAL {

    namespace JsonSchema { namespace UART_Bridge { struct Extractors; } } // forward declaration

    class UART_Bridge : public Device {
        friend struct JsonSchema::UART_Bridge::Extractors; // the cfg extractor sets the private fields

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }

        explicit UART_Bridge(DeviceCreateContext& context);
        ~UART_Bridge() override;

        void loop() override;
        void PrintTo(StringBuilderStreamer& sbs) override;

        // ---- used by the WebSocket handler (httpd task), under the bridge lock (DALHAL_UART_Bridge.cpp) ----
        UART_Bridge* next = nullptr; // the list of the bridges (DALHAL_UART_Bridge.cpp)
        Drivers::UART_Port* uart = nullptr;
        bool wsEnabled = true;
        uint8_t maxClients = 4;
        uint8_t wsCount = 0;
        uint8_t tcpCount = 0;
        int wsFds[DALHAL_UART_BRIDGE_MAX_CLIENTS];  // the socket fds of the WebSocket clients (wsCount used)
        int tcpFds[DALHAL_UART_BRIDGE_MAX_CLIENTS]; // the sockets of the TCP clients (tcpCount used)
        uint32_t toUart = 0;  // bytes from the clients to the UART
        uint32_t toNet = 0;   // bytes from the UART to the clients (counted once, not per client)
        uint32_t dropped = 0; // bytes a client could not take
        uint16_t tcpPort = 0;
        uint32_t ClientCount() const { return (uint32_t)wsCount + tcpCount; }
        /** a text command (cmd is changed: trimmed), the answer (JSON) is written to out; returns its length */
        size_t Command(char* cmd, size_t len, char* out, size_t outSize);
        size_t StatusJson(char* out, size_t outSize) const;
        /** the uid as a C string (out: at least HAL_UID::Size + 1) */
        void UidCStr(char* out) const;

    private:
        // from the cfg (DALHAL_UART_Bridge_JSON_Schema.cpp)
        uint8_t uartPort = 0;
        uint8_t rxPin = 0;
        uint8_t txPin = 0;
        uint32_t cfgBaud = 115200;

        int listenSock = -1;
        /** opens the UART port and the TCP port, registers the bridge (WebSocket route) */
        void start();
        void tcpAccept();
        void tcpReceive();
        void uartToClients();
        void closeTcp(uint32_t index);
    };
}

#endif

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

#include <string>
#include <vector>
#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Drivers/UART/DALHAL_UART_Port.h>

namespace DALHAL {

    class UART_Bridge : public Device {
    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }

        explicit UART_Bridge(DeviceCreateContext& context);
        ~UART_Bridge() override;

        void loop() override;
        void PrintTo(StringBuilderStreamer& sbs) override;

        // ---- used by the WebSocket handler (httpd task), under the bridge lock (DALHAL_UART_Bridge.cpp) ----
        Drivers::UART_Port* uart = nullptr;
        std::string uidStr;
        bool wsEnabled = true;
        uint8_t maxClients = 4;
        std::vector<int> wsClients;  // the socket fds of the WebSocket clients
        std::vector<int> tcpClients; // the sockets of the TCP clients
        uint32_t toUart = 0;  // bytes from the clients to the UART
        uint32_t toNet = 0;   // bytes from the UART to the clients (counted once, not per client)
        uint32_t dropped = 0; // bytes a client could not take
        uint16_t tcpPort = 0;
        size_t ClientCount() const { return wsClients.size() + tcpClients.size(); }
        /** the answer of a text command (JSON) */
        std::string Command(const std::string& cmd);
        std::string StatusJson() const;

    private:
        uint32_t cfgBaud = 115200;
        int listenSock = -1;
        void tcpAccept();
        void tcpReceive();
        void uartToClients();
        void closeTcp(size_t index);
    };
}

#endif

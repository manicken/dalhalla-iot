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

/*
  Link independent network API for network consumers (HomeAssistant, ThingSpeak, REST, OTA ...).
  Consumers must use this instead of WiFi.* so that they also work over Ethernet links
  (W5500/ENC28J60 in raw MAC mode, LAN8720, Teensy 4.1 native Ethernet).

  Link specifics (WiFi credentials portal, failsafe AP ...) are handled inside each link (Links/),
  this API only exposes the link independent lifecycle and the Up/Down events.
*/

#include <Arduino.h>
#include <IPAddress.h>
#include <System/Platform/Platform.h>

#if defined(ESP32) || defined(ESP8266) || defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
#include <WiFiClient.h>
#elif defined(DALHAL_PLATFORM_TEENSY4)
#include <QNEthernet.h>
#elif defined(DALHAL_BACKEND_PICOSDK)
#include <PicoTcp.h> // ports/pico-sdk/PicoNet
#endif

namespace Network {

#if defined(ESP32) || defined(ESP8266) || defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
    /** WiFiClient is a plain lwIP socket on these platforms, so it also works over Ethernet links */
    using TcpClient = WiFiClient;
#elif defined(DALHAL_PLATFORM_TEENSY4)
    /** QNEthernet: lwIP on the built-in MAC of the Teensy 4.1 (Links/EthNativeLink.h) */
    using TcpClient = qindesign::network::EthernetClient;
#elif defined(DALHAL_BACKEND_PICOSDK)
    /** lwIP raw TCP on the W5500 of the Pico (ports/pico-sdk/PicoNet) */
    using TcpClient = PicoTcpClient;
#else
#error "Network::TcpClient is not defined for this platform"
#endif

    /** true when any network link is up and has an IP address */
    bool IsUp();
    IPAddress LocalIP();
    /** resolves host (or parses an IP literal) into out, returns false on failure */
    bool HostByName(const char* host, IPAddress& out);

#define DALHAL_NET_HOSTNAME_MAX 32
    /** a host name: 1-32 letters, digits and '-', not starting or ending with '-' */
    bool ValidHostname(const char* name);
    /** the host name of all links (DHCP/DNS) and of mDNS, set before Begin (the /sys/cfg.json item Network);
        false when the name is not valid (the old one stays) */
    bool SetHostname(const char* name);
    /** the host name, default dalhal-<last 6 hex digits of the MAC> */
    const char* Hostname();
    /** mDNS (<hostname>.local, Mdns.h), on by default, set before Begin */
    void SetMdns(bool enabled);
    bool MdnsEnabled();
    /** the mDNS services (_dalhal._tcp with the TXT id/mcu/ver/env/ws, _http._tcp), on by default: off = only
        <hostname>.local answers, the device is not found by a service search; set before Begin */
    void SetMdnsServices(bool enabled);
    bool MdnsServicesEnabled();
    /** the HTTP file route /fs?op=... (FS_Http, for tools), on by default; off = 403, the frontend and the extensions
        use the fs/... WebSocket commands and are not affected (the "fs_http" of the Network item) */
    void SetFsHttp(bool enabled);
    bool FsHttpEnabled();

#if defined(ESP32) || defined(ESP8266) || defined(DALHAL_PLATFORM_TEENSY4) || defined(DALHAL_BACKEND_PICOSDK)
    enum class Event {

        /** network went from down to up, network services should be (re)started */
        Up,
        Down
    };
    using EventCallback = void (*)(Event event);
    void SetEventCallback(EventCallback callback);

    /** must be called first in setup(), before the crash/failsafe check */
    void PreInit();

    /** normal mode, starts all links, blocks until up or link connect timeout */
    void Begin();
    /** call from main loop, runs the link state machines and emits Up/Down */
    void Loop();

    /** failsafe mode (after crash), minimal link start without any cfg dependencies */
    void BeginFailsafe();
    /** call from the failsafe loop, keeps the links alive */
    void LoopFailsafe();
#endif

}

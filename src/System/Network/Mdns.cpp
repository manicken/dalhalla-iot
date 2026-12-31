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

#include "Mdns.h"
#include "Network.h" // Hostname, MdnsServicesEnabled
#include <System/Platform/Platform.h>
#include <System/DeviceUID.h>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <BUILD_INFO.h> // BUILD_VER_STR
#if __has_include(<BUILD_INFO_Generated.h>)
#include <BUILD_INFO_Generated.h> // BUILD_ENV, written by tools/gen_buildinfo.py before every PlatformIO build
#endif
#ifndef BUILD_ENV
#define BUILD_ENV "unknown"
#endif

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)
#include <mdns.h> // the espressif/mdns component (targets/esp-idf/components/dalhal/idf_component.yml)
#elif defined(DALHAL_PLATFORM_ESP32)
#include <ESPmDNS.h>
#elif defined(DALHAL_PLATFORM_TEENSY4)
#include <QNEthernet.h>
#include <string>
#include <vector>
#elif defined(DALHAL_BACKEND_PICOSDK)
#include <PicoNet.h>
#include <cstring>
#include "lwip/apps/mdns.h"
#endif

// The services (when MdnsServicesEnabled):
//   _dalhal._tcp port 80, TXT: id = device UID (MAC), mcu = chip (system/info "mcu"), ver = firmware version,
//                         env = build env, ws = path of the WebSocket API. For a server / HA extension that
//                         searches the DALHAL devices.
//   _http._tcp   port 80, TXT: path = / (the web UI, found by browsers and HA zeroconf)
// The instance name of both is the host name. mDNS sends only when the network comes up (probe + 2-3
// announcements) and when it is asked, nothing periodic.
#define DALHAL_MDNS_WS_PATH "/ws"

namespace Network {
namespace Mdns {

    static bool running = false;

    bool Running() { return running; }

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)

    // the WiFi STA and the W5500 netif (ESP_NETIF_DEFAULT_ETH) are predefined netifs of the component: it follows
    // their up/down events itself. The component copies the TXT strings.
    void Start() {
        if (running) return;
        if (mdns_init() != ESP_OK) { GlobalLogger.Error(F("mDNS - could not be started")); return; }
        mdns_hostname_set(Hostname());
        mdns_instance_name_set(Hostname());
        if (MdnsServicesEnabled()) {
            mdns_txt_item_t dalhalTxt[] = {
                {"id", DeviceUID::Get()}, {"mcu", Platform::ChipName()}, {"ver", BUILD_VER_STR},
                {"env", BUILD_ENV}, {"ws", DALHAL_MDNS_WS_PATH},
            };
            mdns_txt_item_t httpTxt[] = { {"path", "/"} };
            mdns_service_add(nullptr, "_dalhal", "_tcp", 80, dalhalTxt, sizeof(dalhalTxt) / sizeof(dalhalTxt[0]));
            mdns_service_add(nullptr, "_http", "_tcp", 80, httpTxt, 1);
        }
        running = true;
    }

#elif defined(DALHAL_PLATFORM_ESP32)

    void Start() {
        if (running) return;
        if (!MDNS.begin(Hostname())) { GlobalLogger.Error(F("mDNS - could not be started")); return; }
        if (MdnsServicesEnabled()) {
            MDNS.addService("dalhal", "tcp", 80);
            MDNS.addServiceTxt("dalhal", "tcp", "id", DeviceUID::Get());
            MDNS.addServiceTxt("dalhal", "tcp", "mcu", Platform::ChipName());
            MDNS.addServiceTxt("dalhal", "tcp", "ver", BUILD_VER_STR);
            MDNS.addServiceTxt("dalhal", "tcp", "env", BUILD_ENV);
            MDNS.addServiceTxt("dalhal", "tcp", "ws", DALHAL_MDNS_WS_PATH);
            MDNS.addService("http", "tcp", 80);
            MDNS.addServiceTxt("http", "tcp", "path", "/");
        }
        running = true;
    }

#elif defined(DALHAL_PLATFORM_TEENSY4)

    // QNEthernet asks for the TXT parts through a function (no context), "key=value" each; up to MDNS_MAX_SERVICES
    // (3 in QNEthernet's lwipopts.h) services
    static std::vector<std::string> dalhalTxt() {
        return { std::string("id=") + DeviceUID::Get(), std::string("mcu=") + Platform::ChipName(),
                 "ver=" BUILD_VER_STR, "env=" BUILD_ENV, "ws=" DALHAL_MDNS_WS_PATH };
    }
    static std::vector<std::string> httpTxt() { return { "path=/" }; }

    void Start() {
        if (running) return;
        if (!qindesign::network::MDNS.begin(Hostname())) { GlobalLogger.Error(F("mDNS - could not be started")); return; }
        if (MdnsServicesEnabled()) {
            if (!qindesign::network::MDNS.addService("_dalhal", "_tcp", 80, dalhalTxt) ||
                !qindesign::network::MDNS.addService("_http", "_tcp", 80, httpTxt)) {
                GlobalLogger.Error(F("mDNS - a service could not be added"));
            }
        }
        running = true;
    }

#elif defined(DALHAL_BACKEND_PICOSDK)

    // lwIP's mDNS responder on the netif of PicoNet (it follows the link up/down itself); the TXT items are given
    // through a function, "key=value" each
    static void AddTxt(struct mdns_service* service, const char* key, const char* value) {
        char item[64];
        const int n = snprintf(item, sizeof(item), "%s=%s", key, value);
        if (n > 0 && n < (int)sizeof(item)) mdns_resp_add_service_txtitem(service, item, (u8_t)n);
    }
    static void DalhalTxt(struct mdns_service* service, void*) {
        AddTxt(service, "id", DeviceUID::Get());
        AddTxt(service, "mcu", Platform::ChipName());
        AddTxt(service, "ver", BUILD_VER_STR);
        AddTxt(service, "env", BUILD_ENV);
        AddTxt(service, "ws", DALHAL_MDNS_WS_PATH);
    }
    static void HttpTxt(struct mdns_service* service, void*) {
        AddTxt(service, "path", "/");
    }

    void Start() {
        if (running) return;
        struct netif* nif = PicoNet::Netif();
        if (nif == nullptr) return;
        mdns_resp_init();
        if (mdns_resp_add_netif(nif, Hostname()) != ERR_OK) { GlobalLogger.Error(F("mDNS - could not be started")); return; }
        if (MdnsServicesEnabled()) {
            if (mdns_resp_add_service(nif, Hostname(), "_dalhal", DNSSD_PROTO_TCP, 80, DalhalTxt, nullptr) < 0 ||
                mdns_resp_add_service(nif, Hostname(), "_http", DNSSD_PROTO_TCP, 80, HttpTxt, nullptr) < 0) {
                GlobalLogger.Error(F("mDNS - a service could not be added"));
            }
        }
        running = true;
    }

#else

    void Start() {}

#endif


}
}

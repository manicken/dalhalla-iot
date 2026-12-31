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

#include "Network.h"
#include "Mdns.h"
#include <System/Platform/Platform.h>

#if defined(ESP32) || defined(ESP8266)
// no link selected by build flags means WiFi only (the original behavior)
#if !defined(DALHAL_NET_LINK_WIFI) && !defined(DALHAL_NET_LINK_W5500)
#define DALHAL_NET_LINK_WIFI
#endif
#include "Links/WiFiLink.h" // always included, the WiFi failsafe AP is used as a backup way in on all ESP targets
#include "Links/EthW5500Link.h"
#elif defined(DALHAL_BACKEND_PICOSDK)
#include "Links/EthW5500Link.h"
#include <PicoNet.h>
#elif defined(DALHAL_PLATFORM_TEENSY4)
#include "Links/EthNativeLink.h"
#include <SPI.h>
#include "tb_netcfg.h" // targets/teensy-recovery/shared (include dir set by tools/pio_teensy.py)
#elif defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
#include <WiFi.h>
#endif

#ifndef DALHAL_FAILSAFE_STA_CONNECT_TIMEOUT_MS
#define DALHAL_FAILSAFE_STA_CONNECT_TIMEOUT_MS 60000
#endif

namespace Network {

#if defined(ESP32) || defined(ESP8266)

    bool IsUp() {
#if DALHAL_NET_W5500_SUPPORT
        if (EthW5500Link::IsUp()) { return true; }
#endif
#if defined(DALHAL_NET_LINK_WIFI)
        if (WiFiLink::IsUp()) { return true; }
#endif
        return false;
    }

    /** the IP of the preferred link that is up (Ethernet before WiFi) */
    IPAddress LocalIP() {
#if DALHAL_NET_W5500_SUPPORT
        if (EthW5500Link::IsUp()) { return EthW5500Link::LocalIP(); }
#endif
#if defined(DALHAL_NET_LINK_WIFI)
        if (WiFiLink::IsUp()) { return WiFiLink::LocalIP(); }
#endif
        return IPAddress();
    }

    bool HostByName(const char* host, IPAddress& out) {
        // the DNS resolver is shared by all lwIP interfaces
        return WiFiLink::HostByName(host, out);
    }

    static EventCallback eventCallback = nullptr;
    static bool wasUp = false;

    /** emits Up/Down on every transition, so services are restarted after each reconnect (as before) */
    static void CheckUpDown() {
        bool up = IsUp();
        if (up == wasUp) { return; }
        wasUp = up;
        if (up && MdnsEnabled()) Mdns::Start(); // once, the responder follows the link itself afterwards
        if (eventCallback != nullptr) {
            eventCallback(up ? Event::Up : Event::Down);
        }
    }

    void SetEventCallback(EventCallback callback) {
        eventCallback = callback;
    }

    void PreInit() {
        WiFiLink::PreInit();
    }

    /** starts all links and waits for the first one with an IP (at most the WiFi STA timeout, 8 s), so the
        network services and the cfg (HomeAssistant discovery) find a working network at boot; the other links
        continue in the background */
    void Begin() {
#if DALHAL_NET_W5500_SUPPORT
        EthW5500Link::ConfigureFromBuildFlags(); // when /sys/cfg.json did not configure it (no-op without the flags)
        EthW5500Link::Begin(); // does nothing when not configured, does not wait
#endif
#if defined(DALHAL_NET_LINK_WIFI)
        WiFiLink::Begin(&IsUp); // waits for WiFi, or less when Ethernet got its IP first
#else
        const uint32_t t = millis();
        while (!IsUp() && (millis() - t) < DALHAL_WIFI_STA_TIMEOUT_MS) {
            Loop();
            delay(1); // lets the idle task run (task watchdog)
            Platform::WatchdogFeed();
        }
#endif
        CheckUpDown();
    }

    void Loop() {
#if DALHAL_NET_W5500_SUPPORT
        EthW5500Link::Loop();
#endif
#if defined(DALHAL_NET_LINK_WIFI)
        WiFiLink::Loop();
#endif
        CheckUpDown();
    }

    void BeginFailsafe() {
        // Ethernet first as it is the primary way in, the WiFi failsafe AP is always started as backup
#if DALHAL_NET_W5500_SUPPORT
        EthW5500Link::ConfigureFromBuildFlags(); // failsafe does not read /sys/cfg.json: only the build flags
        EthW5500Link::BeginFailsafe();
#endif
        WiFiLink::BeginFailsafe(DALHAL_FAILSAFE_STA_CONNECT_TIMEOUT_MS);
    }

    void LoopFailsafe() {
#if DALHAL_NET_W5500_SUPPORT
        EthW5500Link::LoopFailsafe();
#endif
        WiFiLink::LoopFailsafe();
    }

#elif defined(DALHAL_PLATFORM_TEENSY4)

    // one link: the built-in Ethernet (no WiFi, so no failsafe AP: failsafe uses the same link)
    bool IsUp() { return EthNativeLink::IsUp(); }
    IPAddress LocalIP() { return EthNativeLink::LocalIP(); }
    bool HostByName(const char* host, IPAddress& out) { return EthNativeLink::HostByName(host, out); }

    static EventCallback eventCallback = nullptr;
    static bool wasUp = false;

    static void CheckUpDown() {
        bool up = IsUp();
        if (up == wasUp) { return; }
        wasUp = up;
        if (up && MdnsEnabled()) Mdns::Start(); // once, the responder follows the link itself afterwards
        if (eventCallback != nullptr) {
            eventCallback(up ? Event::Up : Event::Down);
        }
    }

    void SetEventCallback(EventCallback callback) { eventCallback = callback; }
    void PreInit() {}

    /** starts the link and waits for an IP at most DALHAL_ETH_TIMEOUT_MS (DHCP), the link continues after that */
    void Begin() {
#ifndef DALHAL_ETH_TIMEOUT_MS
#define DALHAL_ETH_TIMEOUT_MS 8000
#endif
        EthNativeLink::Begin();
        const uint32_t t = millis();
        while (!IsUp() && (millis() - t) < DALHAL_ETH_TIMEOUT_MS) {
            Loop();
            delay(1);
            Platform::WatchdogFeed();
        }
        CheckUpDown();
    }

    void Loop() {
        EthNativeLink::Loop();
        CheckUpDown();
    }

    /** failsafe mode does not read /sys/cfg.json: the Ethernet hardware comes from the copy DALHAL keeps for the
        recovery updater (shared/tb_netcfg.h, written at every normal boot). W5500 polled, as the updater */
    void BeginFailsafe() {
        tb_netcfg_t c;
        if (tb_netcfg_read(&c) && c.kind == TB_NET_W5500 && c.cs >= 0) {
            if (c.sck >= 0) SPI.setSCK(c.sck);
            if (c.miso >= 0) SPI.setMISO(c.miso);
            if (c.mosi >= 0) SPI.setMOSI(c.mosi);
            EthNativeLink::W5500Config w;
            w.cs = c.cs; w.rst = c.rst; w.irq = -1;
            w.sck = c.sck; w.miso = c.miso; w.mosi = c.mosi;
            EthNativeLink::UseW5500(w);
        }
        EthNativeLink::Begin();
    }
    void LoopFailsafe() { EthNativeLink::Loop(); }

#elif defined(DALHAL_BACKEND_PICOSDK)

    // one link: the W5500 (no WiFi, so no failsafe AP: failsafe uses the same link, with the wiring of the build
    // flags when /sys/cfg.json has no W5500 item, failsafe mode does not read it)
    bool IsUp() { return EthW5500Link::IsUp(); }
    IPAddress LocalIP() { return EthW5500Link::LocalIP(); }
    bool HostByName(const char* host, IPAddress& out) {
        uint32_t ip;
        if (!PicoNet::HostByName(host, ip)) return false;
        out = IPAddress(ip);
        return true;
    }

    static EventCallback eventCallback = nullptr;
    static bool wasUp = false;

    static void CheckUpDown() {
        bool up = IsUp();
        if (up == wasUp) { return; }
        wasUp = up;
        if (up && MdnsEnabled()) Mdns::Start(); // once, the responder follows the link itself afterwards
        if (eventCallback != nullptr) {
            eventCallback(up ? Event::Up : Event::Down);
        }
    }

    void SetEventCallback(EventCallback callback) { eventCallback = callback; }
    void PreInit() {}

    /** starts the link and waits for an IP at most DALHAL_ETH_TIMEOUT_MS (DHCP), the link continues after that */
    void Begin() {
#ifndef DALHAL_ETH_TIMEOUT_MS
#define DALHAL_ETH_TIMEOUT_MS 8000
#endif
        EthW5500Link::Begin();
        const uint32_t t = millis();
        while (!IsUp() && (millis() - t) < DALHAL_ETH_TIMEOUT_MS) {
            Loop();
            Platform::WatchdogFeed();
        }
        CheckUpDown();
    }

    void Loop() {
        EthW5500Link::Loop();
        CheckUpDown();
    }

    void BeginFailsafe() { EthW5500Link::BeginFailsafe(); }
    void LoopFailsafe() { EthW5500Link::LoopFailsafe(); }

#elif defined(_WIN32) || defined(__linux__) || defined(__APPLE__)

    bool IsUp() {

        return WiFi.status() == WL_CONNECTED;
    }

    IPAddress LocalIP() {
        return WiFi.localIP();
    }

    bool HostByName(const char* host, IPAddress& out) {
        return WiFi.hostByName(host, out) == 1;
    }

#endif

}

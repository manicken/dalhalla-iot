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
#include "DeviceUID.h"
#include <cstdio>
#include <cstdint>
#include <cinttypes> // PRIX32, uint32_t is long on xtensa/riscv/arm gcc

bool DeviceUID::initialized = false;
    bool DeviceUID::overridden = false;
    char DeviceUID::g_deviceUID[13];

    void DeviceUID::Init() {
        if (initialized) return;

        uint64_t uid = getDeviceUID();
        uint32_t uid_MSB  = (uid>>32) & 0xFFFF; // only care for the 4 nibbles as getDeviceUID only encode in 48 bits
        uint32_t uid_LSB  = uid & 0xFFFFFFFF;
        snprintf(g_deviceUID, sizeof(g_deviceUID),
        "%04" PRIX32 "%08" PRIX32, uid_MSB, uid_LSB);
        initialized = true;
    }

    void DeviceUID::Set(const char* uid) {
        for (size_t i = 0; i < sizeof(g_deviceUID); ++i) {
            g_deviceUID[i] = uid[i];
            if (uid[i] == '\0') break;
        }
        g_deviceUID[sizeof(g_deviceUID)-1] = '\0';
        initialized = true;
        overridden = true;
    }

    void DeviceUID::Get(char* target) {
        uint64_t uid = getDeviceUID();
        uint32_t uid_MSB  = (uid>>32) & 0xFFFF; // only care for the 4 nibbles as getDeviceUID only encode in 48 bits
        uint32_t uid_LSB  = uid & 0xFFFFFFFF;
        snprintf(target, 13, "%04" PRIX32 "%08" PRIX32, uid_MSB, uid_LSB);
    }

#if defined(ESP8266)

//#include <esp8266.h>
extern "C" {
#include <user_interface.h>
}

    

    


uint64_t getDeviceUID() {
    uint8_t mac[6];
    wifi_get_macaddr(STATION_IF, mac);
    uint64_t id = 0;
    for (int i = 0; i < 6; ++i) id = (id << 8) | mac[i];
    return id;
}

DALHAL_DeviceUID getDALHAL_DeviceUID() {
    return getDeviceUID();
}

#elif defined(ESP32)
#include <esp_system.h>
#include <esp_mac.h> // esp_read_mac, own header since ESP-IDF 5

uint64_t getDeviceUID() {
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    uint64_t id = 0;
    for (int i = 0; i < 6; ++i) {
        id = (id << 8) | mac[i];
    }
    return id;
}

#elif defined(__IMXRT1062__) // Teensy 4: the MAC of the built-in Ethernet (from the chip fuses)
#include <QNEthernet.h>

uint64_t getDeviceUID() {
    uint8_t mac[6];
    qindesign::network::Ethernet.macAddress(mac);
    uint64_t id = 0;
    for (int i = 0; i < 6; ++i) {
        id = (id << 8) | mac[i];
    }
    return id;
}

#elif defined(DALHAL_PICO_SDK) // Pico: the MAC made from the unique id of the flash chip (ports/pico-sdk/PicoNet)
#include <PicoMac.h>

uint64_t getDeviceUID() {
    uint8_t mac[6];
    PicoMac::Get(mac);
    uint64_t id = 0;
    for (int i = 0; i < 6; ++i) {
        id = (id << 8) | mac[i];
    }
    return id;
}

#else // Desktop fallback
#include <cstring>


#if defined(_WIN32)
#include <windows.h>
#include <iphlpapi.h>
#pragma comment(lib, "iphlpapi.lib")
#elif defined(__APPLE__) || defined(__linux__)
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <cerrno>
#include <cstdio>
#endif

uint64_t getDeviceUID() {
    uint8_t mac[6] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF}; // default dummy UID

#if defined(_WIN32)
    IP_ADAPTER_INFO AdapterInfo[16];
    DWORD dwBufLen = sizeof(AdapterInfo);
    if (GetAdaptersInfo(AdapterInfo, &dwBufLen) == NO_ERROR) {
        memcpy(mac, AdapterInfo[0].Address, 6);
    }

#elif defined(__APPLE__) || defined(__linux__)
    struct ifaddrs *ifap, *ifa;
    if (getifaddrs(&ifap) == 0) {
        for (ifa = ifap; ifa; ifa = ifa->ifa_next) {
            if (ifa->ifa_addr && ifa->ifa_addr->sa_family == AF_LINK) {
                struct sockaddr_dl* sdl = (struct sockaddr_dl*)ifa->ifa_addr;
                if (sdl->sdl_alen == 6) {
                    memcpy(mac, (uint8_t*)LLADDR(sdl), 6);
                    break;
                }
            }
        }
        freeifaddrs(ifap);
    }
#endif

    uint64_t id = 0;
    for(int i=0;i<6;i++) id = (id<<8)|mac[i];
    return id;
}
#endif

void uidToHex(uint64_t uid, char* buffer) {
    sprintf(buffer, "%012llX", uid);
}
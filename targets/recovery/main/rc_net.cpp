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

#include "rc_net.h"
#include "rc_config.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <sdkconfig.h>
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_eth.h"
#include "esp_eth_mac_spi.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "lwip/ip4_addr.h"

namespace Recovery {
namespace Net {

    static esp_netif_t* sta = nullptr;
    static esp_netif_t* ethNetif = nullptr;
    static bool staConfigured = false;
    static bool apStarted = false;
    static std::atomic<bool> scanning{false}; // no reconnect while a scan runs (a connect attempt fails the scan)
    static constexpr uint32_t AP_AFTER_MS = 20000;
    static std::atomic<bool> staIP{false}, ethIP{false}, ethLink{false};
    static uint32_t ethLinkSinceMs = 0;
    static bool ethWasUp = false, ethStaticApplied = false;

    static void OnEvent(void*, esp_event_base_t base, int32_t id, void* data) {
        if (base == WIFI_EVENT) {
            if (id == WIFI_EVENT_STA_START && staConfigured) esp_wifi_connect();
            else if (id == WIFI_EVENT_STA_DISCONNECTED) { staIP = false; if (staConfigured && !scanning) esp_wifi_connect(); }
        } else if (base == IP_EVENT) {
            const ip_event_got_ip_t* ev = static_cast<const ip_event_got_ip_t*>(data);
            if (id == IP_EVENT_STA_GOT_IP) { staIP = true; printf("recovery: WiFi IP " IPSTR "\r\n", IP2STR(&ev->ip_info.ip)); }
            else if (id == IP_EVENT_STA_LOST_IP) staIP = false;
            else if (id == IP_EVENT_ETH_GOT_IP) { ethIP = true; printf("recovery: Ethernet IP " IPSTR "\r\n", IP2STR(&ev->ip_info.ip)); }
            else if (id == IP_EVENT_ETH_LOST_IP) ethIP = false;
        } else if (base == ETH_EVENT) {
            if (id == ETHERNET_EVENT_CONNECTED) { ethLink = true; printf("recovery: Ethernet link up\r\n"); }
            else if (id == ETHERNET_EVENT_DISCONNECTED) { ethLink = false; ethIP = false; }
        }
    }

    static void BeginWiFi() {
        sta = esp_netif_create_default_wifi_sta();
        esp_netif_set_hostname(sta, cfg.host);
        wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
        if (esp_wifi_init(&init) != ESP_OK) { printf("recovery: WiFi init failed\r\n"); return; }
        // the STA settings DALHAL stored are loaded by esp_wifi_init, from here on nothing is written back
        // (the access point fallback must not overwrite DALHAL's settings)
        esp_wifi_set_storage(WIFI_STORAGE_RAM);
        wifi_config_t c = {};
        esp_wifi_get_config(WIFI_IF_STA, &c);
        staConfigured = (c.sta.ssid[0] != 0);
        if (staConfigured) printf("recovery: WiFi \"%s\"\r\n", (const char*)c.sta.ssid);
        else printf("recovery: no WiFi credentials stored\r\n");
        esp_wifi_set_mode(WIFI_MODE_STA);
        esp_wifi_start();
        // no modem sleep (the ESP-IDF default): espota waits for an answer after every 1 KB chunk, with modem
        // sleep every one of them can wait for the next DTIM beacon (100-300 ms), DALHAL turns it off too
        esp_wifi_set_ps(WIFI_PS_NONE);
    }

    static void BeginEthernet() {
#if CONFIG_IDF_TARGET_ESP32
        const spi_host_device_t hosts[] = { SPI3_HOST, SPI2_HOST };
#else
        const spi_host_device_t hosts[] = { SPI2_HOST };
#endif
        if (cfg.ethBus >= sizeof(hosts) / sizeof(hosts[0])) { printf("recovery: W5500 bus index invalid\r\n"); return; }
        const spi_host_device_t host = hosts[cfg.ethBus];
        spi_bus_config_t bus = {};
        bus.sclk_io_num = cfg.sck; bus.miso_io_num = cfg.miso; bus.mosi_io_num = cfg.mosi;
        bus.quadwp_io_num = -1; bus.quadhd_io_num = -1;
        if (spi_bus_initialize(host, &bus, SPI_DMA_CH_AUTO) != ESP_OK) { printf("recovery: SPI bus failed\r\n"); return; }
        gpio_install_isr_service(0);

        spi_device_interface_config_t dev = {};
        dev.mode = 0;
        dev.clock_speed_hz = (int)cfg.mhz * 1000 * 1000;
        dev.queue_size = 20;
        dev.spics_io_num = cfg.cs;
        eth_w5500_config_t w5500 = ETH_W5500_DEFAULT_CONFIG(host, &dev);
        w5500.int_gpio_num = cfg.irq;
        if (cfg.irq < 0) w5500.poll_period_ms = 10;
        eth_mac_config_t macConfig = ETH_MAC_DEFAULT_CONFIG();
        eth_phy_config_t phyConfig = ETH_PHY_DEFAULT_CONFIG();
        phyConfig.reset_gpio_num = cfg.rst;
        esp_eth_mac_t* mac = esp_eth_mac_new_w5500(&w5500, &macConfig);
        esp_eth_phy_t* phy = esp_eth_phy_new_w5500(&phyConfig);
        esp_eth_config_t ethConfig = ETH_DEFAULT_CONFIG(mac, phy);
        esp_eth_handle_t eth = nullptr;
        if (mac == nullptr || phy == nullptr || esp_eth_driver_install(&ethConfig, &eth) != ESP_OK) {
            printf("recovery: W5500 not found\r\n");
            return;
        }
        uint8_t macAddr[6] = {};
        if (esp_read_mac(macAddr, ESP_MAC_ETH) != ESP_OK) {
            uint8_t staMac[6] = {};
            esp_read_mac(staMac, ESP_MAC_WIFI_STA);
            esp_derive_local_mac(macAddr, staMac);
        }
        esp_eth_ioctl(eth, ETH_CMD_S_MAC_ADDR, macAddr); // the same MAC as DALHAL uses, so DHCP gives the same IP
        esp_netif_config_t netifConfig = ESP_NETIF_DEFAULT_ETH();
        ethNetif = esp_netif_new(&netifConfig);
        esp_netif_set_hostname(ethNetif, cfg.host);
        esp_netif_attach(ethNetif, esp_eth_new_netif_glue(eth));
        esp_eth_start(eth);
        printf("recovery: W5500 started\r\n");
    }

    void Begin() {
        esp_netif_init();
        esp_event_loop_create_default();
        esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &OnEvent, nullptr);
        esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, &OnEvent, nullptr);
        esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, &OnEvent, nullptr);
        BeginWiFi();
        if (cfg.eth) BeginEthernet();
    }

    static void ApplyEthStatic() {
        esp_netif_ip_info_t info = {};
        if (!ip4addr_aton(cfg.ip, reinterpret_cast<ip4_addr_t*>(&info.ip))) { printf("recovery: static IP invalid\r\n"); return; }
        ip4addr_aton(cfg.gw[0] ? cfg.gw : "0.0.0.0", reinterpret_cast<ip4_addr_t*>(&info.gw));
        ip4addr_aton(cfg.mask[0] ? cfg.mask : "255.255.255.0", reinterpret_cast<ip4_addr_t*>(&info.netmask));
        esp_netif_dhcpc_stop(ethNetif);
        if (esp_netif_set_ip_info(ethNetif, &info) == ESP_OK) {
            ethIP = true;
            printf("recovery: no DHCP answer, Ethernet static IP %s\r\n", cfg.ip);
        }
    }

    static void StartAccessPoint() {
        apStarted = true;
        esp_netif_create_default_wifi_ap();
        uint8_t mac[6] = {};
        // the STA (base) MAC: the same digits as DALHAL's access points and its format/delete confirm token
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
        wifi_config_t ap = {};
        int n = snprintf((char*)ap.ap.ssid, sizeof(ap.ap.ssid), "DALHAL-Recovery-%02X%02X%02X", mac[3], mac[4], mac[5]);
        ap.ap.ssid_len = (uint8_t)n;
        strcpy((char*)ap.ap.password, "12345678");
        ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
        ap.ap.max_connection = 2;
        ap.ap.channel = 1;
        esp_wifi_set_mode(WIFI_MODE_APSTA); // the STA keeps trying
        esp_wifi_set_config(WIFI_IF_AP, &ap);
        printf("recovery: no network, access point \"%s\" (12345678), http://192.168.4.1\r\n", (const char*)ap.ap.ssid);
    }

    void Loop(uint32_t nowMs) {
        if (ethNetif != nullptr && cfg.ip[0] && !ethStaticApplied) {
            const bool up = ethLink.load();
            if (up && !ethWasUp) ethLinkSinceMs = nowMs;
            ethWasUp = up;
            if (up && !ethIP && (nowMs - ethLinkSinceMs) > 10000) { ethStaticApplied = true; ApplyEthStatic(); }
        }
        // the access point: at once when there is no way in at all (no WiFi settings, no Ethernet: a new device),
        // else after AP_AFTER_MS without an IP (the STA keeps trying next to it)
        const uint32_t apAfterMs = (!staConfigured && ethNetif == nullptr) ? 0 : AP_AFTER_MS;
        if (!apStarted && !HasIP() && nowMs >= apAfterMs) StartAccessPoint();
    }

    bool HasIP() { return staIP || ethIP; }

    bool SetWiFi(const char* ssid, const char* pass) {
        if (sta == nullptr) return false;
        const size_t ssidLen = strlen(ssid), passLen = strlen(pass);
        if (ssidLen == 0 || ssidLen > 32 || passLen > 64) return false;
        wifi_config_t c = {};
        memcpy(c.sta.ssid, ssid, ssidLen);
        memcpy(c.sta.password, pass, passLen); // 64 chars = a hex PSK, no terminator needed
        // only here the recovery writes the WiFi settings: to the same NVS place DALHAL reads them from
        esp_wifi_set_storage(WIFI_STORAGE_FLASH);
        const esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &c);
        esp_wifi_set_storage(WIFI_STORAGE_RAM);
        if (err != ESP_OK) { printf("recovery: WiFi settings not saved (%d)\r\n", (int)err); return false; }
        printf("recovery: WiFi settings saved, \"%s\"\r\n", ssid);
        staConfigured = true;
        esp_wifi_disconnect(); // OnEvent reconnects with the new settings
        esp_wifi_connect();
        return true;
    }

    int Scan(wifi_ap_record_t* out, uint16_t max) {
        if (sta == nullptr) return -1;
        scanning = true;
        const bool reconnect = staConfigured && !staIP;
        if (reconnect) esp_wifi_disconnect(); // a running connect attempt makes the scan fail (ESP_ERR_WIFI_STATE)
        wifi_scan_config_t sc = {};
        sc.show_hidden = true;
        esp_err_t err = esp_wifi_scan_start(&sc, true);
        uint16_t n = max;
        if (err == ESP_OK) err = esp_wifi_scan_get_ap_records(&n, out); // the strongest max of them, frees the list
        scanning = false;
        if (reconnect) esp_wifi_connect();
        if (err != ESP_OK) { printf("recovery: WiFi scan failed (%d)\r\n", (int)err); return -1; }
        return n;
    }
}
}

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

// W5500 link on ESP-IDF: the esp_eth W5500 driver (raw MAC mode) on a Drivers::SPI_Bus, with its own esp_netif
// under lwIP. Configured from /sys/cfg.json or the build flags, see EthW5500Link.h.

#include <System/Platform/Platform.h>
#include "EthW5500Link.h"
#include <System/Network/Network.h> // Hostname

#if defined(ESP32) && DALHAL_NET_W5500_SUPPORT && defined(DALHAL_BACKEND_ESPIDF)

#include <atomic>
#include <cstdio>
#include <sdkconfig.h>
#include "esp_eth.h"
#include "esp_eth_mac_spi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_mac.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Drivers/SPI/DALHAL_SPI_Bus.h>

#if !CONFIG_ETH_SPI_ETHERNET_W5500
#error "the W5500 link needs CONFIG_ETH_SPI_ETHERNET_W5500=y (targets/esp-idf/sdkconfig.defaults)"
#endif

namespace Network {
namespace EthW5500Link {

    static Config cfg;
    static bool configured = false;
    static int spiHost = -1;

    static esp_eth_handle_t eth = nullptr;
    static esp_netif_t* netif = nullptr;
    static bool started = false;
    static bool fallbackApplied = false;
    static uint32_t linkUpSinceMs = 0;
    static bool wasLinkUp = false;

    // written by the event handlers (event task), read by the DALHAL loop
    static std::atomic<bool> linkUp{false};
    static std::atomic<bool> hasIP{false};

    static void OnEvent(void* arg, esp_event_base_t base, int32_t id, void* data) {
        (void)arg;
        // printf from the event task, the link changes are rare and help when the cable/switch is the problem
        if (base == ETH_EVENT) {
            if (id == ETHERNET_EVENT_CONNECTED) { linkUp = true; printf("[ETH] link up\r\n"); }
            else if (id == ETHERNET_EVENT_DISCONNECTED) { linkUp = false; hasIP = false; printf("[ETH] link down\r\n"); }
            else if (id == ETHERNET_EVENT_STOP) { linkUp = false; hasIP = false; }
        } else if (base == IP_EVENT) {
            if (id == IP_EVENT_ETH_GOT_IP) {
                hasIP = true;
                const ip_event_got_ip_t* ev = static_cast<const ip_event_got_ip_t*>(data);
                printf("[ETH] got IP " IPSTR "\r\n", IP2STR(&ev->ip_info.ip));
            }
            else if (id == IP_EVENT_ETH_LOST_IP) { hasIP = false; printf("[ETH] lost IP\r\n"); }
        }
    }

    static bool Check(esp_err_t err, const char* what) {
        if (err == ESP_OK) return true;
        printf("[ETH] ERROR: %s: %s\r\n", what, esp_err_to_name(err));
        return false;
    }

    static void LockPins() {
        static const char OWNER[] = "W5500";
        const int pins[] = { cfg.sck, cfg.miso, cfg.mosi, cfg.cs, cfg.irq, cfg.rst };
        for (int pin : pins) {
            // a pin already locked by the SD card on the same bus (SCK/MISO/MOSI) stays with it, that is fine
            if (pin >= 0) DALHAL::GPIO_manager::ReserveSystemPin((uint8_t)pin, OWNER);
        }
    }

    bool Configure(const Config& config) {
        if (configured) return false;
        cfg = config;
        configured = true;
        LockPins(); // also when the module is not found yet: it is retried at runtime, cfg.json must not take its pins
        return true;
    }

    void ConfigureFromBuildFlags() {
#if defined(DALHAL_NET_LINK_W5500)
        if (configured) return;
        Config c;
        c.spiBus = DALHAL_ETH_W5500_SPI_BUS;
        c.sck = DALHAL_ETH_W5500_SCK; c.miso = DALHAL_ETH_W5500_MISO; c.mosi = DALHAL_ETH_W5500_MOSI;
        c.cs = DALHAL_ETH_W5500_CS; c.irq = DALHAL_ETH_W5500_IRQ; c.rst = DALHAL_ETH_W5500_RST;
#if defined(DALHAL_ETH_FALLBACK_IP)
        c.fallbackIp = DALHAL_ETH_FALLBACK_IP;
#endif
#if defined(DALHAL_ETH_FALLBACK_GATEWAY)
        c.fallbackGateway = DALHAL_ETH_FALLBACK_GATEWAY;
#endif
#if defined(DALHAL_ETH_FALLBACK_SUBNET)
        c.fallbackSubnet = DALHAL_ETH_FALLBACK_SUBNET;
#endif
#if defined(DALHAL_ETH_FALLBACK_DNS)
        c.fallbackDns = DALHAL_ETH_FALLBACK_DNS;
#endif
        Configure(c);
#endif
    }

    bool IsConfigured() { return configured; }

    const Config* GetConfig() { return configured ? &cfg : nullptr; }

    // the start is done in steps, a later retry (Loop, module connected or powered after boot) continues where
    // the last attempt stopped, so nothing is created twice
    static bool baseReady = false;   // netif/event loop/isr service/SPI bus
    static uint32_t lastStartTryMs = 0;
    static bool notFoundLogged = false;

    static bool InitBase() {
        if (baseReady) return true;
        // the WiFi port creates these as well, whichever comes first
        esp_err_t err = esp_netif_init();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return Check(err, "esp_netif_init");
        err = esp_event_loop_create_default();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return Check(err, "event loop");
        // the W5500 interrupt handler is IRAM_ATTR, the same flag as FastGpio (DIN/button interrupts)
        err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return Check(err, "gpio isr service");

        // the bus; already open when another system device (SD card) uses it with the same pins: shared
        spiHost = Drivers::SPI_Bus::Open(cfg.spiBus, cfg.sck, cfg.miso, cfg.mosi);
        if (spiHost < 0) return false; // logged by SPI_Bus

        esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, &OnEvent, nullptr);
        esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, &OnEvent, nullptr);
        esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_LOST_IP, &OnEvent, nullptr);
        baseReady = true;
        return true;
    }

    /** the W5500 driver + netif, false when the chip does not answer (logged once until it is found) */
    static bool InstallDriver() {
        if (eth != nullptr) return true;
        spi_device_interface_config_t dev = {};
        dev.mode = 0;
        dev.clock_speed_hz = (int)cfg.mhz * 1000 * 1000;
        dev.queue_size = 20;
        dev.spics_io_num = cfg.cs;

        eth_w5500_config_t w5500 = ETH_W5500_DEFAULT_CONFIG((spi_host_device_t)spiHost, &dev);
        w5500.int_gpio_num = cfg.irq;
        if (cfg.irq < 0) w5500.poll_period_ms = 10; // no interrupt pin: poll the rx status

        eth_mac_config_t macConfig = ETH_MAC_DEFAULT_CONFIG();
        eth_phy_config_t phyConfig = ETH_PHY_DEFAULT_CONFIG();
        phyConfig.phy_addr = cfg.phyAddr;
        phyConfig.reset_gpio_num = cfg.rst;

        esp_eth_mac_t* mac = esp_eth_mac_new_w5500(&w5500, &macConfig);
        esp_eth_phy_t* phy = esp_eth_phy_new_w5500(&phyConfig);
        if (mac == nullptr || phy == nullptr) {
            if (mac) mac->del(mac);
            if (phy) phy->del(phy);
            printf("[ETH] ERROR: W5500 driver could not be created\r\n");
            return false;
        }

        esp_eth_config_t ethConfig = ETH_DEFAULT_CONFIG(mac, phy);
        esp_err_t err = esp_eth_driver_install(&ethConfig, &eth);
        if (err != ESP_OK) {
            mac->del(mac); // also removes its SPI device from the bus
            phy->del(phy);
            eth = nullptr;
            if (!notFoundLogged) {
                printf("[ETH] W5500 not found (%s), check wiring/pins/power, retrying every 10 s\r\n", esp_err_to_name(err));
                notFoundLogged = true;
            }
            return false;
        }

        // the W5500 has no MAC address of its own: the Ethernet MAC from the eFuse range of the chip
        uint8_t macAddr[6] = {};
        if (esp_read_mac(macAddr, ESP_MAC_ETH) != ESP_OK) {
            uint8_t sta[6] = {};
            esp_read_mac(sta, ESP_MAC_WIFI_STA);
            esp_derive_local_mac(macAddr, sta); // chips without an Ethernet MAC in their range
        }
        esp_eth_ioctl(eth, ETH_CMD_S_MAC_ADDR, macAddr);

        esp_netif_config_t netifConfig = ESP_NETIF_DEFAULT_ETH();
        netif = esp_netif_new(&netifConfig);
        esp_netif_set_hostname(netif, Network::Hostname()); // before esp_eth_start: DHCP sends it
        esp_netif_attach(netif, esp_eth_new_netif_glue(eth));
        printf("[ETH] W5500 found (MAC %02x:%02x:%02x:%02x:%02x:%02x)\r\n",
               macAddr[0], macAddr[1], macAddr[2], macAddr[3], macAddr[4], macAddr[5]);
        return true;
    }

    /** one start attempt, at boot and then from Loop() every 10 s until it worked */
    static void Start() {
        if (started || !configured) { return; }
        lastStartTryMs = millis();
        if (!InitBase() || !InstallDriver()) return;
        if (!Check(esp_eth_start(eth), "esp_eth_start")) return;
        started = true;
        printf("[ETH] W5500 started, waiting for link/DHCP (in the background)\r\n");
    }

    /** DHCP gave no address within the timeout after link up, use the static fallback (once per boot) */
    static void ApplyFallbackIfNeeded() {
        if (cfg.fallbackIp.empty()) return;
        const bool up = linkUp.load();
        if (up && !wasLinkUp) { linkUpSinceMs = millis(); }
        wasLinkUp = up;

        if (fallbackApplied || !up || hasIP) { return; }
        if ((millis() - linkUpSinceMs) < DALHAL_ETH_DHCP_TIMEOUT_MS) { return; }
        fallbackApplied = true;

        IPAddress ip, gateway, subnet(255, 255, 255, 0), dns;
        if (!ip.fromString(cfg.fallbackIp.c_str())) { printf("[ETH] ERROR: invalid fallback IP\r\n"); return; }
        if (!cfg.fallbackGateway.empty()) gateway.fromString(cfg.fallbackGateway.c_str());
        if (!cfg.fallbackSubnet.empty()) subnet.fromString(cfg.fallbackSubnet.c_str());
        if (!cfg.fallbackDns.empty()) dns.fromString(cfg.fallbackDns.c_str());

        esp_netif_dhcpc_stop(netif);
        esp_netif_ip_info_t info = {};
        info.ip.addr = ESP_IP4TOADDR(ip[0], ip[1], ip[2], ip[3]);
        info.gw.addr = ESP_IP4TOADDR(gateway[0], gateway[1], gateway[2], gateway[3]);
        info.netmask.addr = ESP_IP4TOADDR(subnet[0], subnet[1], subnet[2], subnet[3]);
        if (esp_netif_set_ip_info(netif, &info) == ESP_OK) {
            if (dns[0] != 0) {
                esp_netif_dns_info_t dnsInfo = {};
                dnsInfo.ip.type = ESP_IPADDR_TYPE_V4;
                dnsInfo.ip.u_addr.ip4.addr = ESP_IP4TOADDR(dns[0], dns[1], dns[2], dns[3]);
                esp_netif_set_dns_info(netif, ESP_NETIF_DNS_MAIN, &dnsInfo);
            }
            hasIP = true;
            printf("[ETH] no DHCP answer, using fallback IP: %s\r\n", cfg.fallbackIp.c_str());
        } else {
            printf("[ETH] ERROR: could not apply fallback IP\r\n");
        }
    }

    void Begin() {
        // no waiting: link and DHCP come in the background (events), Network::Loop emits Up when the IP is there
        // and the network services start then, the same on every link up after a cable or switch was away
        Start();
    }

    void Loop() {
        if (!configured) { return; }
        if (!started) {
            if ((millis() - lastStartTryMs) >= 10000) Start(); // module connected/powered after boot
            return;
        }
        ApplyFallbackIfNeeded();
    }

    void BeginFailsafe() {
        Begin();
    }

    void LoopFailsafe() {
        Loop();
    }

    bool IsUp() {
        return started && linkUp && hasIP;
    }

    IPAddress LocalIP() {
        esp_netif_ip_info_t info = {};
        if (netif == nullptr || esp_netif_get_ip_info(netif, &info) != ESP_OK) return IPAddress();
        return IPAddress(info.ip.addr);
    }

}
}

#endif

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

#include "PicoNet.h"
#include "W5500Raw.h"
#include "PicoMac.h"

#include <cstring>
#include <sys/time.h>
#include <pico/stdlib.h>
#include <System/Platform/Platform.h> // WatchdogFeed in the waits

#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/etharp.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/timeouts.h"
#include "lwip/pbuf.h"
#include "netif/ethernet.h"

extern "C" {
    /** yield() / delay() of ports/pico-sdk/Arduino */
    void dalhal_net_poll(void) { PicoNet::Poll(); }

    /** the time base of lwIP (NO_SYS) */

    u32_t sys_now(void) { return to_ms_since_boot(get_absolute_time()); }

    /** SNTP (lwipopts.h SNTP_SET_SYSTEM_TIME_US): the time of newlib (time(), localtime) */
    void dalhal_sntp_set_time(unsigned int sec, unsigned int usec) {
        struct timeval tv;
        tv.tv_sec = (time_t)sec;
        tv.tv_usec = (suseconds_t)usec;
        settimeofday(&tv, nullptr);
    }
}

namespace PicoNet {

    static Config cfg;
    static struct netif netif;
    static bool lwipStarted = false;
    static bool netifAdded = false;
    static uint8_t mac[6];
    static uint32_t lastLinkCheckMs = 0;
    static uint32_t lastRetryMs = 0;
    static uint32_t linkUpMs = 0;
    static bool fallbackUsed = false;
    static uint8_t rxBuf[1536];

    static err_t LinkOutput(struct netif* nif, struct pbuf* p) {
        (void)nif;
        if (p->tot_len > 1514) return ERR_BUF;
        if (!W5500Raw::SendBegin(p->tot_len)) return ERR_IF;
        for (struct pbuf* q = p; q != nullptr; q = q->next) W5500Raw::SendPiece((const uint8_t*)q->payload, q->len);
        return W5500Raw::SendEnd() ? ERR_OK : ERR_IF;
    }

    static err_t NetifInit(struct netif* nif) {
        nif->name[0] = 'e';
        nif->name[1] = '0';
        nif->mtu = 1500;
        nif->hwaddr_len = 6;
        memcpy(nif->hwaddr, mac, 6);
        nif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET | NETIF_FLAG_IGMP;
        nif->output = etharp_output;
        nif->linkoutput = LinkOutput;
#if LWIP_NETIF_HOSTNAME
        nif->hostname = cfg.hostname;
#endif
        return ERR_OK;
    }

    static void PollOnce();

    static bool StartChip() {
        return W5500Raw::Begin(cfg.spi, cfg.cs, cfg.rst, cfg.hz, mac);
    }

    bool Begin(const Config& config) {
        cfg = config;
        PicoMac::Get(mac);
        if (!lwipStarted) {
            lwip_init();
            lwipStarted = true;
        }
        const bool ok = StartChip();
        if (!netifAdded) {
            netif_add(&netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4, nullptr, NetifInit, ethernet_input);
            netif_set_default(&netif);
            netif_set_up(&netif);
            dhcp_start(&netif); // waits for the link itself (netif_set_link_up restarts it)
            netifAdded = true;
        }
        lastRetryMs = sys_now();
        return ok;
    }

    bool Started() { return W5500Raw::Started(); }

    static void CheckLink(uint32_t now) {
        const bool up = W5500Raw::LinkUp();
        if (up && !netif_is_link_up(&netif)) {
            netif_set_link_up(&netif);
            linkUpMs = now;
            fallbackUsed = false;
        } else if (!up && netif_is_link_up(&netif)) {
            netif_set_link_down(&netif);
            if (fallbackUsed) { // the static fallback is dropped, DHCP is asked again on the next link
                netif_set_addr(&netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
                dhcp_start(&netif);
                fallbackUsed = false;
            }
        }
        // the static fallback when DHCP gave nothing
        if (up && !fallbackUsed && cfg.fallbackIp != 0 && !dhcp_supplied_address(&netif) &&
            now - linkUpMs > cfg.dhcpTimeoutMs) {
            dhcp_stop(&netif);
            ip4_addr_t ip, gw, mask;
            ip.addr = cfg.fallbackIp; gw.addr = cfg.fallbackGateway; mask.addr = cfg.fallbackMask ? cfg.fallbackMask : PP_HTONL(0xFFFFFF00UL);
            netif_set_addr(&netif, &ip, &mask, &gw);
            if (cfg.fallbackDns != 0) { ip_addr_t d; ip_addr_set_ip4_u32(&d, cfg.fallbackDns); dns_setserver(0, &d); }
            fallbackUsed = true;
        }
    }

    static bool inPoll = false;

    void Poll() {
        if (!netifAdded || inPoll) return; // never nested (a wait inside a handler that a poll called)
        inPoll = true;
        PollOnce();
        inPoll = false;
    }

    static void PollOnce() {
        const uint32_t now = sys_now();

        if (!W5500Raw::Started()) {
            if (now - lastRetryMs >= 10000) { lastRetryMs = now; StartChip(); } // not answering: try again
            sys_check_timeouts();
            return;
        }
        // at most a few frames per call, so one busy network does not hold the main loop
        for (int n = 0; n < 8; n++) {
            const uint16_t len = W5500Raw::NextFrameLength();
            if (len == 0) break;
            struct pbuf* p = pbuf_alloc(PBUF_RAW, len, PBUF_POOL);
            if (p == nullptr) { W5500Raw::ReadFrame(rxBuf, 0); break; } // no room: dropped (TCP sends it again)
            W5500Raw::ReadFrame(rxBuf, len);
            pbuf_take(p, rxBuf, len);
            if (netif.input(p, &netif) != ERR_OK) pbuf_free(p);
        }
        if (now - lastLinkCheckMs >= 250) {
            lastLinkCheckMs = now;
            CheckLink(now);
        }
        sys_check_timeouts();
    }

    bool IsUp() {
        return netifAdded && netif_is_link_up(&netif) && !ip4_addr_isany_val(*netif_ip4_addr(&netif));
    }

    uint32_t LocalIP() {
        return netifAdded ? ip4_addr_get_u32(netif_ip4_addr(&netif)) : 0;
    }

    struct DnsWait { bool done; bool ok; uint32_t ip; };

    static void DnsFound(const char* name, const ip_addr_t* addr, void* arg) {
        (void)name;
        DnsWait* w = static_cast<DnsWait*>(arg);
        w->done = true;
        w->ok = addr != nullptr;
        if (addr != nullptr) w->ip = ip4_addr_get_u32(ip_2_ip4(addr));
    }

    bool HostByName(const char* host, uint32_t& ip, uint32_t timeoutMs) {
        if (host == nullptr || *host == '\0') return false;
        ip4_addr_t lit;
        if (ip4addr_aton(host, &lit)) { ip = ip4_addr_get_u32(&lit); return true; }
        if (!IsUp()) return false;
        static DnsWait wait; // static: lwIP may call back after a timeout here (the next lookup resets it)
        wait = {false, false, 0};
        ip_addr_t addr;
        const err_t e = dns_gethostbyname(host, &addr, DnsFound, &wait);
        if (e == ERR_OK) { ip = ip4_addr_get_u32(ip_2_ip4(&addr)); return true; }
        if (e != ERR_INPROGRESS) return false;
        const uint32_t t0 = sys_now();
        while (!wait.done && sys_now() - t0 < timeoutMs) {
            Poll();
            Platform::WatchdogFeed();
        }
        if (!wait.done || !wait.ok) return false;
        ip = wait.ip;
        return true;
    }

    struct netif* Netif() { return netifAdded ? &netif : nullptr; }

    const uint8_t* Mac() { return mac; }

}

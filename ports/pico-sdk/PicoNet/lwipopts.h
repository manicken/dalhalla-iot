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
  lwIP options of the pico-sdk backend: NO_SYS (no RTOS, DALHAL's main loop polls the stack: PicoNet::Poll), only
  the raw API (PicoTcp: the TCP client/server of DALHAL), IPv4, DHCP, DNS, mDNS (IGMP), SNTP.
  RAM: about 40 KB (the pbuf pool for received frames, MEM_SIZE for sent data, the PCBs).
*/

#pragma once

#define NO_SYS                          1
#define LWIP_SOCKET                     0
#define LWIP_NETCONN                    0
#define SYS_LIGHTWEIGHT_PROT            0   // one main loop, never from an interrupt

#define MEM_LIBC_MALLOC                 0
#define MEM_ALIGNMENT                   4
#define MEM_SIZE                        (16 * 1024)   // sent TCP data (copied) + UDP
#define MEMP_NUM_PBUF                   16
#define PBUF_POOL_SIZE                  16            // received frames, ~1.5 KB each
#define MEMP_NUM_TCP_PCB                12            // HTTP + WebSocket (DALHAL_HTTP_MAX_CONNECTIONS) + clients
#define MEMP_NUM_TCP_PCB_LISTEN         4
#define MEMP_NUM_TCP_SEG                32
#define MEMP_NUM_UDP_PCB                6             // DHCP, DNS, mDNS, SNTP
#define MEMP_NUM_ARP_QUEUE              10
#define MEMP_NUM_SYS_TIMEOUT            (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 8)

#define LWIP_IPV4                       1
#define LWIP_IPV6                       0
#define LWIP_ARP                        1
#define LWIP_ETHERNET                   1
#define LWIP_ICMP                       1
#define LWIP_RAW                        0
#define LWIP_UDP                        1
#define LWIP_TCP                        1
#define LWIP_DHCP                       1
#define LWIP_ACD                        0
#define LWIP_DHCP_DOES_ACD_CHECK        0
#define LWIP_DNS                        1
#define DNS_MAX_SERVERS                 2
#define LWIP_IGMP                       1             // mDNS
#define LWIP_TCP_KEEPALIVE              1

#define TCP_MSS                         1460
#define TCP_WND                         (4 * TCP_MSS) // what one connection may have in flight to us (PicoTcp
                                                      // acknowledges what DALHAL has read: flow control)
#define TCP_SND_BUF                     (4 * TCP_MSS)
#define TCP_SND_QUEUELEN                ((4 * TCP_SND_BUF + (TCP_MSS - 1)) / TCP_MSS)
#define TCP_LISTEN_BACKLOG              1
#define LWIP_TCP_TIMESTAMPS             0

#define LWIP_NETIF_HOSTNAME             1
#define LWIP_NETIF_STATUS_CALLBACK      1
#define LWIP_NETIF_LINK_CALLBACK        1
#define LWIP_NETIF_TX_SINGLE_PBUF       1             // one frame = one pbuf (the W5500 driver writes it at once)
#define LWIP_NUM_NETIF_CLIENT_DATA      1             // mDNS

#define LWIP_MDNS_RESPONDER             1
#define MDNS_MAX_SERVICES               3

#define LWIP_SNTP                       1
#define SNTP_SERVER_DNS                 1
#define SNTP_MAX_SERVERS                2
#define SNTP_UPDATE_DELAY               (24u * 60u * 60u * 1000u)
#ifdef __cplusplus
extern "C" {
#endif
void dalhal_sntp_set_time(unsigned int sec, unsigned int usec);
#ifdef __cplusplus
}
#endif
#define SNTP_SET_SYSTEM_TIME_US(sec, us) dalhal_sntp_set_time((unsigned int)(sec), (unsigned int)(us))

#define LWIP_CHKSUM_ALGORITHM           3
#define LWIP_STATS                      0
#define LWIP_NOASSERT                   1             // no printf on the USB port (it carries the serial API)
#define LWIP_DEBUG                      0

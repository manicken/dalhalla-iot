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

/*
  QNEthernet external driver of DALHAL (found by QNEthernet's driver_select.h through __has_include, the folder is
  an include dir of tools/pio_teensy.py): both drivers of QNEthernet in one firmware, chosen while running
  (DalhalQnDriver.cpp): the built-in MAC + PHY of the Teensy 4.1 (qn_driver_teensy41.cpp) or a W5500 on SPI in
  MACRAW mode (qn_driver_w5500.cpp). The same lwIP settings for both:
  - MTU / frame length as both drivers have them
  - ETH_PAD_SIZE 2 as the native driver (the W5500 driver handles any pad size)
  - checksums per netif (LWIP_CHECKSUM_CTRL_PER_NETIF): lwIP has the code for them, DalhalQnDriver.cpp turns
    them on/off for the chosen driver. The native driver always lets the hardware insert the IP + protocol
    checksums (its TX descriptors ask for it, the fields must be 0) and checks them in hardware, so lwIP must not
    make them there; a W5500 has no checksum offload, lwIP makes and checks them all.
    (QNPing, not used by DALHAL, would put a software ICMP checksum in its echo requests: wrong on the native
    driver.)
*/

#pragma once

#define MTU           1500
#define MAX_FRAME_LEN 1518  /* without the 4 byte FCS */
#define ETH_PAD_SIZE  2
#define LWIP_CHECKSUM_CTRL_PER_NETIF 1

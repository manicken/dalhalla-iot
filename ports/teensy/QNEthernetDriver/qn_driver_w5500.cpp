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

// the driver of QNEthernet for a W5500 on SPI (MACRAW), compiled here under the namespace
// qindesign::network::dalhal_drv_w5500 (DalhalQnDriver.cpp calls it); the library compiles its own copy to nothing when an
// external driver is there (qnethernet_external_driver.h)

#if defined(__IMXRT1062__)

#define QNETHERNET_INTERNAL_DRIVER_W5500   // what driver_select.h would define for this driver alone

// everything the driver includes first, without the rename below
#include "qnethernet/lwip_driver.h"
#include "qnethernet/drivers/driver_w5500_config.h"
#include <atomic>
#include <cstdio> // printf of the DALHAL patch (tools/pio_teensy.py)
#include <cstring>
#include <type_traits>
#include <Arduino.h>
#include <SPI.h>
#include "lwip/debug.h"
#include "lwip/def.h"
#include "lwip/err.h"
#include "lwip/stats.h"
#include "qnethernet/compat/c++11_compat.h"
#include "qnethernet/internal/ByteBuffer.h"
#include "qnethernet/platforms/pgmspace.h"

#define driver dalhal_drv_w5500   // the token appears only as its namespace name in the driver
#include "qnethernet/drivers/driver_w5500.cpp"
#undef driver

namespace qindesign {
namespace network {
namespace dalhal_drv_w5500 {

/** the link of the W5500 PHY (PHYCFGR LNK), false when the chip did not answer */
bool dalhal_link_up() {
    if (s_initState == EnetInitStates::kStart || s_initState == EnetInitStates::kNoHardware) return false;
    SPITransaction spiTransaction;
    return (*kPHYCFGR & 0x01) != 0;
}

/** nothing: a W5500 that is not used only idles (its PHY keeps the link LEDs) */
void dalhal_power_down() {}

}  // namespace dalhal_drv_w5500
}  // namespace network
}  // namespace qindesign

#endif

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

// the driver of QNEthernet for the built-in MAC + PHY of the Teensy 4.1, compiled here under the namespace
// qindesign::network::dalhal_drv_t41 (DalhalQnDriver.cpp calls it); the library compiles its own copy to nothing when an
// external driver is there (qnethernet_external_driver.h)

#if defined(ARDUINO_TEENSY41)

#define QNETHERNET_INTERNAL_DRIVER_TEENSY41   // what driver_select.h would define for this driver alone

// the checksum settings of driver_teensy41.h (hardware offload: TACC / RACC of the driver are set from them).
// Only this file sees them: lwIP itself has them all on, DalhalQnDriver.cpp turns them off on the netif while this
// driver is the chosen one (qnethernet_external_driver.h)
#include "qnethernet_opts.h"
#if !QNETHERNET_ENABLE_RAW_FRAME_SUPPORT
#define CHECKSUM_GEN_IP      0
#define CHECKSUM_GEN_UDP     0
#define CHECKSUM_GEN_TCP     0
#define CHECKSUM_GEN_ICMP    0
#endif
#define CHECKSUM_CHECK_IP    0
#define CHECKSUM_CHECK_UDP   0
#define CHECKSUM_CHECK_TCP   0
#define CHECKSUM_CHECK_ICMP  0

// everything the driver includes first, without the rename below
#include "qnethernet/lwip_driver.h"
#include <atomic>
#include <cstring>
#include <core_pins.h>
#include <util/atomic.h>
#include "lwip/debug.h"
#include "lwip/err.h"
#include "lwip/stats.h"
#include "qnethernet/hardware/imxrt1060/CCM.h"
#include "qnethernet/hardware/imxrt1060/CCM_ANALOG.h"
#include "qnethernet/hardware/imxrt1060/ENET.h"
#include "qnethernet/hardware/imxrt1060/GPIO.h"
#include "qnethernet/hardware/imxrt1060/IOMUXC.h"
#include "qnethernet/hardware/imxrt1060/IOMUXC_GPR.h"
#include "qnethernet/hardware/imxrt1060/NVIC.h"
#include "qnethernet/hardware/imxrt1060/SCB.h"
#include "qnethernet/platforms/pgmspace.h"

#define driver dalhal_drv_t41   // the token appears only as its namespace name in the driver
#include "qnethernet/drivers/driver_teensy41.cpp"
#undef driver

namespace qindesign {
namespace network {
namespace dalhal_drv_t41 {

/** the link of the PHY (BMSR, read twice: the link bit holds a loss until it is read), false without the PHY */
bool dalhal_link_up() {
    if (s_initState != InitStates::kPHYInitialized && s_initState != InitStates::kInitialized) return false;
    (void)mdio_read(phy_regs::kBMSR);
    return (mdio_read(phy_regs::kBMSR) & phy_vals::kBMSR_LINK_STATUS) != 0;
}

/** powers the PHY down again after a has_hardware() probe, when the W5500 is the chosen one (as deinit() does
    with QNETHERNET_INTERNAL_END_STOPS_ALL) */
void dalhal_power_down() {
    if (s_initState != InitStates::kPHYInitialized) return;
    GPIO7::group->DR_CLEAR = (1u << 15) | (1u << 14); // power off + reset
    disable_enet_clocks();
    s_initState = InitStates::kHasHardware;
}

}  // namespace dalhal_drv_t41
}  // namespace network
}  // namespace qindesign

#endif

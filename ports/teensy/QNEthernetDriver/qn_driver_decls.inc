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

// the driver declarations of qnethernet/lwip_driver.h for one namespace (DALHAL_QN_NS), included once per driver
// by DalhalQnDriver.cpp (no include guard on purpose)

namespace DALHAL_QN_NS {
void get_capabilities(DriverCapabilities* dc);
bool is_unknown();
void get_system_mac(uint8_t mac[ETH_HWADDR_LEN]);
bool get_mac(uint8_t mac[ETH_HWADDR_LEN]);
bool set_mac(const uint8_t mac[ETH_HWADDR_LEN]);
bool has_hardware();
void set_chip_select_pin(int pin);
bool init();
void deinit();
struct pbuf* proc_input(struct netif* netif, int counter);
void poll(struct netif* netif);
void get_link_info(LinkInfo* li);
bool set_link(const LinkSettings* ls);
err_t output(struct pbuf* p);
#if QNETHERNET_ENABLE_RAW_FRAME_SUPPORT
bool output_frame(const void* frame, size_t len);
#endif
#if !QNETHERNET_ENABLE_PROMISCUOUS_MODE
bool set_incoming_mac_address_allowed(const uint8_t mac[ETH_HWADDR_LEN], bool allow);
#endif
void notify_manual_link_state(bool flag);
void restart_auto_negotiation();
void reset_phy();
// DALHAL additions (in qn_driver_<name>.cpp): the link of the PHY after has_hardware(), and powering it down
// again when the other driver is chosen
bool dalhal_link_up();
void dalhal_power_down();
}

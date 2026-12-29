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

// the driver QNEthernet calls (qindesign::network::driver, qnethernet/lwip_driver.h): forwards every call to the
// chosen one of the two drivers (DalhalQnDriver.h). The choice is made at the first call of the begin path
// (has_hardware / is_unknown / init); calls before that do nothing (QNEthernet makes none, only get_system_mac,
// which reads the MAC fuses and is the same in both).

#include "DalhalQnDriver.h"

#if defined(__IMXRT1062__)

#include "qnethernet/lwip_driver.h"
#include "lwip/netif.h"
#include <Arduino.h> // millis, delay

#if defined(ARDUINO_TEENSY41)
#define DALHAL_QN_HAS_NATIVE 1
#else
#define DALHAL_QN_HAS_NATIVE 0
#endif

namespace qindesign {
namespace network {
#if DALHAL_QN_HAS_NATIVE
#define DALHAL_QN_NS dalhal_drv_t41
#include "qn_driver_decls.inc"
#undef DALHAL_QN_NS
#endif
#define DALHAL_QN_NS dalhal_drv_w5500
#include "qn_driver_decls.inc"
#undef DALHAL_QN_NS
}
}

// the INT pin of the patched W5500 driver (its driver_w5500_config.h: #define kInterruptPin dalhal_w5500_irq_pin)
int dalhal_w5500_irq_pin = -1;

namespace DalhalQnDriver {

    static Kind wanted = Kind::Auto;
    static int8_t active = -1; // -1 not chosen yet, 0 built-in, 1 W5500

    void Select(Kind kind) { if (active < 0) wanted = kind; }

    void SetW5500Irq(int pin) { if (active < 0) dalhal_w5500_irq_pin = pin; }

    const char* Active() { return active == 0 ? "built-in" : active == 1 ? "W5500" : ""; }

#if DALHAL_QN_HAS_NATIVE
    // how long the cable decides: an autonegotiation takes ~1.5-3 s after the PHYs came out of reset
#ifndef DALHAL_QN_LINK_WAIT_MS
#define DALHAL_QN_LINK_WAIT_MS 4000
#endif
    static const char* why = "";
    const char* Why() { return why; }

    /** a W5500 is configured and both chips answer: the cable decides, the first one with a link (the W5500 when
        both have one); no link on either within DALHAL_QN_LINK_WAIT_MS: the W5500 (the configured one).
        Only at boot, on purpose: the cable out/in on the same port works any time, but a cable moved to the other
        port is used from the next restart. A switch while running would need Ethernet.end() + the other driver +
        Ethernet.begin() (QNEthernet and this dispatcher are not made for that, all TCP connections drop), and a
        restart to switch is not wanted (DALHAL controls things). A moved cable is a service action, restart then */
    static int8_t ByLink() {
        namespace nat = qindesign::network::dalhal_drv_t41;
        namespace w5 = qindesign::network::dalhal_drv_w5500;
        const uint32_t t0 = millis();
        do {
            if (w5::dalhal_link_up()) { why = "W5500 has the link"; return 1; }
            if (nat::dalhal_link_up()) { why = "the W5500 has no link, the built-in has"; return 0; }
            delay(50);
        } while (millis() - t0 < DALHAL_QN_LINK_WAIT_MS);
        why = "no link on either, the configured W5500";
        return 1;
    }
#else
    const char* Why() { return ""; }
#endif

    /** the choice, once (the begin path) */
    static void Resolve() {
        if (active >= 0) return;
#if DALHAL_QN_HAS_NATIVE
        namespace nat = qindesign::network::dalhal_drv_t41;
        namespace w5 = qindesign::network::dalhal_drv_w5500;
        if (wanted == Kind::W5500) {
            // the cfg wants the W5500, the built-in one is there too: the cable decides. A W5500 that does not
            // answer (wiring): the built-in one, so a wrong W5500 item does not take the board off the network
            const bool w5hw = w5::has_hardware();
            const bool nathw = nat::has_hardware();
            if (w5hw && nathw) active = ByLink();
            else if (w5hw) { active = 1; why = "only the W5500 answers"; }
            else if (nathw) { active = 0; why = "the W5500 does not answer"; }
            else active = 1;
            if (active == 1) nat::dalhal_power_down();
        }
        else if (wanted == Kind::Native) active = 0;
        else active = qindesign::network::dalhal_drv_t41::has_hardware() ? 0 : 1; // probes the PHY over MDIO
#else
        active = 1;
#endif
    }
}

using DalhalQnDriver::active;

// the checksums lwIP makes / checks itself (qnethernet_external_driver.h), as the stock settings of each driver:
// the native one does IP/UDP/TCP/ICMP in hardware (ICMPv6 not), the W5500 none
#if DALHAL_QN_HAS_NATIVE
static constexpr uint16_t kNativeChecksums = NETIF_CHECKSUM_GEN_ICMP6 | NETIF_CHECKSUM_CHECK_ICMP6
#if QNETHERNET_ENABLE_RAW_FRAME_SUPPORT
    | NETIF_CHECKSUM_GEN_IP | NETIF_CHECKSUM_GEN_UDP | NETIF_CHECKSUM_GEN_TCP | NETIF_CHECKSUM_GEN_ICMP
#endif
    ;
#endif

/** set on every poll: netif_add() sets them all on again (QNEthernet adds the netif again after a MAC change) */
static inline void SetChecksums(struct netif* netif) {
#if DALHAL_QN_HAS_NATIVE
    if (active == 0) { NETIF_SET_CHECKSUM_CTRL(netif, kNativeChecksums); return; }
#endif
    NETIF_SET_CHECKSUM_CTRL(netif, NETIF_CHECKSUM_ENABLE_ALL);
}
namespace nat = qindesign::network::dalhal_drv_t41;
namespace w5 = qindesign::network::dalhal_drv_w5500;

#if DALHAL_QN_HAS_NATIVE
// the chosen driver's function (nothing chosen yet: def)
#define DALHAL_QN_CALL(def, fn, ...) (active == 1 ? w5::fn(__VA_ARGS__) : active == 0 ? nat::fn(__VA_ARGS__) : (def))
#define DALHAL_QN_VCALL(fn, ...) do { if (active == 1) w5::fn(__VA_ARGS__); else if (active == 0) nat::fn(__VA_ARGS__); } while (0)
#else
#define DALHAL_QN_CALL(def, fn, ...) (active == 1 ? w5::fn(__VA_ARGS__) : (def))
#define DALHAL_QN_VCALL(fn, ...) do { if (active == 1) w5::fn(__VA_ARGS__); } while (0)
#endif

namespace qindesign {
namespace network {
namespace driver {

void get_capabilities(DriverCapabilities* dc) { DALHAL_QN_VCALL(get_capabilities, dc); }
bool is_unknown() { DalhalQnDriver::Resolve(); return DALHAL_QN_CALL(true, is_unknown); }
void get_system_mac(uint8_t mac[ETH_HWADDR_LEN]) { w5::get_system_mac(mac); } // the fuses, the same in both
bool get_mac(uint8_t mac[ETH_HWADDR_LEN]) { return DALHAL_QN_CALL(false, get_mac, mac); }
bool set_mac(const uint8_t mac[ETH_HWADDR_LEN]) { return DALHAL_QN_CALL(false, set_mac, mac); }
bool has_hardware() { DalhalQnDriver::Resolve(); return DALHAL_QN_CALL(false, has_hardware); }
void set_chip_select_pin(int pin) { w5::set_chip_select_pin(pin); } // only the W5500 has one
bool init() { DalhalQnDriver::Resolve(); return DALHAL_QN_CALL(false, init); }
void deinit() { DALHAL_QN_VCALL(deinit); }
struct pbuf* proc_input(struct netif* netif, int counter) {
    SetChecksums(netif); // before lwIP gets the frame
    return DALHAL_QN_CALL(nullptr, proc_input, netif, counter);
}
void poll(struct netif* netif) { SetChecksums(netif); DALHAL_QN_VCALL(poll, netif); }
void get_link_info(LinkInfo* li) { DALHAL_QN_VCALL(get_link_info, li); }
bool set_link(const LinkSettings* ls) { return DALHAL_QN_CALL(false, set_link, ls); }
err_t output(struct pbuf* p) { return DALHAL_QN_CALL(ERR_IF, output, p); }
#if QNETHERNET_ENABLE_RAW_FRAME_SUPPORT
bool output_frame(const void* frame, size_t len) { return DALHAL_QN_CALL(false, output_frame, frame, len); }
#endif
#if !QNETHERNET_ENABLE_PROMISCUOUS_MODE
bool set_incoming_mac_address_allowed(const uint8_t mac[ETH_HWADDR_LEN], bool allow) {
    return DALHAL_QN_CALL(false, set_incoming_mac_address_allowed, mac, allow);
}
#endif
void notify_manual_link_state(bool flag) { DALHAL_QN_VCALL(notify_manual_link_state, flag); }
void restart_auto_negotiation() { DALHAL_QN_VCALL(restart_auto_negotiation); }
void reset_phy() { DALHAL_QN_VCALL(reset_phy); }

}  // namespace driver
}  // namespace network
}  // namespace qindesign

#endif

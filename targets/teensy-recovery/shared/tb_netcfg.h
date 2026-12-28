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
  The network settings of DALHAL for the recovery updater (C++, used by both): which Ethernet hardware and the
  W5500 wiring, from the W5500 item of /sys/cfg.json. The updater does not read LittleFS, so DALHAL copies them at
  every boot (RecoveryUpdater::SyncSettings) into the EEPROM emulation of Teensyduino (the top of the flash, the
  same for both images), its last 16 bytes. Nothing is written when they did not change (eeprom_write_byte compares
  first). No valid record (none yet, an old DALHAL): automatic, as DALHAL without the item: the built-in Ethernet
  when its PHY answers, else a W5500 on CS 10.
  The same idea as the NVS copy of the ESP32 updater (targets/recovery).
*/

#pragma once

#include <stddef.h> // offsetof
#include <stdint.h>
#include <string.h>
#include <avr/eeprom.h> // E2END, eeprom_read_block / eeprom_write_block (Teensyduino)

#define TB_NETCFG_MAGIC   0x4746434Eu // "NCFG"
#define TB_NETCFG_VERSION 1

enum : uint8_t {
    TB_NET_AUTO = 0,  // the built-in Ethernet when its PHY answers, else a W5500 on CS 10
    TB_NET_W5500 = 1, // the W5500 below (SPI bus 0)
};

struct tb_netcfg_t {
    uint32_t magic;
    uint8_t version;
    uint8_t kind;
    int8_t cs, rst, irq;    // -1: not connected (irq: polled)
    int8_t sck, miso, mosi; // the pins of SPI bus 0 (-1: the default 13/12/11)
    uint32_t check;         // FNV-1a of the bytes before
};
static_assert(sizeof(tb_netcfg_t) == 16, "tb_netcfg_t: 16 bytes, no padding");

#define TB_NETCFG_ADDR (E2END + 1 - sizeof(tb_netcfg_t))

static inline uint32_t tb_netcfg_check(const tb_netcfg_t* c) {
    const uint8_t* p = (const uint8_t*)c;
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < offsetof(tb_netcfg_t, check); i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

/** false: no valid record (c is then automatic) */
static inline bool tb_netcfg_read(tb_netcfg_t* c) {
    eeprom_read_block(c, (const void*)TB_NETCFG_ADDR, sizeof(*c));
    if (c->magic == TB_NETCFG_MAGIC && c->version == TB_NETCFG_VERSION && c->check == tb_netcfg_check(c)) return true;
    memset(c, 0, sizeof(*c));
    c->kind = TB_NET_AUTO;
    c->cs = c->rst = c->irq = c->sck = c->miso = c->mosi = -1;
    return false;
}

/** sets magic/version/check and writes the record when it differs from the stored one */
static inline void tb_netcfg_write(tb_netcfg_t* c) {
    c->magic = TB_NETCFG_MAGIC;
    c->version = TB_NETCFG_VERSION;
    c->check = tb_netcfg_check(c);
    tb_netcfg_t old;
    if (tb_netcfg_read(&old) && memcmp(&old, c, sizeof(*c)) == 0) return;
    eeprom_write_block(c, (void*)TB_NETCFG_ADDR, sizeof(*c));
}

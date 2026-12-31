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
  The W5500 in MACRAW mode: socket 0 sends and receives whole Ethernet frames, lwIP (PicoNet) is the TCP/IP stack,
  the WIZnet TCP/IP of the chip is not used. Socket 0 gets all 16 KB RX + 16 KB TX buffer. MAC filter on (only
  frames to our MAC, broadcast and multicast: mDNS works). Polled, the INT pin is not used yet.
  SPI: variable length data mode, [address 16][control 8][data...], CS low for the whole transfer.
*/

#pragma once

#include <stdint.h>
#include <stddef.h>

typedef struct spi_inst spi_inst_t;

namespace W5500Raw {

    /** resets (rst pin when >= 0, else the soft reset), checks the chip (VERSIONR 0x04), sets the MAC and opens the
        MACRAW socket; spi must be open with its pins (Drivers::SPI_Bus), the speed is set here */
    bool Begin(spi_inst_t* spi, int cs, int rst, uint32_t hz, const uint8_t mac[6]);
    bool Started();
    /** the PHY reports a link (PHYCFGR.LNK) */
    bool LinkUp();
    /** the length of the next received frame (0: none); then ReadFrame or DropFrame */
    uint16_t NextFrameLength();
    /** reads the frame NextFrameLength() reported into buf (at most max bytes, the rest is dropped) */
    bool ReadFrame(uint8_t* buf, uint16_t max);
    /** sends one frame (at most 1514 bytes), waits until the chip has room for it (bounded) */
    bool SendFrame(const uint8_t* data, uint16_t len);
    /** starts a frame of len bytes in pieces: Begin, then Piece for all of it, then End (the pbuf chain of lwIP) */
    bool SendBegin(uint16_t len);
    void SendPiece(const uint8_t* data, uint16_t len);
    bool SendEnd();

}

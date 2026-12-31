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
  The framed mode of the serial port (docs/API.md, "Framed serial mode"): the WebSocket protocol over the serial
  port, so the GUI (through a bridge or Web Serial) gets the same channel as over the network: request ids,
  asynchronous answers, binary blocks, file transfers (fs/...), the pushed log messages.

  Started with the text command system/serial/framed[/<baud>] (answers the line
  {"framed":1,"max":<bytes>,"baud":<baud or 0>}; a UART goes to that speed after the line, USB ports ignore it),
  then every message is one frame, both ways:
      END  SLIP( type  payload  crc16_hi crc16_lo )  END          END = 0xC0, SLIP escapes 0xC0/0xDB
  crc16 = CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) over type + payload. Types:
      'T' a text message (a command to the device; an answer, cmd/done or log message from it)
      'B' a binary message (to the device: [kind][data], e.g. [1][data] of fs/put; from it: [id][data] of a block)
      'P' ping (to the device), answered with 'P' (the payload is sent back)
      'X' leave the framed mode (to the device), answered with 'X'; then text lines again
  The END in front of every frame ends what came before (e.g. a printf of the firmware between frames): the host
  sees it as a frame with a wrong CRC and can show it as plain text. Without a valid frame for
  DALHAL_SERIAL_FRAMED_IDLE_MS the device goes back to text lines by itself (the host pings, e.g. every 20 s).
  ESP-IDF: the binary path of ConsoleSerial (ports/esp-idf/Arduino: the driver of the UART console or of the
  USB-Serial/JTAG while it is on, no line ending changes). Not on ESP8266 (only minimal builds) and the PC build
  (stdin).
*/

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <System/Platform/Platform.h> // DALHAL_BACKEND_*
#include <DALHAL/API/DALHAL_CommandCallback.h>

#if (defined(DALHAL_BACKEND_ARDUINO) && !defined(ESP8266)) || defined(DALHAL_BACKEND_ESPIDF) || defined(DALHAL_BACKEND_PICOSDK)

#define DALHAL_SERIAL_FRAMED 1
#else
#define DALHAL_SERIAL_FRAMED 0
#endif

// the largest frame payload the device receives (a binary message: kind byte + an fs/put part of chunk bytes)
#define DALHAL_SERIAL_FRAMED_MAX 4200
// back to text lines after this long without a valid frame
#define DALHAL_SERIAL_FRAMED_IDLE_MS 60000

namespace DALHAL {
namespace SerialFramed {

#if DALHAL_SERIAL_FRAMED
    /** framed mode on */
    bool Active();
    /** asked by system/serial/framed: switches on after the answer of the command line is sent; baud 0 = keep */
    void RequestStart(uint32_t baud);
    /** true when RequestStart was called (taken once): the serial API switches then */
    bool TakeStartRequest();
    /** switches on (SerialAPI, after the answer line) */
    void Start();
    /** reads the arrived bytes and queues the messages (CommandExecutor::g_pending); from SerialAPI::loop */
    void Poll();
    /** a message to all clients (WebSocketAPI::Broadcast): also sent as a frame when the framed mode is on */
    void Broadcast(const char* msg, size_t len, CmdCbType type);
#else
    inline bool Active() { return false; }
    inline void RequestStart(uint32_t) {}
    inline bool TakeStartRequest() { return false; }
    inline void Start() {}
    inline void Poll() {}
    inline void Broadcast(const char*, size_t, CmdCbType) {}
#endif

}
}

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
  A typed message to all WebSocket clients, on every backend (on top of WebSocketAPI::Broadcast):
      {"type":"log","level":"info|warn|error","source":"LatchingRelay","msg":"..."}
  The web GUI shows it in the Console log with its level ("[warn] LatchingRelay: ...", colored), so device messages
  stand out from the command answers. It does not log: the caller logs (GlobalLogger) as well when it should be in
  the device log too.
*/

#pragma once

namespace DALHAL {
namespace WebSocketEvent {

    enum class Level { Info, Warn, Error };

    /** source and msg are plain RAM strings (escaped for JSON here) */
    void Broadcast(Level level, const char* source, const char* msg);

    inline void Info(const char* source, const char* msg) { Broadcast(Level::Info, source, msg); }
    inline void Warn(const char* source, const char* msg) { Broadcast(Level::Warn, source, msg); }
    inline void Error(const char* source, const char* msg) { Broadcast(Level::Error, source, msg); }
}
}

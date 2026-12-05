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

#include "DALHAL_WebSocketEvent.h"

#include <string>
#include <cstdio>
#include <DALHAL/API/WebSocket/DALHAL_WebSocketAPI_Backend.h> // WebSocketAPI::Broadcast of the current backend

namespace DALHAL {
namespace WebSocketEvent {

    /** appends s as the content of a JSON string (quotes, backslash and control characters escaped) */
    static void AppendEscaped(std::string& out, const char* s) {
        if (s == nullptr) return;
        for (; *s; ++s) {
            const unsigned char c = (unsigned char)*s;
            if (c == '"') { out += '\\'; out += '"'; }
            else if (c == '\\') { out += '\\'; out += '\\'; }
            else if (c == '\n') { out += '\\'; out += 'n'; }
            else if (c == '\r') { out += '\\'; out += 'r'; }
            else if (c == '\t') { out += '\\'; out += 't'; }
            else if (c < 0x20) { char u[8]; snprintf(u, sizeof(u), "\\u%04x", (unsigned)c); out += u; }
            else out += (char)c;
        }
    }

    void Broadcast(Level level, const char* source, const char* msg) {
        const char* lvl = (level == Level::Error) ? "error" : (level == Level::Warn) ? "warn" : "info";
        std::string json;
        json.reserve(48 + (source ? 24 : 0) + (msg ? 96 : 0));
        json += "{\"type\":\"log\",\"level\":\"";
        json += lvl;
        json += "\",\"source\":\"";
        AppendEscaped(json, source);
        json += "\",\"msg\":\"";
        AppendEscaped(json, msg);
        json += "\"}";
        WebSocketAPI::Broadcast(json.c_str());
    }
}
}

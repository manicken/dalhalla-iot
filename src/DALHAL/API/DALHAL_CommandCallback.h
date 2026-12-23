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

#pragma once

#include <functional>

namespace DALHAL {

    struct ZeroCopyString; // forward declaration

    enum class CmdCbType {
        Control, // a JSON object (or plain text) as one text frame
        Data     // a piece of a chunked answer, only sent by BlockStreamer: response.start[-1] is a spare byte that
                 // may be overwritten (the request id prefix of the WebSocket API, DALHAL_CommandExecutor.cpp)
    };

    using CommandCallback = std::function<bool(const ZeroCopyString& response, CmdCbType type)>;

    struct CommandCallbackByValue {
        CommandCallback cb;
    };

}
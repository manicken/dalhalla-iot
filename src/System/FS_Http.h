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
  The filesystems over HTTP, Arduino backend (ESPAsyncWebServer). The same routes and answers
  as the ESP-IDF version (ports/esp-idf/FS_Http), used by the Files tab of the frontend:
  one route, the operation is ?op= (any method), or from the method when op is missing:
    /fs?op=mounts                       [{"fs":"littlefs","total":..,"used":..}, ...]
    /fs?op=list&fs=&path=/dir           folder content as JSON (FS_Json::List)
    /fs?op=get&fs=&path=/dir/name       download (also GET without op; a folder gives its listing)
    /fs?op=put&fs=&path=/dir/name       upload, PUT or POST only (also without op), the body is the file content
    /fs?op=delete&fs=&path=/dir/name    delete a file or an empty folder (also DELETE without op)
    /fs?op=delete&path=/dir&recursive=1&confirm=A1B2C3   a folder with its content, POST/DELETE only,
                                        confirm = the last 6 hex digits of the MAC (as op=format)
    /fs?op=mkdir&fs=&path=/dir          create a folder
    /fs?op=rename&fs=&from=..&to=..     rename/move within one filesystem
  Everything but the upload works from the address bar of a browser, e.g. to rename a broken /api/ override.
  One handler instead of seven: less RAM (Arduino), fewer of the max_uri_handlers slots (ESP-IDF).
  fs= selects the filesystem ("littlefs" when missing, "sd" when an SD card is mounted), see FS_Json::Get.
  HTTP and not WebSocket commands on purpose: the frontend gets a direct answer for every call.
  An upload is written to <path>.tmp first and replaces the file only when it is complete.
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_BACKEND_ARDUINO)

#include <ESPAsyncWebServer.h>

/** the answer to an unknown op */
#define FS_HTTP_USAGE "usage: /fs?op=mounts|list|get|put|delete|mkdir|rename&fs=littlefs&path=/... (rename: &from=/..&to=/..)"

namespace FS_Http {
    /** adds the /fs route */
    void setup(AsyncWebServer& server);
}

#endif

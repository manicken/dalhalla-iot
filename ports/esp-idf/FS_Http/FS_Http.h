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
  The filesystems over HTTP, ESP-IDF backend (on the HttpServer, port 80). The same routes and answers
  as the Arduino version (src/System/FS_Http), used by the Files tab of the frontend:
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
    /fs?op=raw                          the whole LittleFS partition as on flash (mounted or not), a download
                                        named littlefs_<last 6 hex digits of the MAC>.bin (ESP-IDF only)
    /fs?op=format&confirm=A1B2C3        format LittleFS, POST only, confirm = the last 6 hex digits of the MAC
                                        ("mac" in system/info); never done automatically (ESP-IDF only)
  Everything but the upload and the format works from the address bar of a browser, e.g. to rename a broken
  /api/ override.
  One handler instead of seven: less RAM (Arduino), fewer of the max_uri_handlers slots (ESP-IDF).
  fs= selects the filesystem ("littlefs" when missing), see FS_Json::Get.
  An upload is written to <path>.tmp first and replaces the file only when it is complete,
  so a broken upload never leaves a half written cfg.json.
  The frontend and the extensions use the fs/... WebSocket commands (DALHAL_FsCommands.h), this route is for tools
  (tools/dalhal_flash.py: one PUT) and for manual fixes from the address bar. It can be turned off without DALHAL
  losing anything: built without it with -DDALHAL_FS_HTTP=0, or off at runtime with "fs_http": false in the Network
  item of /sys/cfg.json (403; failsafe mode does not read /sys/cfg.json, there it stays on).
  Off: op=raw and op=format of the System Info tab are gone too (they exist only here).
*/

#pragma once

/** the answer to an unknown op */
#define FS_HTTP_USAGE "usage: /fs?op=mounts|list|get|put|delete|mkdir|rename&fs=littlefs&path=/... (rename: &from=/..&to=/..)" \
                      ", /fs?op=raw, POST /fs?op=format&confirm=<last 6 hex digits of the MAC>"

/** 0: the route is not built in (FS_Http::setup does nothing) */
#ifndef DALHAL_FS_HTTP
#define DALHAL_FS_HTTP 1
#endif

namespace FS_Http {
#if DALHAL_FS_HTTP
    /** adds the /fs route, call after HttpServer::Start() */
    void setup();
#else
    inline void setup() {}
#endif
}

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
  The filesystems as commands (fs/...), the way the frontend and the extensions reach the files: over the WebSocket
  they already have, and later over the serial port (one channel for everything). The HTTP routes /fs?op=...
  (FS_Http) stay for tools (one PUT from a script) and can be turned off without DALHAL losing anything.

  The parameters are the query of the HTTP route, %XX encoded: fs/<op>/<query>
    fs/mounts                               [{"fs":"littlefs","total":..,"used":..}, ...]
    fs/list/fs=littlefs&path=%2Fhal         the folder as JSON (FS_Json::List)
    fs/get/fs=&path=&offset=0&len=8192      a part of a file (binary block, tag "fs"); shorter than len: the end
    fs/put/fs=&path=&size=N[&chunk=M]       starts an upload to <path>.tmp, the data follows as binary messages
                                            [FS_BIN_PUT][data] (at most "chunk" bytes each), every one answered;
                                            the answer to the last one renames <path>.tmp to <path>
    fs/delete/fs=&path=[&recursive=1&confirm=A1B2C3]   a file or an empty folder; a folder with its content only
                                            with the last 6 hex digits of the MAC (as the HTTP route)
    fs/mkdir/fs=&path=                      a folder
    fs/rename/fs=&from=&to=                 rename/move within one filesystem
    fs/format/confirm=A1B2C3                formats LittleFS (the last 6 hex digits of the MAC), mounted again after it
    fs/rawinfo                              {"status":200,"size":N,"name":"littlefs_a1b2c3.bin"}: the raw image
    fs/raw/offset=0&len=8192                a part of the LittleFS partition as it is on flash (binary block), the
                                            backup before a format; ESP32 and Teensy 4, 501 elsewhere
  Every answer but the data of fs/get, fs/raw, fs/rawinfo, fs/list and fs/mounts is {"status":200,"info":".."} or
  {"status":4xx/5xx,"error":".."}, the status of the HTTP route. One upload at a time, a new fs/put drops the old.
  Parts instead of a whole file in one command: a command never blocks the loop long (also on a slow serial link),
  and the RAM is one part.
*/

#pragma once

#include <DALHAL/API/DALHAL_CommandExecutor.h>
#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>

/** the first byte of a binary message to the device: what it is (the rest is the data) */
#define FS_BIN_PUT 1
/** the largest part of fs/get and of an upload message */
#define FS_CMD_CHUNK 8192

namespace DALHAL {
    namespace FsCommands {
        HALOperationResult Exec_Mounts(ZeroCopyString& zcStr, CommandCallback cb);
        HALOperationResult Exec_List(ZeroCopyString& zcStr, CommandCallback cb);
        HALOperationResult Exec_Get(ZeroCopyString& zcStr, CommandCallback cb);
        HALOperationResult Exec_Put(ZeroCopyString& zcStr, CommandCallback cb);
        HALOperationResult Exec_Delete(ZeroCopyString& zcStr, CommandCallback cb);
        HALOperationResult Exec_Mkdir(ZeroCopyString& zcStr, CommandCallback cb);
        HALOperationResult Exec_Rename(ZeroCopyString& zcStr, CommandCallback cb);
        HALOperationResult Exec_Format(ZeroCopyString& zcStr, CommandCallback cb);
        HALOperationResult Exec_RawInfo(ZeroCopyString& zcStr, CommandCallback cb);
        HALOperationResult Exec_Raw(ZeroCopyString& zcStr, CommandCallback cb);
        /** a binary message from a client (CommandExecutor::ProcessPending): data[0] says what it is */
        void OnBinary(const uint8_t* data, size_t len, CommandCallback cb);
    }
}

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

/*
  Teensy 4: the filesystems the way DALHAL uses them (as arduino-esp32): open(path, "r"/"w"/"a"), exists(),
  mkdir() ... on a filesystem of Teensyduino (its FS class: the LittleFS library, the SD library).
  - DalhalFS: one mounted FS of Teensyduino (FS_Json::FsType on Teensy); the SD card (DALHAL/Drivers/SD) is one
  - DalhalLittleFS: the global object LittleFS, LittleFS_Program on a part of the program flash
    (DALHAL_TEENSY_FS_BYTES at the top of it)
  The library has a class called LittleFS: the object below hides that name (C++ allows a variable and a class
  with the same name in one scope); `class LittleFS` or LittleFS_Program still reach the library.
*/

#include_next <LittleFS.h>   // the LittleFS library of Teensyduino (File, FS, LittleFS_Program ...)

#ifndef DALHAL_TEENSY_FS_BYTES
#define DALHAL_TEENSY_FS_BYTES (2u * 1024u * 1024u)   // of the 8 MB flash of the 4.1 (the rest: firmware + OTA)
#endif

class DalhalFS {
public:
    explicit DalhalFS(FS* base = nullptr) : base_(base) {}
    /** the mounted filesystem of Teensyduino, nullptr: not mounted (every call fails) */
    void attach(FS* base) { base_ = base; }
    bool mounted() const { return base_ != nullptr; }

    bool exists(const char* path);
    bool mkdir(const char* path);
    bool rmdir(const char* path);
    bool remove(const char* path);
    bool rename(const char* from, const char* to);
    /** mode as arduino-esp32: "r" read, "w" a new empty file, "a" append; "w"/"a" make the missing parent folders */
    File open(const char* path, const char* mode = "r");
    File open(const String& path, const char* mode = "r") { return open(path.c_str(), mode); }
    bool exists(const String& path) { return exists(path.c_str()); }
    bool mkdir(const String& path) { return mkdir(path.c_str()); }
    bool rmdir(const String& path) { return rmdir(path.c_str()); }
    bool remove(const String& path) { return remove(path.c_str()); }
    bool rename(const String& from, const String& to) { return rename(from.c_str(), to.c_str()); }
    uint64_t totalBytes();
    uint64_t usedBytes();
    /** the library object (FS), for code that wants the Teensy API (nullptr when not mounted) */
    FS* fs() { return base_; }

protected:
    FS* base_;
};

class DalhalLittleFS : public DalhalFS {
public:
    /** mounts (the library formats an empty area itself); the arguments of arduino-esp32 are accepted, not used */
    bool begin(bool formatOnFail = false, const char* basePath = nullptr, uint8_t maxOpenFiles = 10, const char* label = nullptr);
    bool format();
};

extern DalhalLittleFS LittleFS;

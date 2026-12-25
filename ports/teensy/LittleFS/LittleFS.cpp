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

#include <LittleFS.h>   // ports/teensy/LittleFS/LittleFS.h
#include <string.h>

static LittleFS_Program flashFs;
static bool mounted = false;

DalhalLittleFS LittleFS;

bool DalhalLittleFS::begin(bool, const char*, uint8_t, const char*) {
    if (!mounted) mounted = flashFs.begin(DALHAL_TEENSY_FS_BYTES);
    return mounted;
}

bool DalhalLittleFS::format() {
    if (!mounted && !begin()) return false;
    return flashFs.quickFormat();
}

bool DalhalLittleFS::exists(const char* path) { return mounted && flashFs.exists(path); }
bool DalhalLittleFS::mkdir(const char* path) { return mounted && flashFs.mkdir(path); }
bool DalhalLittleFS::rmdir(const char* path) { return mounted && flashFs.rmdir(path); }
bool DalhalLittleFS::remove(const char* path) { return mounted && flashFs.remove(path); }
bool DalhalLittleFS::rename(const char* from, const char* to) { return mounted && flashFs.rename(from, to); }

/** creates the missing parent folders of path, as arduino-esp32 LittleFS does when a file is opened for writing
    (e.g. /hal/cfg.json on an empty filesystem) */
static void makeParents(const char* path) {
    char dir[128];
    const size_t len = strlen(path);
    if (len >= sizeof(dir)) return;
    memcpy(dir, path, len + 1);
    for (char* p = dir + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        if (!flashFs.exists(dir)) flashFs.mkdir(dir);
        *p = '/';
    }
}

File DalhalLittleFS::open(const char* path, const char* mode) {
    if (!mounted || path == nullptr) return File();
    if (mode == nullptr || mode[0] == 'r') return flashFs.open(path, FILE_READ);
    makeParents(path);
    if (mode[0] == 'w') {
        // FILE_WRITE appends and FILE_WRITE_BEGIN does not truncate: "w" is a new empty file
        if (flashFs.exists(path)) flashFs.remove(path);
        return flashFs.open(path, FILE_WRITE);
    }
    return flashFs.open(path, FILE_WRITE); // "a"
}

uint64_t DalhalLittleFS::totalBytes() { return mounted ? flashFs.totalSize() : 0; }
uint64_t DalhalLittleFS::usedBytes() { return mounted ? flashFs.usedSize() : 0; }
FS& DalhalLittleFS::fs() { return flashFs; }

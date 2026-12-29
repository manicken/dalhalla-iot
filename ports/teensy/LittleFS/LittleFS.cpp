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

// ---- DalhalFS ----

bool DalhalFS::exists(const char* path) { return base_ && base_->exists(path); }
bool DalhalFS::mkdir(const char* path) { return base_ && base_->mkdir(path); }
bool DalhalFS::rmdir(const char* path) { return base_ && base_->rmdir(path); }
bool DalhalFS::remove(const char* path) { return base_ && base_->remove(path); }
bool DalhalFS::rename(const char* from, const char* to) { return base_ && base_->rename(from, to); }

/** creates the missing parent folders of path, as arduino-esp32 LittleFS does when a file is opened for writing
    (e.g. /hal/cfg.json on an empty filesystem) */
static void makeParents(FS& fs, const char* path) {
    char dir[128];
    const size_t len = strlen(path);
    if (len >= sizeof(dir)) return;
    memcpy(dir, path, len + 1);
    for (char* p = dir + 1; *p; p++) {
        if (*p != '/') continue;
        *p = '\0';
        if (!fs.exists(dir)) fs.mkdir(dir);
        *p = '/';
    }
}

File DalhalFS::open(const char* path, const char* mode) {
    if (base_ == nullptr || path == nullptr) return File();
    if (mode == nullptr || mode[0] == 'r') return base_->open(path, FILE_READ);
    makeParents(*base_, path);
    if (mode[0] == 'w') {
        // FILE_WRITE appends and FILE_WRITE_BEGIN does not truncate: "w" is a new empty file
        if (base_->exists(path)) base_->remove(path);
        return base_->open(path, FILE_WRITE);
    }
    return base_->open(path, FILE_WRITE); // "a"
}

uint64_t DalhalFS::totalBytes() { return base_ ? base_->totalSize() : 0; }
uint64_t DalhalFS::usedBytes() { return base_ ? base_->usedSize() : 0; }

// ---- DalhalLittleFS ----

static LittleFS_Program flashFs;

DalhalLittleFS LittleFS;

bool DalhalLittleFS::begin(bool, const char*, uint8_t, const char*) {
    if (base_ == nullptr && flashFs.begin(DALHAL_TEENSY_FS_BYTES)) attach(&flashFs);
    return base_ != nullptr;
}

bool DalhalLittleFS::format() {
    if (base_ == nullptr) begin();              // sets up the flash area also when its mount fails
    if (!flashFs.quickFormat()) return false;   // formats and mounts
    attach(&flashFs);
    return true;
}

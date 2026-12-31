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
  The part of the Arduino FS API (LittleFS, File) that DALHAL uses, on the pico-sdk backend: littlefs
  (ports/pico-sdk/littlefs, the same version and disk format as the ESP-IDF build) straight on the flash, at
  DALHAL_PICO_FS_OFFSET (PicoFlashLayout.h). Paths as on the Arduino cores ("/hal/cfg.json").
  open(path, "w"/"a") makes the missing parent folders (as the Teensy port).
*/

#pragma once

#include <Stream.h>
#include <cstdint>
#include <string>
#include "lfs.h"

class PicoFS;

class File : public Stream {
public:
    File() = default;
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    File(File&& other) noexcept { *this = std::move(other); }
    File& operator=(File&& other) noexcept;
    ~File() override { close(); }

    explicit operator bool() const { return file != nullptr || dir != nullptr; }

    size_t size() const;
    size_t position() const;
    bool seek(size_t pos);
    void close();

    int available() override;
    int read() override;
    int peek() override;
    size_t readBytes(char* buffer, size_t length);
    size_t read(uint8_t* buffer, size_t length) { return readBytes(reinterpret_cast<char*>(buffer), length); }
    size_t write(uint8_t b) override;
    size_t write(const uint8_t* buffer, size_t size) override;
    using Print::write;
    void flush() override;

    bool isDirectory() const { return dir != nullptr; }
    /** name without the folder, as arduino-esp32 */
    const char* name() const;
    /** full path ("/hal/cfg.json") */
    const char* path() const { return relPath.c_str(); }
    /** next entry when this is an opened directory, an invalid File when there are no more */
    File openNextFile();

private:
    friend class PicoFS;
    lfs_file_t* file = nullptr;
    lfs_dir_t* dir = nullptr;
    std::string relPath;
    PicoFS* owner = nullptr;
};

class PicoFS {
public:
    /** mounts; formatOnFail: an empty or broken area is formatted (the other arguments as arduino-esp32, not used) */
    bool begin(bool formatOnFail = false, const char* basePath = nullptr, uint8_t maxOpenFiles = 10, const char* label = nullptr);
    void end();
    /** formats (a mounted filesystem is mounted again afterwards; open files are gone) */
    bool format();
    bool isMounted() const { return mounted; }

    File open(const char* path, const char* mode = "r");
    File open(const std::string& path, const char* mode = "r") { return open(path.c_str(), mode); }
    bool exists(const char* path);
    bool mkdir(const char* path);
    bool rmdir(const char* path);
    bool remove(const char* path);
    bool rename(const char* from, const char* to);
    // the same with std::string / String paths (FS_Http, the web server)
    bool exists(const std::string& path) { return exists(path.c_str()); }
    bool mkdir(const std::string& path) { return mkdir(path.c_str()); }
    bool rmdir(const std::string& path) { return rmdir(path.c_str()); }
    bool remove(const std::string& path) { return remove(path.c_str()); }
    bool rename(const std::string& from, const std::string& to) { return rename(from.c_str(), to.c_str()); }
    File open(const String& path, const char* mode = "r") { return open(path.c_str(), mode); }
    bool exists(const String& path) { return exists(path.c_str()); }
    bool mkdir(const String& path) { return mkdir(path.c_str()); }
    bool rmdir(const String& path) { return rmdir(path.c_str()); }
    bool remove(const String& path) { return remove(path.c_str()); }
    bool rename(const String& from, const String& to) { return rename(from.c_str(), to.c_str()); }


    uint64_t totalBytes();
    uint64_t usedBytes();

    /** the raw area (fs/raw backups): its size and a read of it */
    static uint32_t RawSize();
    static bool RawRead(uint32_t off, uint8_t* buf, uint32_t n);

private:
    friend class File;
    bool mkdirs(const std::string& folder);
    lfs_t lfs = {};
    bool mounted = false;
};

extern PicoFS LittleFS;

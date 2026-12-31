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

#include "LittleFS.h"
#include <PicoFlashLayout.h>

#include <cstring>
#include <cstdlib>
#include <hardware/flash.h>
#include <hardware/regs/addressmap.h> // XIP_BASE
#include <pico/flash.h>               // flash_safe_execute (interrupts off, the other core held while it runs)

PicoFS LittleFS;

// ---------------- the block device: the flash at DALHAL_PICO_FS_OFFSET ----------------

static constexpr uint32_t FS_BLOCK = FLASH_SECTOR_SIZE;  // 4096, the erase unit
static constexpr uint32_t FS_PROG = FLASH_PAGE_SIZE;     // 256, the program unit

struct FlashOp { uint32_t off; const uint8_t* data; uint32_t size; bool erase; };

static void flashOpRun(void* p) {
    const FlashOp* op = static_cast<const FlashOp*>(p);
    if (op->erase) flash_range_erase(op->off, op->size);
    else flash_range_program(op->off, op->data, op->size);
}

static int bdRead(const struct lfs_config* c, lfs_block_t block, lfs_off_t off, void* buffer, lfs_size_t size) {
    (void)c;
    memcpy(buffer, (const void*)(XIP_BASE + DALHAL_PICO_FS_OFFSET + block * FS_BLOCK + off), size);
    return LFS_ERR_OK;
}

static int bdProg(const struct lfs_config* c, lfs_block_t block, lfs_off_t off, const void* buffer, lfs_size_t size) {
    (void)c;
    FlashOp op{DALHAL_PICO_FS_OFFSET + block * FS_BLOCK + off, static_cast<const uint8_t*>(buffer), size, false};
    return flash_safe_execute(flashOpRun, &op, UINT32_MAX) == PICO_OK ? LFS_ERR_OK : LFS_ERR_IO;
}

static int bdErase(const struct lfs_config* c, lfs_block_t block) {
    (void)c;
    FlashOp op{DALHAL_PICO_FS_OFFSET + block * FS_BLOCK, nullptr, FS_BLOCK, true};
    return flash_safe_execute(flashOpRun, &op, UINT32_MAX) == PICO_OK ? LFS_ERR_OK : LFS_ERR_IO;
}

static int bdSync(const struct lfs_config* c) {
    (void)c;
    return LFS_ERR_OK;
}

static const struct lfs_config fsConfig = [] {
    struct lfs_config c = {};
    c.read = bdRead;
    c.prog = bdProg;
    c.erase = bdErase;
    c.sync = bdSync;
    c.read_size = 1;
    c.prog_size = FS_PROG;
    c.block_size = FS_BLOCK;
    c.block_count = DALHAL_PICO_FS_BYTES / FS_BLOCK;
    c.block_cycles = 500;
    c.cache_size = FS_PROG;
    c.lookahead_size = 32;
    return c;
}();

uint32_t PicoFS::RawSize() { return DALHAL_PICO_FS_BYTES; }

bool PicoFS::RawRead(uint32_t off, uint8_t* buf, uint32_t n) {
    if (off > DALHAL_PICO_FS_BYTES || n > DALHAL_PICO_FS_BYTES - off) return false;
    memcpy(buf, (const void*)(XIP_BASE + DALHAL_PICO_FS_OFFSET + off), n);
    return true;
}

// ---------------- the filesystem ----------------

bool PicoFS::begin(bool formatOnFail, const char*, uint8_t, const char*) {
    if (mounted) return true;
    int err = lfs_mount(&lfs, &fsConfig);
    if (err != LFS_ERR_OK && formatOnFail) {
        if (lfs_format(&lfs, &fsConfig) != LFS_ERR_OK) return false;
        err = lfs_mount(&lfs, &fsConfig);
    }
    mounted = (err == LFS_ERR_OK);
    return mounted;
}

void PicoFS::end() {
    if (!mounted) return;
    lfs_unmount(&lfs);
    mounted = false;
}

bool PicoFS::format() {
    const bool wasMounted = mounted;
    end();
    if (lfs_format(&lfs, &fsConfig) != LFS_ERR_OK) return false;
    return wasMounted ? begin(false) : true;
}

uint64_t PicoFS::totalBytes() {
    return (uint64_t)fsConfig.block_count * fsConfig.block_size;
}

uint64_t PicoFS::usedBytes() {
    if (!mounted) return 0;
    const lfs_ssize_t blocks = lfs_fs_size(&lfs);
    return blocks < 0 ? 0 : (uint64_t)blocks * fsConfig.block_size;
}

bool PicoFS::exists(const char* path) {
    if (!mounted || path == nullptr) return false;
    struct lfs_info info;
    return lfs_stat(&lfs, path, &info) == LFS_ERR_OK;
}

bool PicoFS::mkdir(const char* path) {
    if (!mounted || path == nullptr) return false;
    const int err = lfs_mkdir(&lfs, path);
    return err == LFS_ERR_OK || err == LFS_ERR_EXIST;
}

bool PicoFS::mkdirs(const std::string& folder) {
    // every level of "/a/b/c": /a, /a/b, /a/b/c
    for (size_t i = 1; i <= folder.size(); i++) {
        if (i == folder.size() || folder[i] == '/') {
            const std::string part = folder.substr(0, i);
            if (part.empty() || part == "/") continue;
            if (!mkdir(part.c_str())) return false;
        }
    }
    return true;
}

bool PicoFS::rmdir(const char* path) {
    if (!mounted || path == nullptr) return false;
    struct lfs_info info;
    if (lfs_stat(&lfs, path, &info) != LFS_ERR_OK || info.type != LFS_TYPE_DIR) return false;
    return lfs_remove(&lfs, path) == LFS_ERR_OK; // only an empty folder
}

bool PicoFS::remove(const char* path) {
    if (!mounted || path == nullptr) return false;
    return lfs_remove(&lfs, path) == LFS_ERR_OK;
}

bool PicoFS::rename(const char* from, const char* to) {
    if (!mounted || from == nullptr || to == nullptr) return false;
    return lfs_rename(&lfs, from, to) == LFS_ERR_OK;
}

File PicoFS::open(const char* path, const char* mode) {
    File f;
    if (!mounted || path == nullptr || mode == nullptr) return f;
    std::string p = path;
    if (p.empty() || p[0] != '/') p = "/" + p;
    while (p.size() > 1 && p.back() == '/') p.pop_back();

    const bool plus = strchr(mode, '+') != nullptr;
    int flags;
    switch (mode[0]) {
        case 'w': flags = (plus ? LFS_O_RDWR : LFS_O_WRONLY) | LFS_O_CREAT | LFS_O_TRUNC; break;
        case 'a': flags = (plus ? LFS_O_RDWR : LFS_O_WRONLY) | LFS_O_CREAT | LFS_O_APPEND; break;
        case 'r':
        default:  flags = plus ? LFS_O_RDWR : LFS_O_RDONLY; break;
    }

    struct lfs_info info;
    const bool there = lfs_stat(&lfs, p.c_str(), &info) == LFS_ERR_OK;
    if (there && info.type == LFS_TYPE_DIR) {
        if (flags != LFS_O_RDONLY) return f; // a folder can only be listed
        lfs_dir_t* d = static_cast<lfs_dir_t*>(malloc(sizeof(lfs_dir_t)));
        if (d == nullptr) return f;
        if (lfs_dir_open(&lfs, d, p.c_str()) != LFS_ERR_OK) { free(d); return f; }
        f.dir = d;
    } else {
        if (!there && (flags & LFS_O_CREAT)) {
            const size_t slash = p.rfind('/');
            if (slash != std::string::npos && slash > 0 && !mkdirs(p.substr(0, slash))) return f;
        }
        lfs_file_t* lf = static_cast<lfs_file_t*>(malloc(sizeof(lfs_file_t)));
        if (lf == nullptr) return f;
        if (lfs_file_open(&lfs, lf, p.c_str(), flags) != LFS_ERR_OK) { free(lf); return f; }
        f.file = lf;
    }
    f.relPath = p;
    f.owner = this;
    return f;
}

// ---------------- File ----------------

File& File::operator=(File&& other) noexcept {
    if (this != &other) {
        close();
        file = other.file; dir = other.dir; relPath = std::move(other.relPath); owner = other.owner;
        other.file = nullptr; other.dir = nullptr; other.owner = nullptr;
    }
    return *this;
}

void File::close() {
    if (owner != nullptr && owner->mounted) {
        if (file != nullptr) lfs_file_close(&owner->lfs, file);
        if (dir != nullptr) lfs_dir_close(&owner->lfs, dir);
    }
    free(file);
    free(dir);
    file = nullptr;
    dir = nullptr;
    owner = nullptr;
}

size_t File::size() const {
    if (file == nullptr) return 0;
    const lfs_soff_t s = lfs_file_size(&owner->lfs, file);
    return s < 0 ? 0 : (size_t)s;
}

size_t File::position() const {
    if (file == nullptr) return 0;
    const lfs_soff_t s = lfs_file_tell(&owner->lfs, file);
    return s < 0 ? 0 : (size_t)s;
}

bool File::seek(size_t pos) {
    if (file == nullptr) return false;
    return lfs_file_seek(&owner->lfs, file, (lfs_soff_t)pos, LFS_SEEK_SET) >= 0;
}

int File::available() {
    if (file == nullptr) return 0;
    const size_t s = size(), p = position();
    return p < s ? (int)(s - p) : 0;
}

int File::read() {
    uint8_t b;
    return readBytes(reinterpret_cast<char*>(&b), 1) == 1 ? b : -1;
}

int File::peek() {
    if (file == nullptr) return -1;
    const size_t p = position();
    const int c = read();
    if (c >= 0) seek(p);
    return c;
}

size_t File::readBytes(char* buffer, size_t length) {
    if (file == nullptr) return 0;
    const lfs_ssize_t n = lfs_file_read(&owner->lfs, file, buffer, length);
    return n < 0 ? 0 : (size_t)n;
}

size_t File::write(uint8_t b) {
    return write(&b, 1);
}

size_t File::write(const uint8_t* buffer, size_t size) {
    if (file == nullptr) return 0;
    const lfs_ssize_t n = lfs_file_write(&owner->lfs, file, buffer, size);
    return n < 0 ? 0 : (size_t)n;
}

void File::flush() {
    if (file != nullptr) lfs_file_sync(&owner->lfs, file);
}

const char* File::name() const {
    const size_t slash = relPath.rfind('/');
    return slash == std::string::npos ? relPath.c_str() : relPath.c_str() + slash + 1;
}

File File::openNextFile() {
    File f;
    if (dir == nullptr || owner == nullptr) return f;
    struct lfs_info info;
    while (lfs_dir_read(&owner->lfs, dir, &info) > 0) {
        if (strcmp(info.name, ".") == 0 || strcmp(info.name, "..") == 0) continue;
        const std::string child = (relPath == "/" ? std::string("/") : relPath + "/") + info.name;
        return owner->open(child.c_str(), "r");
    }
    return f;
}

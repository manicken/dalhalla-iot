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

#include "DALHAL_FsCommands.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>

#include <System/Platform/Platform.h>
#include <DALHAL/API/DALHAL_BlockStreamer.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/Core/Types/DALHAL_OperationResult.h>

#if defined(DALHAL_PLATFORM_PC)
#include <filesystem>
#include <fstream>
#else
#include <Support/FS_Json.h>
#include <LittleFS.h>        // the LittleFS object: format (FS_Json.h has only FS.h on the Arduino backend)
#endif
#if defined(DALHAL_PLATFORM_ESP32)
#include <esp_partition.h>   // the raw image of the LittleFS partition
#endif

namespace DALHAL {
    namespace FsCommands {

        // ---------------- the filesystem primitives (FS_Json on the devices, the current directory on PC) ----------------

#if defined(DALHAL_PLATFORM_PC)
        namespace stdfs = std::filesystem;
        using FsH = const char*; // only "littlefs": the simulated LittleFS is the current directory (as /hal/cfg.json)
        static const char PC_FS[] = "littlefs";

        static FsH GetFs(const std::string& name) { return (name.empty() || name == PC_FS) ? PC_FS : nullptr; }
        static stdfs::path P(const std::string& p) { return stdfs::current_path() / stdfs::path(p.size() > 1 ? p.substr(1) : ""); }
        static bool ValidPath(const std::string& p) { return !p.empty() && p[0] == '/' && p.find("..") == std::string::npos && p.size() < 256; }
        /** 0 nothing there, 1 a file, 2 a folder */
        static int Kind(FsH, const std::string& p) {
            std::error_code ec;
            const stdfs::path x = P(p);
            if (!stdfs::exists(x, ec)) return 0;
            return stdfs::is_directory(x, ec) ? 2 : 1;
        }
        static void Mounts(std::string& out) { out = "[{\"fs\":\"littlefs\",\"total\":4194304,\"used\":0}]"; } // sizes made up
        static bool List(FsH, const std::string& p, std::string& out) {
            std::error_code ec;
            const stdfs::path dir = P(p);
            if (!stdfs::is_directory(dir, ec)) return false;
            out = "[";
            for (const auto& e : stdfs::directory_iterator(dir, ec)) {
                if (out.size() > 1) out += ",";
                const bool isDir = e.is_directory(ec);
                out += "{\"name\":\"" + e.path().filename().string() + "\",\"dir\":" + (isDir ? "true" : "false");
                out += ",\"size\":" + std::to_string(isDir ? 0ull : (unsigned long long)e.file_size(ec)) + "}";
            }
            out += "]";
            return true;
        }
        /** writes at most len bytes from offset into sbs, false when it is not a readable file */
        static bool ReadAt(FsH, const std::string& p, uint32_t offset, uint32_t len, StringBuilderStreamer& sbs) {
            std::ifstream in(P(p), std::ios::binary);
            if (!in) return false;
            in.seekg(offset);
            char buf[512];
            while (len > 0 && in) {
                in.read(buf, len < sizeof(buf) ? len : sizeof(buf));
                const std::streamsize n = in.gcount();
                if (n <= 0) break;
                sbs.write(buf, (size_t)n);
                len -= (uint32_t)n;
            }
            return true;
        }
        static std::ofstream putFile;
        static bool WOpen(FsH, const std::string& p) { putFile.open(P(p), std::ios::binary | std::ios::trunc); return (bool)putFile; }
        static bool WWrite(const uint8_t* d, size_t n) { putFile.write((const char*)d, (std::streamsize)n); return (bool)putFile; }
        static void WClose() { if (putFile.is_open()) putFile.close(); }
        static bool Exists(FsH, const std::string& p) { std::error_code ec; return stdfs::exists(P(p), ec); }
        static bool Remove(FsH, const std::string& p) { std::error_code ec; return stdfs::remove(P(p), ec); }
        static bool Rmdir(FsH, const std::string& p) { std::error_code ec; return stdfs::remove(P(p), ec); }
        static bool Mkdir(FsH, const std::string& p) { std::error_code ec; return stdfs::create_directory(P(p), ec); }
        static bool Rename(FsH, const std::string& a, const std::string& b) { std::error_code ec; stdfs::rename(P(a), P(b), ec); return !ec; }
        static bool RemoveRec(FsH, const std::string& p, uint32_t& count) {
            std::error_code ec;
            const auto n = stdfs::remove_all(P(p), ec);
            count = (uint32_t)n;
            return !ec;
        }
        static bool ConfirmOk(const std::string& c) { return !c.empty(); } // no MAC in the simulation
#else
        using FS_Json::FsType;
        using FsH = FsType*;
        using FileT = decltype(std::declval<FsType&>().open("", "r"));

        static FsH GetFs(const std::string& name) { return FS_Json::Get(name.empty() ? nullptr : name.c_str()); }
        static bool ValidPath(const std::string& p) { return FS_Json::IsValidPath(p.c_str()); }
        static int Kind(FsH fs, const std::string& p) {
            FileT f = fs->open(p.c_str(), "r");
            if (!f) return 0;
            const int k = f.isDirectory() ? 2 : 1;
            f.close();
            return k;
        }
        static void Mounts(std::string& out) { FS_Json::Mounts(out); }
        static bool List(FsH fs, const std::string& p, std::string& out) { return FS_Json::List(*fs, p.c_str(), out); }
        static bool ReadAt(FsH fs, const std::string& p, uint32_t offset, uint32_t len, StringBuilderStreamer& sbs) {
            FileT f = fs->open(p.c_str(), "r");
            if (!f || f.isDirectory()) { if (f) f.close(); return false; }
            if (offset >= (uint32_t)f.size()) { f.close(); return true; } // past the end: nothing
            f.seek(offset);
            uint8_t buf[512];
            while (len > 0) {
                const size_t n = f.read(buf, len < sizeof(buf) ? len : sizeof(buf));
                if (n == 0 || n > sizeof(buf)) break; // n > size: an error (-1) of some cores
                sbs.write((const char*)buf, n);
                len -= (uint32_t)n;
            }
            f.close();
            return true;
        }
        static FileT putFile;
        static bool WOpen(FsH fs, const std::string& p) { putFile = fs->open(p.c_str(), "w"); return (bool)putFile; }
        static bool WWrite(const uint8_t* d, size_t n) { return putFile.write(d, n) == n; }
        static void WClose() { if (putFile) putFile.close(); }
        static bool Exists(FsH fs, const std::string& p) { return fs->exists(p.c_str()); }
        static bool Remove(FsH fs, const std::string& p) { return fs->remove(p.c_str()); }
        static bool Rmdir(FsH fs, const std::string& p) { return fs->rmdir(p.c_str()); }
        static bool Mkdir(FsH fs, const std::string& p) { return fs->mkdir(p.c_str()); }
        static bool Rename(FsH fs, const std::string& a, const std::string& b) { return fs->rename(a.c_str(), b.c_str()); }
        static bool RemoveRec(FsH fs, const std::string& p, uint32_t& count) { return FS_Json::RemoveRecursive(*fs, p.c_str(), count); }
        static bool ConfirmOk(const std::string& c) { return FS_Json::ConfirmOk(c.c_str()); }
#endif

        // ---------------- the LittleFS partition itself: format and the raw image ----------------
        // FormatLittleFS: nullptr = formatted and mounted, else the error text.
        // RawSize / RawRead: the partition as it is on flash, mounted or not (0 / false: not on this platform).
#if defined(DALHAL_PLATFORM_PC)
        static const char* FormatLittleFS() { return "not in the simulation (its LittleFS is a folder of the PC)"; }
        static uint32_t RawSize() { return 0; }
        static bool RawRead(uint32_t, uint8_t*, uint32_t) { return false; }
#elif defined(DALHAL_PLATFORM_TEENSY4)
        static const char* FormatLittleFS() {
            Platform::WatchdogFeed();
            const bool ok = LittleFS.format(); // quickFormat: stays mounted
            Platform::WatchdogFeed();
            return ok ? nullptr : "format failed";
        }
        // memory mapped (FlexSPI): the top of the program flash, the same place as LittleFS_Program::begin takes
#if defined(ARDUINO_TEENSY41)
        static const uint32_t TEENSY_FLASH_SIZE = 0x7C0000u;
#elif defined(ARDUINO_TEENSY40)
        static const uint32_t TEENSY_FLASH_SIZE = 0x1F0000u;
#else
        static const uint32_t TEENSY_FLASH_SIZE = 0;
#endif
        static uint32_t RawSize() { return TEENSY_FLASH_SIZE ? ((DALHAL_TEENSY_FS_BYTES + 0xFFFFu) & 0xFFFF0000u) : 0; }
        static bool RawRead(uint32_t off, uint8_t* buf, uint32_t n) {
            memcpy(buf, (const uint8_t*)(0x60000000u + TEENSY_FLASH_SIZE - RawSize() + off), n);
            return true;
        }
#elif defined(DALHAL_PLATFORM_ESP32)
        static const esp_partition_t* FsPartition() {
#if defined(DALHAL_BACKEND_ESPIDF)
            const char* label = LittleFS.partitionLabel();
#else
            const char* label = "spiffs"; // LITTLEFS_BEGIN_FUNC_CALL (System.h)
#endif
            return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, label);
        }
        static const char* FormatLittleFS() {
            if (FsPartition() == nullptr) return "no filesystem partition";
            // esp_littlefs: a mounted partition is unmounted, formatted and mounted again (open files are gone)
            if (!LittleFS.format()) return "format failed";
#if defined(DALHAL_BACKEND_ESPIDF)
            if (!LittleFS.isMounted() && !LittleFS.begin(false)) return "formatted, but the mount failed";
#else
            if (!LittleFS.begin(false, "/LittleFS", 10, "spiffs")) return "formatted, but the mount failed";
#endif
            return nullptr;
        }
        static uint32_t RawSize() { const esp_partition_t* p = FsPartition(); return p ? (uint32_t)p->size : 0; }
        static bool RawRead(uint32_t off, uint8_t* buf, uint32_t n) {
            const esp_partition_t* p = FsPartition();
            return p != nullptr && esp_partition_read(p, off, buf, n) == ESP_OK;
        }
#elif defined(DALHAL_BACKEND_PICOSDK)
        static const char* FormatLittleFS() {
            Platform::WatchdogFeed();
            const bool ok = LittleFS.format(); // mounted again afterwards
            Platform::WatchdogFeed();
            return ok ? nullptr : "format failed";
        }
        // memory mapped (XIP): the LittleFS area at the top of the flash (ports/pico-sdk/PicoFlash)
        static uint32_t RawSize() { return PicoFS::RawSize(); }
        static bool RawRead(uint32_t off, uint8_t* buf, uint32_t n) { return PicoFS::RawRead(off, buf, n); }
#else // ESP8266: only the format (it mounts a mounted filesystem again itself)

        static const char* FormatLittleFS() { return LittleFS.format() ? nullptr : "format failed"; }
        static uint32_t RawSize() { return 0; }
        static bool RawRead(uint32_t, uint8_t*, uint32_t) { return false; }
#endif

        // ---------------- the parameters: the query of the HTTP route ----------------

        static int HexVal(char c) {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        }

        /** the %XX decoded value of key in the query a=1&b=2, false when it is not there */
        static bool Param(const ZeroCopyString& q, const char* key, std::string& out) {
            const char* s = q.start;
            const char* end = q.start + q.Length();
            const size_t klen = strlen(key);
            while (s < end) {
                const char* amp = (const char*)memchr(s, '&', (size_t)(end - s));
                const char* pe = amp ? amp : end;
                if ((size_t)(pe - s) > klen && memcmp(s, key, klen) == 0 && s[klen] == '=') {
                    out.clear();
                    for (const char* v = s + klen + 1; v < pe; v++) {
                        int h, l;
                        if (*v == '%' && v + 2 < pe && (h = HexVal(v[1])) >= 0 && (l = HexVal(v[2])) >= 0) {
                            out += (char)(h * 16 + l);
                            v += 2;
                        } else {
                            out += (*v == '+') ? ' ' : *v;
                        }
                    }
                    return true;
                }
                s = pe + 1;
            }
            return false;
        }

        static uint32_t ParamU32(const ZeroCopyString& q, const char* key, uint32_t def) {
            std::string v;
            if (!Param(q, key, v) || v.empty()) return def;
            return (uint32_t)strtoul(v.c_str(), nullptr, 10);
        }

        // ---------------- the answers ----------------

        static void Reply(CommandCallback& cb, uint32_t status, const char* text) {
            BlockStreamer bs(cb, "fs", BlockStreamer::DataType::Json);
            StringBuilderStreamer& sbs = bs.writer();
            sbs.write_json_object_begin();
            sbs.write_jsonNumber(F("status"), status);
            sbs.write_json_value_separator();
            if (status < 300) sbs.write_jsonString(F("info"), text);
            else sbs.write_jsonString(F("error"), text);
            sbs.write_json_object_end();
        }

        static void ReplyJson(CommandCallback& cb, const std::string& json) {
            BlockStreamer bs(cb, "fs", BlockStreamer::DataType::Json);
            bs.writer().write(json.c_str(), json.size());
        }

        /** the filesystem of fs=, the error is answered when it is unknown or not mounted */
        static FsH NeedFs(const ZeroCopyString& q, CommandCallback& cb) {
            std::string name;
            Param(q, "fs", name);
            FsH fs = GetFs(name);
            if (fs == nullptr) Reply(cb, 404, "filesystem not found or not mounted");
            return fs;
        }

        /** the path of key=, false (and the error answered) when it is missing or not valid */
        static bool NeedPath(const ZeroCopyString& q, const char* key, std::string& out, CommandCallback& cb) {
            if (!Param(q, key, out)) { Reply(cb, 400, "missing path parameter"); return false; }
            if (!ValidPath(out)) { Reply(cb, 400, "path must start with / and must not contain .."); return false; }
            return true;
        }

        // ---------------- the commands ----------------

        HALOperationResult Exec_Mounts(ZeroCopyString& zcStr, CommandCallback cb) {
            (void)zcStr;
            std::string json;
            Mounts(json);
            ReplyJson(cb, json);
            return HALOperationResult::Success;
        }

        HALOperationResult Exec_List(ZeroCopyString& zcStr, CommandCallback cb) {
            FsH fs = NeedFs(zcStr, cb);
            std::string path;
            if (fs == nullptr || !NeedPath(zcStr, "path", path, cb)) return HALOperationResult::Success;
            std::string json;
            if (!List(fs, path, json)) Reply(cb, 404, "folder not found");
            else ReplyJson(cb, json);
            return HALOperationResult::Success;
        }

        HALOperationResult Exec_Get(ZeroCopyString& zcStr, CommandCallback cb) {
            FsH fs = NeedFs(zcStr, cb);
            std::string path;
            if (fs == nullptr || !NeedPath(zcStr, "path", path, cb)) return HALOperationResult::Success;
            const uint32_t offset = ParamU32(zcStr, "offset", 0);
            uint32_t len = ParamU32(zcStr, "len", FS_CMD_CHUNK);
            if (len > FS_CMD_CHUNK) len = FS_CMD_CHUNK;
            if (Kind(fs, path) != 1) { Reply(cb, 404, "file not found"); return HALOperationResult::Success; }
            BlockStreamer bs(cb, "fs", BlockStreamer::DataType::Binary);
            ReadAt(fs, path, offset, len, bs.writer());
            return HALOperationResult::Success;
        }

        // one upload at a time, written to <path>.tmp and renamed when complete (as the HTTP route)
        static bool putActive = false;
        static FsH putFs = nullptr;
        static std::string putPath;
        static uint32_t putSize = 0, putGot = 0;

        static void PutAbort() {
            if (!putActive) return;
            WClose();
            Remove(putFs, putPath + ".tmp");
            putActive = false;
        }

        HALOperationResult Exec_Put(ZeroCopyString& zcStr, CommandCallback cb) {
            PutAbort(); // a previous broken upload
            FsH fs = NeedFs(zcStr, cb);
            std::string path;
            if (fs == nullptr || !NeedPath(zcStr, "path", path, cb)) return HALOperationResult::Success;
            std::string sizeStr;
            if (!Param(zcStr, "size", sizeStr) || sizeStr.empty()) { Reply(cb, 400, "missing size parameter"); return HALOperationResult::Success; }
            const uint32_t size = (uint32_t)strtoul(sizeStr.c_str(), nullptr, 10);
            // chunk=: the client asks for smaller parts (a slow or small buffered link, e.g. the framed serial mode)
            uint32_t chunk = FS_CMD_CHUNK;
            std::string chunkStr;
            if (Param(zcStr, "chunk", chunkStr) && !chunkStr.empty()) {
                const uint32_t c = (uint32_t)strtoul(chunkStr.c_str(), nullptr, 10);
                if (c > 0 && c < chunk) chunk = c;
            }
            if (size == 0) { // an empty file, at once
                const bool ok = WOpen(fs, path);
                WClose();
                if (ok) Reply(cb, 200, "OK");
                else Reply(cb, 500, "could not create the file (does the folder exist?)");
                return HALOperationResult::Success;
            }
            if (!WOpen(fs, path + ".tmp")) { Reply(cb, 500, "could not create the file (does the folder exist?)"); return HALOperationResult::Success; }
            putActive = true; putFs = fs; putPath = path; putSize = size; putGot = 0;
            BlockStreamer bs(cb, "fs", BlockStreamer::DataType::Json);
            StringBuilderStreamer& sbs = bs.writer();
            sbs.write_json_object_begin();
            sbs.write_jsonNumber(F("status"), (uint32_t)200);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("info"), "ready");
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("chunk"), chunk);
            sbs.write_json_object_end();
            return HALOperationResult::Success;
        }

        static void PutData(const uint8_t* data, size_t len, CommandCallback& cb) {
            if (!putActive) { Reply(cb, 409, "no upload started (fs/put)"); return; }
            if (len > FS_CMD_CHUNK || putGot + len > putSize) { PutAbort(); Reply(cb, 400, "more data than size (upload dropped)"); return; }
            if (len > 0 && !WWrite(data, len)) { PutAbort(); Reply(cb, 500, "write failed (filesystem full?)"); return; }
            putGot += (uint32_t)len;
            if (putGot < putSize) {
                BlockStreamer bs(cb, "fs", BlockStreamer::DataType::Json);
                StringBuilderStreamer& sbs = bs.writer();
                sbs.write_json_object_begin();
                sbs.write_jsonNumber(F("status"), (uint32_t)200);
                sbs.write_json_value_separator(); sbs.write_jsonNumber(F("got"), putGot);
                sbs.write_json_object_end();
                return;
            }
            // complete: replace the old file only now
            WClose();
            putActive = false;
            if (Exists(putFs, putPath)) Remove(putFs, putPath);
            if (!Rename(putFs, putPath + ".tmp", putPath)) { Reply(cb, 500, "rename failed, the upload is kept as .tmp"); return; }
            Reply(cb, 200, "OK");
        }

        void OnBinary(const uint8_t* data, size_t len, CommandCallback cb) {
            if (len == 0) { Reply(cb, 400, "empty binary message"); return; }
            if (data[0] == FS_BIN_PUT) { PutData(data + 1, len - 1, cb); return; }
            Reply(cb, 400, "unknown binary message");
        }

        HALOperationResult Exec_Delete(ZeroCopyString& zcStr, CommandCallback cb) {
            FsH fs = NeedFs(zcStr, cb);
            std::string path;
            if (fs == nullptr || !NeedPath(zcStr, "path", path, cb)) return HALOperationResult::Success;
            if (path == "/") { Reply(cb, 400, "the root can not be deleted"); return HALOperationResult::Success; }
            const int kind = Kind(fs, path);
            if (kind == 0) { Reply(cb, 404, "file not found"); return HALOperationResult::Success; }
            std::string recursive;
            if (kind == 2 && Param(zcStr, "recursive", recursive) && recursive == "1") {
                // a folder with its content: only with the MAC digits (as the HTTP route and op=format)
                std::string confirm;
                Param(zcStr, "confirm", confirm);
                if (!ConfirmOk(confirm)) { Reply(cb, 403, "confirm= must be the last 6 hex digits of the MAC of this device (System Info)"); return HALOperationResult::Success; }
                uint32_t count = 0;
                const bool all = RemoveRec(fs, path, count);
                char text[64];
                snprintf(text, sizeof(text), all ? "OK, %lu deleted" : "stopped after %lu deleted: one could not be deleted", (unsigned long)count);
                Reply(cb, all ? 200 : 500, text);
                return HALOperationResult::Success;
            }
            const bool ok = kind == 2 ? Rmdir(fs, path) : Remove(fs, path);
            if (ok) Reply(cb, 200, "OK");
            else Reply(cb, 500, kind == 2 ? "could not delete (folder not empty?)" : "could not delete");
            return HALOperationResult::Success;
        }

        HALOperationResult Exec_Mkdir(ZeroCopyString& zcStr, CommandCallback cb) {
            FsH fs = NeedFs(zcStr, cb);
            std::string path;
            if (fs == nullptr || !NeedPath(zcStr, "path", path, cb)) return HALOperationResult::Success;
            if (Exists(fs, path)) Reply(cb, 409, "already exists");
            else if (!Mkdir(fs, path)) Reply(cb, 500, "mkdir failed");
            else Reply(cb, 200, "OK");
            return HALOperationResult::Success;
        }

        HALOperationResult Exec_Rename(ZeroCopyString& zcStr, CommandCallback cb) {
            FsH fs = NeedFs(zcStr, cb);
            std::string from, to;
            if (fs == nullptr || !NeedPath(zcStr, "from", from, cb) || !NeedPath(zcStr, "to", to, cb)) return HALOperationResult::Success;
            if (!Exists(fs, from)) Reply(cb, 404, "file not found");
            else if (Exists(fs, to)) Reply(cb, 409, "target already exists");
            else if (!Rename(fs, from, to)) Reply(cb, 500, "rename failed");
            else Reply(cb, 200, "OK");
            return HALOperationResult::Success;
        }

        // Never automatic (a filesystem that does not mount can still be saved with fs/raw first): only with the last
        // 6 hex digits of this device's MAC, so a command meant for another device does nothing. LittleFS only (the
        // SD card: system/sd/format). Works also when LittleFS is not mounted: that is when it is needed.
        HALOperationResult Exec_Format(ZeroCopyString& zcStr, CommandCallback cb) {
            std::string name, confirm;
            Param(zcStr, "fs", name);
            if (!name.empty() && name != "littlefs") { Reply(cb, 400, "only fs=littlefs (the SD card: system/sd/format)"); return HALOperationResult::Success; }
            Param(zcStr, "confirm", confirm);
#if defined(DALHAL_PLATFORM_PC)
            Reply(cb, 501, FormatLittleFS());
#else
            if (!ConfirmOk(confirm)) { Reply(cb, 403, "confirm= must be the last 6 hex digits of the MAC of this device (System Info)"); return HALOperationResult::Success; }
            PutAbort(); // its file is gone with the format
            printf("fs/format: formatting LittleFS\r\n");
            const char* err = FormatLittleFS();
            if (err != nullptr) Reply(cb, 500, err);
            else Reply(cb, 200, "OK, formatted and mounted: upload the files, then restart the device");
#endif
            return HALOperationResult::Success;
        }

        /** the size of the raw image (fs/raw) and the file name to save it as */
        HALOperationResult Exec_RawInfo(ZeroCopyString& zcStr, CommandCallback cb) {
            (void)zcStr;
            const uint32_t size = RawSize();
            if (size == 0) { Reply(cb, 501, "no raw image of LittleFS on this platform"); return HALOperationResult::Success; }
            char name[32] = "littlefs.bin";
#if !defined(DALHAL_PLATFORM_PC)
            char suffix[7];
            FS_Json::MacSuffix(suffix);
            snprintf(name, sizeof(name), "littlefs_%s.bin", suffix);
#endif
            BlockStreamer bs(cb, "fs", BlockStreamer::DataType::Json);
            StringBuilderStreamer& sbs = bs.writer();
            sbs.write_json_object_begin();
            sbs.write_jsonNumber(F("status"), (uint32_t)200);
            sbs.write_json_value_separator(); sbs.write_jsonNumber(F("size"), size);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("name"), name);
            sbs.write_json_object_end();
            return HALOperationResult::Success;
        }

        // A part of the LittleFS partition as it is on flash, mounted or not: the backup before a format, and a
        // filesystem that does not mount can be taken apart on a PC (mklittlefs -u). DALHAL keeps running, a file
        // written during the download can be half in the copy.
        HALOperationResult Exec_Raw(ZeroCopyString& zcStr, CommandCallback cb) {
            const uint32_t size = RawSize();
            if (size == 0) { Reply(cb, 501, "no raw image of LittleFS on this platform"); return HALOperationResult::Success; }
            const uint32_t offset = ParamU32(zcStr, "offset", 0);
            uint32_t len = ParamU32(zcStr, "len", FS_CMD_CHUNK);
            if (len > FS_CMD_CHUNK) len = FS_CMD_CHUNK;
            if (offset >= size) len = 0;                       // past the end: an empty block
            else if (len > size - offset) len = size - offset;
            BlockStreamer bs(cb, "fs", BlockStreamer::DataType::Binary);
            StringBuilderStreamer& sbs = bs.writer();
            uint8_t buf[512];
            for (uint32_t done = 0; done < len; ) {
                const uint32_t n = (len - done < sizeof(buf)) ? len - done : (uint32_t)sizeof(buf);
                if (!RawRead(offset + done, buf, n)) break;    // a read error: a short block (the client sees the size)
                sbs.write((const char*)buf, n);
                done += n;
            }
            return HALOperationResult::Success;
        }

    }
}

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

#include "FS_Http.h"

#if DALHAL_FS_HTTP

#include <System/Network/Network.h> // FsHttpEnabled
#include <cstdio>
#include <cstring>
#include <string>

#include <strings.h>
#include "esp_mac.h"
#include "esp_partition.h"

#include <HttpServer.h>
#include <LittleFS.h>
#include <Support/mimetable.h>
#include <Support/FS_Json.h>

#define FS_HTTP_MAX_PATH 128
#define FS_HTTP_MAX_FS_NAME 16

namespace FS_Http {

    using FS_Json::FsType;

    /** the filesystem of ?fs=, the error is sent when it is unknown or not mounted */
    static FsType* GetFs(httpd_req_t* req) {
        char name[FS_HTTP_MAX_FS_NAME] = "";
        HttpServer::GetQueryParam(req, "fs", name, sizeof(name)); // missing: "" = littlefs
        FsType* fs = FS_Json::Get(name);
        if (fs == nullptr) HttpServer::SendText(req, "404 Not Found", "filesystem not found or not mounted");
        return fs;
    }

    /** reads ?<key>= and checks it: absolute, no "..", not too long; the error is sent when not valid */
    static bool GetPath(httpd_req_t* req, char (&path)[FS_HTTP_MAX_PATH], const char* key = "path") {
        if (!HttpServer::GetQueryParam(req, key, path, sizeof(path))) {
            HttpServer::SendText(req, "400 Bad Request", "missing path parameter");
            return false;
        }
        if (!FS_Json::IsValidPath(path)) {
            HttpServer::SendText(req, "400 Bad Request", "path must start with / and must not contain ..");
            return false;
        }
        return true;
    }

    static esp_err_t SendJson(httpd_req_t* req, const std::string& json) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        return httpd_resp_send(req, json.c_str(), json.length());
    }

    static esp_err_t MountsHandler(httpd_req_t* req) {
        std::string json;
        FS_Json::Mounts(json);
        return SendJson(req, json);
    }

    static esp_err_t ListHandler(httpd_req_t* req) {
        char path[FS_HTTP_MAX_PATH];
        FsType* fs = GetFs(req);
        if (fs == nullptr || !GetPath(req, path)) return ESP_OK;
        std::string json;
        if (!FS_Json::List(*fs, path, json)) return HttpServer::SendText(req, "404 Not Found", "folder not found");
        return SendJson(req, json);
    }

    static esp_err_t GetHandler(httpd_req_t* req) {
        char path[FS_HTTP_MAX_PATH];
        FsType* fs = GetFs(req);
        if (fs == nullptr || !GetPath(req, path)) return ESP_OK;
        File f = fs->open(path, "r");
        if (!f || f.isDirectory()) return HttpServer::SendText(req, "404 Not Found", "file not found");

        httpd_resp_set_type(req, mime::getContentType(path));
        char buf[1024];
        size_t n;
        while ((n = f.readBytes(buf, sizeof(buf))) > 0) {
            if (httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
                httpd_resp_send_chunk(req, nullptr, 0);
                return ESP_FAIL;
            }
        }
        return httpd_resp_send_chunk(req, nullptr, 0);
    }

    static esp_err_t PutHandler(httpd_req_t* req) {
        char path[FS_HTTP_MAX_PATH];
        FsType* fs = GetFs(req);
        if (fs == nullptr || !GetPath(req, path)) return ESP_OK;
        const std::string tmpPath = std::string(path) + ".tmp";

        File f = fs->open(tmpPath.c_str(), "w");
        if (!f) return HttpServer::SendText(req, "500 Internal Server Error", "could not create the file (does the folder exist?)");

        char buf[1024];
        size_t remaining = req->content_len;
        while (remaining > 0) {
            int r = httpd_req_recv(req, buf, remaining < sizeof(buf) ? remaining : sizeof(buf));
            if (r == HTTPD_SOCK_ERR_TIMEOUT) continue; // slow client, try again
            if (r <= 0) {
                f.close();
                fs->remove(tmpPath.c_str());
                return ESP_FAIL; // connection lost, nothing to answer
            }
            if (f.write(reinterpret_cast<const uint8_t*>(buf), (size_t)r) != (size_t)r) {
                f.close();
                fs->remove(tmpPath.c_str());
                return HttpServer::SendText(req, "507 Insufficient Storage", "write failed (filesystem full?)");
            }
            remaining -= (size_t)r;
        }
        f.close();

        // replace the old file only now that the new one is complete
        if (fs->exists(path)) fs->remove(path);
        if (!fs->rename(tmpPath.c_str(), path)) {
            return HttpServer::SendText(req, "500 Internal Server Error", "rename failed, the upload is kept as .tmp");
        }
        printf("FS_Http: wrote %s (%u bytes)\r\n", path, (unsigned)req->content_len);
        return HttpServer::SendText(req, "200 OK", "OK");
    }

    static esp_err_t DeleteHandler(httpd_req_t* req) {
        char path[FS_HTTP_MAX_PATH];
        FsType* fs = GetFs(req);
        if (fs == nullptr || !GetPath(req, path)) return ESP_OK;
        if (strcmp(path, "/") == 0) return HttpServer::SendText(req, "400 Bad Request", "the root can not be deleted");
        File f = fs->open(path, "r");
        if (!f) return HttpServer::SendText(req, "404 Not Found", "file not found");
        const bool isDir = f.isDirectory();
        f.close();
        char recursive[4] = "";
        if (isDir && HttpServer::GetQueryParam(req, "recursive", recursive, sizeof(recursive)) && strcmp(recursive, "1") == 0) {
            // a folder with its content: as op=format never from a plain GET, only with the MAC digits
            if (req->method != HTTP_POST && req->method != HTTP_DELETE) {
                return HttpServer::SendText(req, "405 Method Not Allowed", "recursive=1 needs a POST or DELETE request with &confirm=<the last 6 hex digits of the MAC>");
            }
            char confirm[16] = "";
            HttpServer::GetQueryParam(req, "confirm", confirm, sizeof(confirm));
            if (!FS_Json::ConfirmOk(confirm)) {
                return HttpServer::SendText(req, "403 Forbidden", "confirm= must be the last 6 hex digits of the MAC of this device (System Info)");
            }
            uint32_t count = 0;
            const bool all = FS_Json::RemoveRecursive(*fs, path, count);
            printf("FS_Http: deleted %s with its content (%lu entries)\r\n", path, (unsigned long)count);
            char text[64];
            snprintf(text, sizeof(text), all ? "OK, %lu deleted" : "stopped after %lu deleted: one could not be deleted", (unsigned long)count);
            return HttpServer::SendText(req, all ? "200 OK" : "500 Internal Server Error", text);
        }
        const bool ok = isDir ? fs->rmdir(path) : fs->remove(path);
        if (!ok) return HttpServer::SendText(req, "500 Internal Server Error", isDir ? "could not delete (folder not empty?)" : "could not delete");
        return HttpServer::SendText(req, "200 OK", "OK");
    }

    static esp_err_t MkdirHandler(httpd_req_t* req) {
        char path[FS_HTTP_MAX_PATH];
        FsType* fs = GetFs(req);
        if (fs == nullptr || !GetPath(req, path)) return ESP_OK;
        if (fs->exists(path)) return HttpServer::SendText(req, "409 Conflict", "already exists");
        if (!fs->mkdir(path)) return HttpServer::SendText(req, "500 Internal Server Error", "mkdir failed");
        return HttpServer::SendText(req, "200 OK", "OK");
    }

    static esp_err_t RenameHandler(httpd_req_t* req) {
        char from[FS_HTTP_MAX_PATH], to[FS_HTTP_MAX_PATH];
        FsType* fs = GetFs(req);
        if (fs == nullptr || !GetPath(req, from, "from") || !GetPath(req, to, "to")) return ESP_OK;
        if (!fs->exists(from)) return HttpServer::SendText(req, "404 Not Found", "file not found");
        if (fs->exists(to)) return HttpServer::SendText(req, "409 Conflict", "target already exists");
        if (!fs->rename(from, to)) return HttpServer::SendText(req, "500 Internal Server Error", "rename failed");
        return HttpServer::SendText(req, "200 OK", "OK");
    }

    /** the last 6 hex digits of the WiFi STA MAC ("mac" in system/info): the confirmation of op=format and the
     *  device part of the op=raw file name */
    static void MacSuffix(char (&out)[7]) { FS_Json::MacSuffix(out); }

    static const esp_partition_t* FsPartition() {
        return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, LittleFS.partitionLabel());
    }

    // The whole LittleFS partition as it is on flash, mounted or not: the backup before a format, and a
    // filesystem that does not mount can still be taken apart on a PC (mklittlefs -u, littlefs-python).
    // Back on the device: recovery /update?target=fs or esptool write_flash <partition offset>.
    // DALHAL keeps running, a file written during the download can be half in the copy.
    static esp_err_t RawHandler(httpd_req_t* req) {
        const esp_partition_t* p = FsPartition();
        if (p == nullptr) return HttpServer::SendText(req, "404 Not Found", "no filesystem partition");
        char suffix[7];
        MacSuffix(suffix);
        char disposition[64];
        snprintf(disposition, sizeof(disposition), "attachment; filename=\"littlefs_%s.bin\"", suffix);
        char size[12];
        snprintf(size, sizeof(size), "%lu", (unsigned long)p->size);
        httpd_resp_set_type(req, "application/octet-stream");
        httpd_resp_set_hdr(req, "Content-Disposition", disposition);
        httpd_resp_set_hdr(req, "X-Partition-Size", size); // chunked answer without Content-Length: for the progress
        httpd_resp_set_hdr(req, "Cache-Control", "no-store");
        static char buf[4096]; // the server runs one handler at a time
        for (uint32_t off = 0; off < p->size; off += sizeof(buf)) {
            const size_t n = (p->size - off < sizeof(buf)) ? p->size - off : sizeof(buf);
            if (esp_partition_read(p, off, buf, n) != ESP_OK || httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
                httpd_resp_send_chunk(req, nullptr, 0);
                return ESP_FAIL;
            }
        }
        printf("FS_Http: raw filesystem image sent (%lu bytes)\r\n", (unsigned long)p->size);
        return httpd_resp_send_chunk(req, nullptr, 0);
    }

    // Never automatic (a broken filesystem can still be read with op=raw): only with POST and the last 6 hex
    // digits of this device's MAC, so a link, a crawler or a request to the wrong device does nothing.
    static esp_err_t FormatHandler(httpd_req_t* req) {
        if (req->method != HTTP_POST) {
            return HttpServer::SendText(req, "405 Method Not Allowed", "op=format needs a POST request with &confirm=<the last 6 hex digits of the MAC>");
        }
        char confirm[16] = "";
        if (!HttpServer::GetQueryParam(req, "confirm", confirm, sizeof(confirm)) || !FS_Json::ConfirmOk(confirm)) {
            return HttpServer::SendText(req, "403 Forbidden", "confirm= must be the last 6 hex digits of the MAC of this device (System Info)");
        }
        if (FsPartition() == nullptr) return HttpServer::SendText(req, "404 Not Found", "no filesystem partition");
        printf("FS_Http: formatting LittleFS\r\n");
        // mounted: esp_littlefs unmounts, formats and mounts again (open files are gone)
        if (!LittleFS.format()) return HttpServer::SendText(req, "500 Internal Server Error", "format failed");
        if (!LittleFS.isMounted() && !LittleFS.begin(false)) {
            return HttpServer::SendText(req, "500 Internal Server Error", "formatted, but the mount failed");
        }
        return HttpServer::SendText(req, "200 OK", "OK, formatted and mounted: upload the files, then restart the device");
    }

    // one route for everything (FS_Http.h): one of the max_uri_handlers slots, and every op but the upload
    // works from the address bar of a browser
    static esp_err_t FsHandler(httpd_req_t* req) {
        if (!Network::FsHttpEnabled())
            return HttpServer::SendText(req, "403 Forbidden", "the HTTP file access is off (\"fs_http\": false in the Network item of /sys/cfg.json)");
        char op[16] = "";
        if (!HttpServer::GetQueryParam(req, "op", op, sizeof(op))) {
            // no op: from the method
            strcpy(op, (req->method == HTTP_PUT || req->method == HTTP_POST) ? "put" : (req->method == HTTP_DELETE) ? "delete" : "get");
        }
        if (strcmp(op, "get") == 0) {
            // a folder gives its listing, so /fs?path=/dir works in a browser too
            char name[FS_HTTP_MAX_FS_NAME] = "", path[FS_HTTP_MAX_PATH];
            HttpServer::GetQueryParam(req, "fs", name, sizeof(name));
            FsType* fs = FS_Json::Get(name);
            if (fs != nullptr && HttpServer::GetQueryParam(req, "path", path, sizeof(path)) && FS_Json::IsValidPath(path)) {
                File f = fs->open(path, "r");
                const bool isDir = f && f.isDirectory();
                f.close();
                if (isDir) return ListHandler(req);
            }
            return GetHandler(req);
        }
        if (strcmp(op, "list") == 0) return ListHandler(req);
        if (strcmp(op, "mounts") == 0) return MountsHandler(req);
        if (strcmp(op, "delete") == 0) return DeleteHandler(req);
        if (strcmp(op, "mkdir") == 0) return MkdirHandler(req);
        if (strcmp(op, "rename") == 0) return RenameHandler(req);
        if (strcmp(op, "raw") == 0) return RawHandler(req);
        if (strcmp(op, "format") == 0) return FormatHandler(req);
        if (strcmp(op, "put") == 0) {
            // never from a plain GET (a link would empty the file)
            if (req->method != HTTP_PUT && req->method != HTTP_POST) {
                return HttpServer::SendText(req, "405 Method Not Allowed", "op=put needs a PUT or POST request, the body is the file content");
            }
            return PutHandler(req);
        }
        return HttpServer::SendText(req, "400 Bad Request", FS_HTTP_USAGE);
    }

    void setup() {
        // called on every network up (App_ESPIDF.cpp): add the route once per server, esp_http_server
        // warns "already registered" for a second one
        static httpd_handle_t registeredOn = nullptr;
        if (HttpServer::Handle() == nullptr || HttpServer::Handle() == registeredOn) return;
        if (HttpServer::On("/fs", (httpd_method_t)HTTP_ANY, FsHandler)) registeredOn = HttpServer::Handle(); // HTTP_ANY is an int
    }
}

#endif // DALHAL_FS_HTTP

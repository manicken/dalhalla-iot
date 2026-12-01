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

#include "rc_http.h"
#include "rc_config.h"
#include "rc_update.h"
#include "rc_version.h"

#include <cstdio>
#include <cstring>
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"

namespace Recovery {
namespace Http {

    static const char PAGE[] = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>DALHAL recovery</title>
<style>body{font-family:sans-serif;max-width:32em;margin:1em auto;padding:0 1em}button,input{margin:.3em 0}
#s{white-space:pre-wrap}</style></head><body><h2>DALHAL recovery</h2><div id="i"></div>
<p><input type="file" id="f"><br><label><input type="checkbox" id="fs"> filesystem image (LittleFS)</label><br>
<input type="password" id="p" placeholder="OTA password (if set)"><br>
<button onclick="up()">Upload</button> <button onclick="boot()">Boot the app</button></p><div id="s"></div>
<script>
const s=t=>document.getElementById('s').textContent=t;
fetch('/info').then(r=>r.json()).then(j=>document.getElementById('i').textContent=
 'recovery '+j.recovery+', app: '+j.app+(j.appVersion?' ('+j.appVersion+' '+j.appDate+')':''));
function up(){const f=document.getElementById('f').files[0];if(!f){s('choose a file');return}
 const x=new XMLHttpRequest();x.open('POST','/update'+(document.getElementById('fs').checked?'?target=fs':''));
 x.setRequestHeader('X-OTA-Password',document.getElementById('p').value);
 x.upload.onprogress=e=>s('uploading '+Math.round(e.loaded*100/e.total)+' %');
 x.onload=()=>s(x.status+': '+x.responseText);x.onerror=()=>s('upload failed');x.send(f)}
function boot(){fetch('/boot',{method:'POST'}).then(r=>r.text()).then(s)}
</script></body></html>)HTML";

    static bool Authorized(httpd_req_t* req) {
        if (cfg.otaPw[0] == 0) return true;
        char pw[sizeof(cfg.otaPw)] = "";
        if (httpd_req_get_hdr_value_str(req, "X-OTA-Password", pw, sizeof(pw)) != ESP_OK) return false;
        return strcmp(pw, cfg.otaPw) == 0;
    }

    static esp_err_t Text(httpd_req_t* req, const char* status, const char* text) {
        httpd_resp_set_status(req, status);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_sendstr(req, text);
    }

    static esp_err_t GetPage(httpd_req_t* req) {
        Update::Touch();
        httpd_resp_set_type(req, "text/html");
        return httpd_resp_send(req, PAGE, sizeof(PAGE) - 1);
    }

    static esp_err_t GetInfo(httpd_req_t* req) {
        Update::Touch();
        char json[200];
        esp_app_desc_t desc = {};
        const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
        const bool hasDesc = p && esp_ota_get_partition_description(p, &desc) == ESP_OK;
        snprintf(json, sizeof(json), "{\"recovery\":\"%s\",\"app\":\"%s\",\"appVersion\":\"%s\",\"appDate\":\"%s %s\"}",
                 RECOVERY_VERSION, Update::AppValid() ? "valid" : (hasDesc ? "invalid (rolled back)" : "none"),
                 hasDesc ? desc.version : "", hasDesc ? desc.date : "", hasDesc ? desc.time : "");
        httpd_resp_set_type(req, "application/json");
        return httpd_resp_sendstr(req, json);
    }

    static esp_err_t PostUpdate(httpd_req_t* req) {
        if (!Authorized(req)) return Text(req, "401 Unauthorized", "wrong or missing X-OTA-Password");
        char query[32] = "", value[8] = "";
        Update::Target target = Update::Target::App;
        if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
            httpd_query_key_value(query, "target", value, sizeof(value)) == ESP_OK && strcmp(value, "fs") == 0) {
            target = Update::Target::FS;
        }
        if (req->content_len == 0) return Text(req, "400 Bad Request", "the body must be the image");
        if (!Update::Begin(target, (uint32_t)req->content_len)) return Text(req, "500 Internal Server Error", Update::LastError());

        static uint8_t buf[4096]; // one update at a time (Update::Begin), the httpd task stack stays small
        size_t left = req->content_len;
        while (left > 0) {
            int r = httpd_req_recv(req, (char*)buf, left < sizeof(buf) ? left : sizeof(buf));
            if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
            if (r <= 0) { Update::Abort(); return ESP_FAIL; } // connection lost
            if (!Update::Write(buf, (size_t)r)) return Text(req, "500 Internal Server Error", Update::LastError());
            left -= (size_t)r;
        }
        if (!Update::End()) return Text(req, "500 Internal Server Error", Update::LastError());
        if (target == Update::Target::App) {
            Update::RestartLater(500); // the boot partition is the new app now
            return Text(req, "200 OK", "OK, the new firmware starts now");
        }
        return Text(req, "200 OK", "OK, filesystem written");
    }

    static esp_err_t PostBoot(httpd_req_t* req) {
        if (!Authorized(req)) return Text(req, "401 Unauthorized", "wrong or missing X-OTA-Password");
        if (!Update::AppValid()) return Text(req, "409 Conflict", "there is no valid app, upload one");
        Update::BootAppLater(500);
        return Text(req, "200 OK", "OK, the app starts now");
    }

    void Begin() {
        httpd_config_t config = HTTPD_DEFAULT_CONFIG();
        config.max_uri_handlers = 4;
        config.lru_purge_enable = true;
        httpd_handle_t server = nullptr;
        if (httpd_start(&server, &config) != ESP_OK) { printf("recovery: HTTP server failed\r\n"); return; }
        static const httpd_uri_t uris[] = {
            { "/", HTTP_GET, GetPage, nullptr },
            { "/info", HTTP_GET, GetInfo, nullptr },
            { "/update", HTTP_POST, PostUpdate, nullptr },
            { "/boot", HTTP_POST, PostBoot, nullptr },
        };
        for (const httpd_uri_t& u : uris) httpd_register_uri_handler(server, &u);
    }
}
}

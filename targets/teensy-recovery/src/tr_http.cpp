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

#include "tr_http.h"
#include "tr_recovery.h"
#include "teensy_boot_layout.h"
#include "tb_flashwriter.h"
#include "tb_wdog.h"
#include <Arduino.h>
#include <QNEthernet.h>
#include <DalhalQnDriver.h> // Active(): the Ethernet hardware
#include <lwip/timeouts.h> // sys_check_timeouts
#include <lwip/stats.h>    // LWIP_STATS=1 (platformio.ini): what TCP did during the upload
#include <string.h>
#include <stdlib.h>

using namespace qindesign::network;

extern "C" const char DALHAL_RECOVERY_ID[];   // tr_main.cpp; both used here, so the linker keeps them in the image
extern "C" const char DALHAL_RECOVERY_DESC[];

namespace Http {

    namespace {
        EthernetServer server{80};

        constexpr uint32_t HEADER_TIMEOUT_MS = 5000;
        constexpr uint32_t BODY_TIMEOUT_MS = 10000;   // no data for this long: the upload is given up

        struct Request {
            char method[8];
            char path[64];
            int32_t contentLength;   // -1 = not given
        };

        void send(EthernetClient& c, const char* status, const char* type, const char* body, size_t len) {
            char head[160];
            const int n = snprintf(head, sizeof(head),
                                   "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n\r\n",
                                   status, type, (unsigned)len);
            c.write((const uint8_t*)head, (size_t)n);
            if (len) c.write((const uint8_t*)body, len);
            c.flush();
            c.stop();
        }
        void sendText(EthernetClient& c, const char* status, const char* text) { send(c, status, "text/plain", text, strlen(text)); }

        /** the request line and the headers; false on timeout / too long */
        bool readHead(EthernetClient& c, Request& r) {
            char line[256];
            uint32_t len = 0;
            bool first = true;
            r.method[0] = r.path[0] = '\0';
            r.contentLength = -1;
            uint32_t t0 = millis();
            while (c.connected() || c.available()) {
                tb_wdog_feed();
                const int ch = c.read();
                if (ch < 0) {
                    if (millis() - t0 > HEADER_TIMEOUT_MS) return false;
                    yield();
                    continue;
                }
                t0 = millis();
                if (ch == '\r') continue;
                if (ch != '\n') { if (len < sizeof(line) - 1) line[len++] = (char)ch; continue; }
                line[len] = '\0';
                if (len == 0) return !first; // the empty line: end of the headers
                if (first) {
                    first = false;
                    char* sp1 = strchr(line, ' ');
                    if (!sp1) return false;
                    *sp1 = '\0';
                    char* path = sp1 + 1;
                    char* sp2 = strchr(path, ' ');
                    if (sp2) *sp2 = '\0';
                    char* q = strchr(path, '?');
                    if (q) *q = '\0';
                    strncpy(r.method, line, sizeof(r.method) - 1); r.method[sizeof(r.method) - 1] = '\0';
                    strncpy(r.path, path, sizeof(r.path) - 1); r.path[sizeof(r.path) - 1] = '\0';
                } else if (strncasecmp(line, "Content-Length:", 15) == 0) {
                    r.contentLength = atol(line + 15);
                }
                len = 0;
            }
            return false;
        }

        const char* appText() {
            if (!Recovery::AppValid()) return "none";
            return Recovery::Why() == Recovery::Reason::AppFailed ? "failed (did not confirm)" : "valid";
        }

        void getInfo(EthernetClient& c) {
            char json[400];
            const int n = snprintf(json, sizeof(json),
                "{\"recovery\":\"%s\",\"id\":\"%s\",\"recoveryVersion\":\"%s\",\"recoveryDate\":\"%s %s\",\"reason\":\"%s\","
                "\"app\":\"%s\",\"hostname\":\"%s\",\"eth\":\"%s\",\"desc\":\"%s\"}",
                TB_BOARD, DALHAL_RECOVERY_ID, TR_VERSION, __DATE__, __TIME__, Recovery::ReasonText(), appText(), Recovery::Hostname(),
                DalhalQnDriver::Active(),
                DALHAL_RECOVERY_DESC + sizeof(TB_UPDATER_DESC) - 1);
            send(c, "200 OK", "application/json", json, (size_t)n);
        }

        const char PAGE[] = R"HTML(<!DOCTYPE html><html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>DALHAL recovery</title><style>body{font-family:sans-serif;margin:2em;max-width:40em}pre{background:#eee;padding:.5em;white-space:pre-wrap}button{margin:.3em 0}</style></head>
<body><h2>DALHAL recovery updater</h2><pre id="i">...</pre>
<p><input type="file" id="f" accept=".hex"><br><button onclick="up()">Upload firmware.hex</button>
<button onclick="boot()">Start the app</button></p><pre id="r"></pre>
<script>
const r=document.getElementById('r');
fetch('/info').then(x=>x.json()).then(j=>{document.getElementById('i').textContent=Object.entries(j).map(e=>e[0]+': '+e[1]).join('\n')});
async function up(){const f=document.getElementById('f').files[0];if(!f){r.textContent='choose the firmware.hex of the build';return}
r.textContent='uploading '+f.name+' ...';try{const x=await fetch('/update',{method:'POST',body:f});r.textContent=await x.text()}catch(e){r.textContent='failed: '+e}}
async function boot(){const x=await fetch('/boot',{method:'POST'});r.textContent=await x.text()}
</script></body></html>
)HTML";

        void postUpdate(EthernetClient& c, const Request& req) {
            if (req.contentLength == 0) { sendText(c, "400 Bad Request", "the body must be the firmware.hex\n"); return; }
            const uint32_t t0 = millis();
            Serial.printf("[recovery] upload, %d bytes HEX\r\n", (int)req.contentLength);
            TbFlashWriter::Begin(TB_APP_OFF, TB_APP_SIZE, TB_APP_ID);
            // the whole expected image erased before the body is read (a HEX line of 16 data bytes is 44-45
            // characters; more is erased when it comes): no erase stops the receive loop below
            if (req.contentLength > 0) TbFlashWriter::EraseAhead((uint32_t)req.contentLength / 44u * 16u + 4096u);
#if LWIP_STATS
            const uint32_t tcpRecv0 = lwip_stats.tcp.recv, tcpDrop0 = lwip_stats.tcp.drop, tcpXmit0 = lwip_stats.tcp.xmit;
            const uint32_t linkDrop0 = lwip_stats.link.drop, linkMemErr0 = lwip_stats.link.memerr;
            const uint32_t tcpChk0 = lwip_stats.tcp.chkerr, ipChk0 = lwip_stats.ip.chkerr, linkErr0 = lwip_stats.link.err;
#endif
            static uint8_t buf[16384]; // more than the receive buffer of a connection (TCP_WND): one read empties it
            uint32_t got = 0;
            uint32_t last = millis();
            // the next frames out of the receive ring after every read, lwIP's timers (delayed ACK) while nothing is
            // there. Pre-erase + 4 segment window (platformio.ini): no segment is lost, ~1.3 s for 760 KB HEX
            while (req.contentLength < 0 || got < (uint32_t)req.contentLength) {
                tb_wdog_feed();
                if (c.available() <= 0) {
                    Ethernet.loop();
                    sys_check_timeouts();
                    if (c.available() <= 0) {
                        if (!c.connected()) break;
                        if (millis() - last > BODY_TIMEOUT_MS) break;
                        continue;
                    }
                }
                const int n = c.read(buf, sizeof(buf));
                if (n <= 0) break;
                TbFlashWriter::Feed(buf, (size_t)n);
                got += (uint32_t)n;
                last = millis();
                Ethernet.loop();
            }
            if (req.contentLength >= 0 && got < (uint32_t)req.contentLength) {
                TbFlashWriter::Abort("upload cut off");
                Serial.printf("[recovery] upload cut off after %u bytes, connected %d, %u ms since data\r\n", (unsigned)got, (int)c.connected(), (unsigned)(millis() - last));
                sendText(c, "400 Bad Request", "upload cut off, the app area is empty: send it again\n");
                return;
            }
            if (!TbFlashWriter::End()) {
                char text[200];
                snprintf(text, sizeof(text), "update failed: %s (the app area is empty: send a DALHAL firmware.hex)\n", TbFlashWriter::Error());
                Serial.print(F("[recovery] ")); Serial.print(text);
                sendText(c, "400 Bad Request", text);
                return;
            }
            tb_write(tb_make(TB_TRIAL, 0)); // the new app has TB_TRIAL_MAX starts to confirm itself
            const uint32_t ms = millis() - t0;
            const uint32_t fus = TbFlashWriter::FlashMicros();
            char text[340];
            snprintf(text, sizeof(text), "OK %u bytes firmware, received in %u.%u s (flash erase+write %u.%u s)%s, restarting with the new firmware\n",
                     (unsigned)TbFlashWriter::ImageBytes(), (unsigned)(ms / 1000), (unsigned)(ms % 1000 / 100),
                     (unsigned)(fus / 1000000), (unsigned)(fus % 1000000 / 100000),
                     TbFlashWriter::SkippedBytes() ? " (the boot selector/updater part of the image skipped)" : "");
#if LWIP_STATS
            char stats[200];
            snprintf(stats, sizeof(stats), "tcp segments in %u, dropped %u (checksum %u, ip checksum %u), out %u; "
                     "link dropped %u, no memory %u, errors %u\n",
                     (unsigned)(lwip_stats.tcp.recv - tcpRecv0), (unsigned)(lwip_stats.tcp.drop - tcpDrop0),
                     (unsigned)(lwip_stats.tcp.chkerr - tcpChk0), (unsigned)(lwip_stats.ip.chkerr - ipChk0),
                     (unsigned)(lwip_stats.tcp.xmit - tcpXmit0), (unsigned)(lwip_stats.link.drop - linkDrop0),
                     (unsigned)(lwip_stats.link.memerr - linkMemErr0), (unsigned)(lwip_stats.link.err - linkErr0));
            strncat(text, stats, sizeof(text) - strlen(text) - 1);
#endif
            Serial.print(F("[recovery] ")); Serial.print(text);
            sendText(c, "200 OK", text);
            Recovery::RebootLater(300);
        }

        void postBoot(EthernetClient& c) {
            if (!Recovery::AppValid()) { sendText(c, "409 Conflict", "there is no valid app, upload one\n"); return; }
            tb_write(tb_make(TB_NONE, 0));
            sendText(c, "200 OK", "OK, the app starts now\n");
            Recovery::RebootLater(300);
        }

        void handle(EthernetClient& c) {
            Request req;
            if (!readHead(c, req)) { c.stop(); return; }
            Recovery::Activity();
            const bool get = strcmp(req.method, "GET") == 0, post = strcmp(req.method, "POST") == 0;
            if (get && strcmp(req.path, "/") == 0) send(c, "200 OK", "text/html", PAGE, sizeof(PAGE) - 1);
            else if (get && strcmp(req.path, "/info") == 0) getInfo(c);
            else if (post && strcmp(req.path, "/update") == 0) postUpdate(c, req);
            else if (post && strcmp(req.path, "/boot") == 0) postBoot(c);
            else sendText(c, "404 Not Found", "DALHAL recovery updater: GET / or /info, POST /update or /boot\n");
        }
    }

    void Begin() { server.begin(); }

    void Poll() {
        EthernetClient c = server.accept();
        if (c) handle(c);
    }
}

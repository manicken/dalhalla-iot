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

#include "rc_espota.h"
#include "rc_config.h"
#include "rc_update.h"

#include <cstdio>
#include <cstring>
#include <strings.h>
#include <fcntl.h>
#include "lwip/sockets.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_rom_md5.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace Recovery {
namespace EspOta {

    static constexpr uint16_t PORT = 3232;
    static constexpr int U_FLASH = 0, U_SPIFFS = 100, U_AUTH = 200;

    static int udpFd = -1;
    static bool waitAuth = false;
    static int cmd = 0;
    static uint16_t hostPort = 0;
    static uint32_t imageSize = 0;
    static char imageMd5[33] = "";
    static char nonce[33] = "";

    static void Md5Hex(const void* data, size_t len, char out[33]) {
        md5_context_t ctx;
        uint8_t d[16];
        esp_rom_md5_init(&ctx);
        esp_rom_md5_update(&ctx, static_cast<const uint8_t*>(data), len);
        esp_rom_md5_final(d, &ctx);
        for (int i = 0; i < 16; i++) snprintf(out + i * 2, 3, "%02x", d[i]);
    }

    static uint32_t NowMs() { return (uint32_t)(esp_timer_get_time() / 1000); }

    void Begin() {
        udpFd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (udpFd < 0) { printf("recovery: espota no socket\r\n"); return; }
        struct sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(PORT);
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(udpFd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
            printf("recovery: espota bind failed\r\n");
            close(udpFd);
            udpFd = -1;
            return;
        }
        fcntl(udpFd, F_SETFL, fcntl(udpFd, F_GETFL, 0) | O_NONBLOCK);
    }

    static void Reply(const struct sockaddr_in& to, const char* text) {
        sendto(udpFd, text, strlen(text), 0, reinterpret_cast<const struct sockaddr*>(&to), sizeof(to));
    }

    static void SendText(int fd, const char* text) { send(fd, text, strlen(text), 0); }

    static void Transfer(uint32_t hostIp) {
        waitAuth = false;
        if (!Update::Begin(cmd == U_SPIFFS ? Update::Target::FS : Update::Target::App, imageSize)) return;

        int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        struct sockaddr_in host = {};
        host.sin_family = AF_INET;
        host.sin_port = htons(hostPort);
        host.sin_addr.s_addr = hostIp;
        struct timeval tv = { 10, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one)); // the small answers go out at once (no Nagle)
        bool connected = false;
        for (int i = 0; i < 10 && fd >= 0 && !connected; i++) {
            connected = connect(fd, reinterpret_cast<struct sockaddr*>(&host), sizeof(host)) == 0;
            if (!connected) vTaskDelay(pdMS_TO_TICKS(100));
        }
        if (!connected) { if (fd >= 0) close(fd); Update::Abort(); printf("recovery: espota connect failed\r\n"); return; }

        md5_context_t md5;
        esp_rom_md5_init(&md5);
        static uint8_t buf[1460];
        uint32_t received = 0;
        while (received < imageSize) {
            uint32_t want = imageSize - received;
            if (want > sizeof(buf)) want = sizeof(buf);
            int r = recv(fd, buf, want, 0);
            if (r <= 0) { close(fd); Update::Abort(); printf("recovery: espota receive failed\r\n"); return; }
            // the answer first: espota.py sends the next 1 KB only after it, so it travels while the flash is
            // written. A failed write closes the connection, and the host sees the upload fail.
            char ack[12];
            snprintf(ack, sizeof(ack), "%d", r); // the host counts the acknowledged bytes, as arduino-esp32
            SendText(fd, ack);
            if (!Update::Write(buf, (size_t)r)) { close(fd); return; }
            esp_rom_md5_update(&md5, buf, (uint32_t)r);
            received += (uint32_t)r;
        }
        uint8_t d[16];
        char got[33];
        esp_rom_md5_final(d, &md5);
        for (int i = 0; i < 16; i++) snprintf(got + i * 2, 3, "%02x", d[i]);
        if (strcasecmp(got, imageMd5) != 0) {
            Update::Abort();
            SendText(fd, "MD5 Check Failed");
            close(fd);
            printf("recovery: espota MD5 mismatch\r\n");
            return;
        }
        if (!Update::End()) { SendText(fd, "Image Validation Failed"); close(fd); return; }
        SendText(fd, "OK");
        close(fd);
        if (cmd == U_FLASH) Update::RestartLater(300);
    }

    void Loop() {
        if (udpFd < 0) return;
        char b[128];
        struct sockaddr_in from = {};
        socklen_t fromLen = sizeof(from);
        int n = recvfrom(udpFd, b, sizeof(b) - 1, 0, reinterpret_cast<struct sockaddr*>(&from), &fromLen);
        if (n <= 0) return;
        b[n] = 0;
        Update::Touch();

        if (!waitAuth) {
            // invitation "<cmd> <host tcp port> <size> <md5>"
            int c = 0; unsigned port = 0; unsigned long size = 0; char md5[33] = "";
            if (sscanf(b, "%d %u %lu %32s", &c, &port, &size, md5) != 4 || (c != U_FLASH && c != U_SPIFFS)) return;
            cmd = c; hostPort = (uint16_t)port; imageSize = (uint32_t)size;
            strncpy(imageMd5, md5, sizeof(imageMd5) - 1);
            if (cfg.otaPw[0] == 0) { Reply(from, "OK"); Transfer(from.sin_addr.s_addr); return; }
            char seed[24];
            snprintf(seed, sizeof(seed), "%lu%lu", (unsigned long)esp_random(), (unsigned long)NowMs());
            Md5Hex(seed, strlen(seed), nonce);
            char msg[40];
            snprintf(msg, sizeof(msg), "AUTH %s", nonce);
            Reply(from, msg);
            waitAuth = true;
        } else {
            // "200 <cnonce> <response>", response = md5(md5(password) ":" nonce ":" cnonce)
            int c = 0; char cnonce[33] = "", response[33] = "";
            if (sscanf(b, "%d %32s %32s", &c, cnonce, response) != 3 || c != U_AUTH) return;
            char pwMd5[33], expected[33], text[100];
            Md5Hex(cfg.otaPw, strlen(cfg.otaPw), pwMd5);
            int len = snprintf(text, sizeof(text), "%s:%s:%s", pwMd5, nonce, cnonce);
            Md5Hex(text, (size_t)len, expected);
            if (strcasecmp(expected, response) != 0) { Reply(from, "Authentication Failed"); waitAuth = false; return; }
            Reply(from, "OK");
            Transfer(from.sin_addr.s_addr);
        }
    }
}
}

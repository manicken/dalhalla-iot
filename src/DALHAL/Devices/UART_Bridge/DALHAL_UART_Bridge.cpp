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

// UART_BRIDGE, see DALHAL_UART_Bridge.h

#include "DALHAL_UART_Bridge.h"

#if defined(DALHAL_BACKEND_ESPIDF)

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include <esp_http_server.h>
#include <lwip/sockets.h>

#include <HttpServer.h> // ports/esp-idf/HttpServer: the server on port 80
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include "DALHAL_UART_Bridge_JSON_Schema.h"

#define DALHAL_UART_BRIDGE_WS_PREFIX "/uart/"
#define DALHAL_UART_BRIDGE_RX_BUFFER 4096   // UART driver receive buffer: the loop may be busy for a while
#define DALHAL_UART_BRIDGE_TX_BUFFER 2048   // UART driver send buffer: a client write returns at once
#define DALHAL_UART_BRIDGE_CHUNK 512        // bytes per read / frame
#define DALHAL_UART_BRIDGE_MAX_WS_FRAME 8192 // a longer frame from a client is refused
#define DALHAL_UART_BRIDGE_ANSWER 256       // the longest answer of a text command

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase UART_Bridge::RegistryDefine = { Create, &JsonSchema::UART_Bridge::Root };

    Device* UART_Bridge::Create(DeviceCreateContext& context) { return new UART_Bridge(context); }

    // ---------------- the bridges and the WebSocket route (httpd task) ----------------

    namespace {
        std::mutex lock;                       // the list and the client lists of the bridges
        UART_Bridge* bridges = nullptr;        // the first bridge, linked by next
        bool routeAdded = false;               // "/uart/*" is added once (the server keeps its routes)

        /** removes value from arr (count used), the last one takes its place; returns true if it was there */
        bool removeFd(int* arr, uint8_t& count, int value) {
            for (uint32_t i = 0; i < count; i++) {
                if (arr[i] != value) continue;
                arr[i] = arr[--count];
                return true;
            }
            return false;
        }

        UART_Bridge* findByUid(const HAL_UID& uid) {
            for (UART_Bridge* b = bridges; b != nullptr; b = b->next) if (b->uid == uid) return b;
            return nullptr;
        }
        UART_Bridge* findByFd(int fd) {
            for (UART_Bridge* b = bridges; b != nullptr; b = b->next) {
                for (uint32_t i = 0; i < b->wsCount; i++) if (b->wsFds[i] == fd) return b;
            }
            return nullptr;
        }

        /** the session of a WebSocket client is closed (httpd task): no more data to it */
        void onSessionClosed(void* ctx) {
            const int fd = (int)(intptr_t)ctx;
            std::lock_guard<std::mutex> g(lock);
            for (UART_Bridge* b = bridges; b != nullptr; b = b->next) removeFd(b->wsFds, b->wsCount, fd);
        }

        esp_err_t sendText(httpd_req_t* req, char* text, size_t len) {
            httpd_ws_frame_t frame = {};
            frame.final = true;
            frame.type = HTTPD_WS_TYPE_TEXT;
            frame.payload = reinterpret_cast<uint8_t*>(text);
            frame.len = len;
            return httpd_ws_send_frame(req, &frame);
        }

        esp_err_t wsHandler(httpd_req_t* req) {
            const int fd = httpd_req_to_sockfd(req);
            if (req->method == HTTP_GET) {
                // the handshake: /uart/<uid>[?...]
                const char* uidStart = req->uri + sizeof(DALHAL_UART_BRIDGE_WS_PREFIX) - 1;
                const size_t uidLen = strcspn(uidStart, "?");
                if (uidLen == 0 || uidLen > HAL_UID::Size) return ESP_FAIL; // closes the connection
                std::lock_guard<std::mutex> g(lock);
                UART_Bridge* b = findByUid(encodeUID(uidStart, (uint32_t)uidLen));
                if (b == nullptr || !b->wsEnabled || b->uart == nullptr) return ESP_FAIL;
                if (b->ClientCount() >= b->maxClients) {
                    char uid[HAL_UID::Size + 1];
                    b->UidCStr(uid);
                    GlobalLogger.Warn(F("UART_BRIDGE - too many clients, WebSocket refused: "), uid);
                    return ESP_FAIL;
                }
                b->wsFds[b->wsCount++] = fd;
                // the session context only marks the fd: onSessionClosed removes it when the client goes
                req->sess_ctx = (void*)(intptr_t)fd;
                req->free_ctx = onSessionClosed;
                return ESP_OK;
            }

            httpd_ws_frame_t frame = {};
            esp_err_t err = httpd_ws_recv_frame(req, &frame, 0); // the length only
            if (err != ESP_OK) return err;
            if (frame.len > DALHAL_UART_BRIDGE_MAX_WS_FRAME) return ESP_FAIL; // closes the client
            if (frame.len == 0) return ESP_OK;
            char* data = static_cast<char*>(malloc(frame.len + 1)); // + 1: a text command is ended with '\0'
            if (data == nullptr) return ESP_FAIL;
            frame.payload = reinterpret_cast<uint8_t*>(data);
            err = httpd_ws_recv_frame(req, &frame, frame.len);
            if (err != ESP_OK) { free(data); return err; }

            char answer[DALHAL_UART_BRIDGE_ANSWER];
            size_t answerLen = 0;
            {
                std::lock_guard<std::mutex> g(lock); // the bridge can not be deleted meanwhile
                UART_Bridge* b = findByFd(fd);
                if (b == nullptr || b->uart == nullptr) { free(data); return ESP_FAIL; }
                if (frame.type == HTTPD_WS_TYPE_BINARY) {
                    // raw data to the UART (the driver send buffer takes it, waits only when it is full)
                    b->toUart += b->uart->Write(reinterpret_cast<const uint8_t*>(data), frame.len);
                } else if (frame.type == HTTPD_WS_TYPE_TEXT) {
                    answerLen = b->Command(data, frame.len, answer, sizeof(answer));
                }
            }
            free(data);
            return (answerLen > 0) ? sendText(req, answer, answerLen) : ESP_OK;
        }

        void addRoute() {
            if (routeAdded) return;
            if (!HttpServer::Start()) return;
            routeAdded = HttpServer::On(DALHAL_UART_BRIDGE_WS_PREFIX "*", HTTP_GET, wsHandler, /*websocket*/ true);
            if (!routeAdded) GlobalLogger.Error(F("UART_BRIDGE - the WebSocket route could not be added"));
        }

        void setNonBlocking(int sock) {
            const int flags = fcntl(sock, F_GETFL, 0);
            fcntl(sock, F_SETFL, flags | O_NONBLOCK);
        }

        /** snprintf returns the length it wanted: the length actually written */
        size_t clampLen(int n, size_t size) {
            if (n < 0 || size == 0) return 0;
            return ((size_t)n < size) ? (size_t)n : size - 1;
        }
    }

    // ---------------- the device ----------------

    UART_Bridge::UART_Bridge(DeviceCreateContext& context) : Device(context.deviceType) {
        JsonSchema::UART_Bridge::Extractors::Apply(context, this); // the cfg values (DALHAL_UART_Bridge_JSON_Schema.cpp)
        start();
    }

    void UART_Bridge::UidCStr(char* out) const {
        memcpy(out, uid.str, HAL_UID::Size);
        out[HAL_UID::Size] = '\0';
    }

    void UART_Bridge::start() {
        char uidCStr[HAL_UID::Size + 1];
        UidCStr(uidCStr);
        uart = Drivers::UART_Port::Open(uartPort, rxPin, txPin, cfgBaud, DALHAL_UART_BRIDGE_RX_BUFFER, DALHAL_UART_BRIDGE_TX_BUFFER);
        if (uart == nullptr) { GlobalLogger.Error(F("UART_BRIDGE - no UART port (see the log), not started: "), uidCStr); return; }

        if (tcpPort != 0) {
            listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            int yes = 1;
            setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
            sockaddr_in addr = {};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(tcpPort);
            addr.sin_addr.s_addr = htonl(INADDR_ANY); // every link (WiFi, Ethernet), also one that comes up later
            if (listenSock < 0 || bind(listenSock, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(listenSock, 2) != 0) {
                GlobalLogger.Error(F("UART_BRIDGE - the TCP port could not be opened: "), uidCStr);
                if (listenSock >= 0) close(listenSock);
                listenSock = -1;
            } else {
                setNonBlocking(listenSock);
            }
        }
        {
            std::lock_guard<std::mutex> g(lock);
            next = bridges;
            bridges = this;
        }
        if (wsEnabled) addRoute();
    }

    UART_Bridge::~UART_Bridge() {
        int ws[DALHAL_UART_BRIDGE_MAX_CLIENTS];
        uint32_t wsN;
        {
            std::lock_guard<std::mutex> g(lock); // waits for a WebSocket handler that uses this bridge
            for (UART_Bridge** p = &bridges; *p != nullptr; p = &(*p)->next) {
                if (*p == this) { *p = next; break; }
            }
            wsN = wsCount;
            memcpy(ws, wsFds, wsN * sizeof(int));
            wsCount = 0;
        }
        // the WebSocket clients are disconnected (their session ends, onSessionClosed finds no bridge)
        if (httpd_handle_t server = HttpServer::Handle()) {
            for (uint32_t i = 0; i < wsN; i++) httpd_sess_trigger_close(server, ws[i]);
        }
        for (uint32_t i = 0; i < tcpCount; i++) close(tcpFds[i]);
        tcpCount = 0;
        if (listenSock >= 0) close(listenSock);
        delete uart; // waits until sent, the pins become inputs
    }

    void UART_Bridge::closeTcp(uint32_t index) {
        close(tcpFds[index]);
        tcpFds[index] = tcpFds[--tcpCount]; // the last one takes its place
    }

    void UART_Bridge::tcpAccept() {
        if (listenSock < 0) return;
        const int s = accept(listenSock, nullptr, nullptr);
        if (s < 0) return; // none waiting (EAGAIN)
        bool full;
        {
            std::lock_guard<std::mutex> g(lock);
            full = ClientCount() >= maxClients;
            if (!full) tcpFds[tcpCount++] = s;
        }
        if (full) {
            char uidCStr[HAL_UID::Size + 1];
            UidCStr(uidCStr);
            GlobalLogger.Warn(F("UART_BRIDGE - too many clients, TCP refused: "), uidCStr);
            close(s);
            return;
        }
        setNonBlocking(s);
        int yes = 1;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes)); // small writes (a terminal) go at once
    }

    void UART_Bridge::tcpReceive() {
        uint8_t buf[DALHAL_UART_BRIDGE_CHUNK];
        for (uint32_t i = 0; i < tcpCount;) {
            const int n = recv(tcpFds[i], buf, sizeof(buf), MSG_DONTWAIT);
            if (n > 0) {
                toUart += uart->Write(buf, (size_t)n);
                i++;
            } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
                std::lock_guard<std::mutex> g(lock);
                closeTcp(i); // closed by the client, or broken (the last one is now at i)
            } else {
                i++;
            }
        }
    }

    void UART_Bridge::uartToClients() {
        uint8_t buf[DALHAL_UART_BRIDGE_CHUNK];
        for (int round = 0; round < 8; round++) { // at most 4 KB per loop, the rest waits in the driver buffer
            const size_t n = uart->Read(buf, sizeof(buf));
            if (n == 0) return;
            toNet += n;
            for (uint32_t i = 0; i < tcpCount;) {
                const int sent = send(tcpFds[i], buf, n, MSG_DONTWAIT);
                if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                    std::lock_guard<std::mutex> g(lock);
                    closeTcp(i);
                    continue;
                }
                if (sent < (int)n) dropped += n - (sent < 0 ? 0 : sent); // the client is slower than the UART
                i++;
            }
            int ws[DALHAL_UART_BRIDGE_MAX_CLIENTS];
            uint32_t wsN;
            {
                std::lock_guard<std::mutex> g(lock);
                wsN = wsCount;
                memcpy(ws, wsFds, wsN * sizeof(int));
            }
            httpd_handle_t server = HttpServer::Handle();
            for (uint32_t i = 0; i < wsN; i++) {
                if (server == nullptr || httpd_ws_get_fd_info(server, ws[i]) != HTTPD_WS_CLIENT_WEBSOCKET) continue;
                httpd_ws_frame_t frame = {};
                frame.final = true;
                frame.type = HTTPD_WS_TYPE_BINARY;
                frame.payload = buf;
                frame.len = n;
                if (httpd_ws_send_data(server, ws[i], &frame) != ESP_OK) dropped += n; // queued to the httpd task
            }
        }
    }

    void UART_Bridge::loop() {
        if (uart == nullptr) return;
        tcpAccept();
        tcpReceive();
        uartToClients();
    }

    size_t UART_Bridge::StatusJson(char* out, size_t outSize) const {
        char uidCStr[HAL_UID::Size + 1];
        UidCStr(uidCStr);
        const int n = snprintf(out, outSize,
            "{\"uid\":\"%s\",\"baud\":%lu,\"tcpPort\":%u,\"tcp\":%u,\"ws\":%u,\"toUart\":%lu,\"toNet\":%lu,\"dropped\":%lu}",
            uidCStr, (unsigned long)(uart ? uart->Baud() : 0), (unsigned)tcpPort, (unsigned)tcpCount, (unsigned)wsCount,
            (unsigned long)toUart, (unsigned long)toNet, (unsigned long)dropped);
        return clampLen(n, outSize);
    }

    size_t UART_Bridge::Command(char* cmd, size_t len, char* out, size_t outSize) {
        while (len > 0 && (cmd[len - 1] == '\n' || cmd[len - 1] == '\r' || cmd[len - 1] == ' ')) len--;
        cmd[len] = '\0';
        const char* answer;
        if (strcmp(cmd, "status") == 0) return StatusJson(out, outSize);
        if (strcmp(cmd, "discard") == 0) {
            uart->DiscardInput();
            answer = "{\"ok\":\"discarded\"}";
        } else if (strncmp(cmd, "baud ", 5) == 0) {
            const unsigned long baud = strtoul(cmd + 5, nullptr, 10);
            if (baud >= 300 && baud <= 5000000 && uart->SetBaud((uint32_t)baud)) return StatusJson(out, outSize); // until a restart / cfg reload
            answer = "{\"error\":\"baud not set (300..5000000)\"}";
        } else if (strcmp(cmd, "help") == 0) {
            answer = "{\"commands\":[\"status\",\"baud <n> (until restart/cfg reload)\",\"discard\",\"help\"],"
                     "\"data\":\"binary frames, both ways\"}";
        } else {
            answer = "{\"error\":\"unknown command, try help\"}";
        }
        return clampLen(snprintf(out, outSize, "%s", answer), outSize);
    }

    void UART_Bridge::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        std::lock_guard<std::mutex> g(lock);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("baud"), uart ? uart->Baud() : (uint32_t)0);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("tcpPort"), (uint32_t)tcpPort);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("tcpClients"), (uint32_t)tcpCount);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("wsClients"), (uint32_t)wsCount);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("toUart"), toUart);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("toNet"), toNet);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("dropped"), dropped);
        if (wsEnabled) {
            char path[sizeof(DALHAL_UART_BRIDGE_WS_PREFIX) + HAL_UID::Size];
            memcpy(path, DALHAL_UART_BRIDGE_WS_PREFIX, sizeof(DALHAL_UART_BRIDGE_WS_PREFIX) - 1);
            UidCStr(path + sizeof(DALHAL_UART_BRIDGE_WS_PREFIX) - 1);
            sbs.write_json_value_separator(); sbs.write_jsonString(F("ws"), path);
        }
        sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), uart ? F("running") : F("error"));
    }
}

#endif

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

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include <esp_http_server.h>
#include <lwip/sockets.h>

#include <HttpServer.h> // ports/esp-idf/HttpServer: the server on port 80
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <DALHAL/Core/Manager/DALHAL_GPIO_Manager.h>
#include <DALHAL/Core/JsonConfig/Types/Base/DALHAL_JSON_Schema_TypeBase.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_UInt.h>
#include <DALHAL/Core/JsonConfig/Types/Primitives/DALHAL_JSON_Schema_Bool.h>
#include <DALHAL/Core/JsonConfig/Types/Logical/DALHAL_JSON_Schema_HardwarePin.h>
#include <DALHAL/Core/JsonConfig/Types/Root/DALHAL_JSON_Schema_JsonObjectSchema.h>
#include <DALHAL/Core/JsonConfig/CommonSchemas/DALHAL_CommonSchemas_Base.h>

#define DALHAL_UART_BRIDGE_WS_PREFIX "/uart/"
#define DALHAL_UART_BRIDGE_RX_BUFFER 4096   // UART driver receive buffer: the loop may be busy for a while
#define DALHAL_UART_BRIDGE_TX_BUFFER 2048   // UART driver send buffer: a client write returns at once
#define DALHAL_UART_BRIDGE_CHUNK 512        // bytes per read / frame
#define DALHAL_UART_BRIDGE_MAX_WS_FRAME 8192 // a longer frame from a client is refused

namespace DALHAL {

    namespace JsonSchema {
        namespace UART_Bridge {
            constexpr SchemaHardwarePin rxpinField = {"rxpin", FieldPolicy::Required, (GPIO_manager::PinFunc::UART | GPIO_manager::PinFunc::IN)};
            constexpr SchemaHardwarePin txpinField = {"txpin", FieldPolicy::Required, (GPIO_manager::PinFunc::UART | GPIO_manager::PinFunc::OUT)};
            constexpr SchemaUInt uartField = {"uart", FieldPolicy::Optional, (uint32_t)0, (uint32_t)(DALHAL_UART_PORT_COUNT - 1), (uint32_t)DALHAL_UART_DEFAULT_PORT};
            constexpr SchemaUInt baudField = {"baud", FieldPolicy::Optional, (uint32_t)300, (uint32_t)5000000, (uint32_t)115200};
            constexpr SchemaUInt tcpPortField = {"tcpPort", FieldPolicy::Optional, (uint32_t)0, (uint32_t)65535, (uint32_t)0}; // 0 = no TCP
            constexpr SchemaBool wsField = {"ws", FieldPolicy::Optional, true};
            constexpr SchemaUInt maxClientsField = {"maxClients", FieldPolicy::Optional, (uint32_t)1, (uint32_t)8, (uint32_t)4};

            constexpr const SchemaTypeBase* fields[] = {
                &CommonBase::disabled_type_uidreq_note_group,
                &uartField, &rxpinField, &txpinField, &baudField, &tcpPortField, &wsField, &maxClientsField,
                nullptr,
            };
            constexpr JsonObjectSchema Root = {"UART_BRIDGE", fields, nullptr, nullptr, EmptyPolicy::Warn, UnknownFieldPolicy::Warn};
        }
    }

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase UART_Bridge::RegistryDefine = { Create, &JsonSchema::UART_Bridge::Root };

    Device* UART_Bridge::Create(DeviceCreateContext& context) { return new UART_Bridge(context); }

    // ---------------- the bridges and the WebSocket route (httpd task) ----------------

    namespace {
        std::mutex lock;                       // the list and the client lists of the bridges
        std::vector<UART_Bridge*> bridges;
        bool routeAdded = false;               // "/uart/*" is added once (the server keeps its routes)

        UART_Bridge* findByUid(const std::string& uid) {
            for (UART_Bridge* b : bridges) if (b->uidStr == uid) return b;
            return nullptr;
        }
        UART_Bridge* findByFd(int fd) {
            for (UART_Bridge* b : bridges) {
                if (std::find(b->wsClients.begin(), b->wsClients.end(), fd) != b->wsClients.end()) return b;
            }
            return nullptr;
        }

        /** the session of a WebSocket client is closed (httpd task): no more data to it */
        void onSessionClosed(void* ctx) {
            const int fd = (int)(intptr_t)ctx;
            std::lock_guard<std::mutex> g(lock);
            for (UART_Bridge* b : bridges) {
                b->wsClients.erase(std::remove(b->wsClients.begin(), b->wsClients.end(), fd), b->wsClients.end());
            }
        }

        esp_err_t sendText(httpd_req_t* req, const std::string& text) {
            httpd_ws_frame_t frame = {};
            frame.final = true;
            frame.type = HTTPD_WS_TYPE_TEXT;
            frame.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(text.data()));
            frame.len = text.size();
            return httpd_ws_send_frame(req, &frame);
        }

        esp_err_t wsHandler(httpd_req_t* req) {
            const int fd = httpd_req_to_sockfd(req);
            if (req->method == HTTP_GET) {
                // the handshake: /uart/<uid>[?...]
                std::string uid(req->uri + sizeof(DALHAL_UART_BRIDGE_WS_PREFIX) - 1);
                const size_t q = uid.find('?');
                if (q != std::string::npos) uid.resize(q);
                std::lock_guard<std::mutex> g(lock);
                UART_Bridge* b = findByUid(uid);
                if (b == nullptr || !b->wsEnabled || b->uart == nullptr) return ESP_FAIL; // closes the connection
                if (b->ClientCount() >= b->maxClients) {
                    GlobalLogger.Warn(F("UART_BRIDGE - too many clients, WebSocket refused: "), uid.c_str());
                    return ESP_FAIL;
                }
                b->wsClients.push_back(fd);
                // the session context only marks the fd: onSessionClosed removes it when the client goes
                req->sess_ctx = (void*)(intptr_t)fd;
                req->free_ctx = onSessionClosed;
                return ESP_OK;
            }

            httpd_ws_frame_t frame = {};
            esp_err_t err = httpd_ws_recv_frame(req, &frame, 0); // the length only
            if (err != ESP_OK) return err;
            if (frame.len > DALHAL_UART_BRIDGE_MAX_WS_FRAME) return ESP_FAIL; // closes the client
            std::string data(frame.len, '\0');
            if (frame.len > 0) {
                frame.payload = reinterpret_cast<uint8_t*>(&data[0]);
                err = httpd_ws_recv_frame(req, &frame, frame.len);
                if (err != ESP_OK) return err;
            }
            std::string answer;
            {
                std::lock_guard<std::mutex> g(lock); // the bridge can not be deleted meanwhile
                UART_Bridge* b = findByFd(fd);
                if (b == nullptr || b->uart == nullptr) return ESP_FAIL;
                if (frame.type == HTTPD_WS_TYPE_BINARY) {
                    // raw data to the UART (the driver send buffer takes it, waits only when it is full)
                    b->toUart += b->uart->Write(reinterpret_cast<const uint8_t*>(data.data()), data.size());
                    return ESP_OK;
                }
                if (frame.type != HTTPD_WS_TYPE_TEXT) return ESP_OK;
                answer = b->Command(data);
            }
            return sendText(req, answer);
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
    }

    // ---------------- the device ----------------

    UART_Bridge::UART_Bridge(DeviceCreateContext& context) : Device(context.deviceType) {
        const JsonVariant& j = *context.jsonObjItem;
        const char* uidCStr = JsonSchema::CommonBase::uidFieldRequired.ExtractFrom(j);
        uid = encodeUID(uidCStr);
        uidStr = uidCStr ? uidCStr : "";
        const int port = (int)JsonSchema::UART_Bridge::uartField.ExtractFrom(j);
        const uint8_t rx = (uint8_t)JsonSchema::UART_Bridge::rxpinField.ExtractFrom(j);
        const uint8_t tx = (uint8_t)JsonSchema::UART_Bridge::txpinField.ExtractFrom(j);
        cfgBaud = JsonSchema::UART_Bridge::baudField.ExtractFrom(j);
        tcpPort = (uint16_t)JsonSchema::UART_Bridge::tcpPortField.ExtractFrom(j);
        wsEnabled = JsonSchema::UART_Bridge::wsField.ExtractFrom(j);
        maxClients = (uint8_t)JsonSchema::UART_Bridge::maxClientsField.ExtractFrom(j);

        uart = Drivers::UART_Port::Open(port, rx, tx, cfgBaud, DALHAL_UART_BRIDGE_RX_BUFFER, DALHAL_UART_BRIDGE_TX_BUFFER);
        if (uart == nullptr) { GlobalLogger.Error(F("UART_BRIDGE - no UART port (see the log), not started: "), uidStr.c_str()); return; }

        if (tcpPort != 0) {
            listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            int yes = 1;
            setsockopt(listenSock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
            sockaddr_in addr = {};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(tcpPort);
            addr.sin_addr.s_addr = htonl(INADDR_ANY); // every link (WiFi, Ethernet), also one that comes up later
            if (listenSock < 0 || bind(listenSock, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(listenSock, 2) != 0) {
                GlobalLogger.Error(F("UART_BRIDGE - the TCP port could not be opened: "), std::to_string(tcpPort).c_str());
                if (listenSock >= 0) close(listenSock);
                listenSock = -1;
            } else {
                setNonBlocking(listenSock);
            }
        }
        {
            std::lock_guard<std::mutex> g(lock);
            bridges.push_back(this);
        }
        if (wsEnabled) addRoute();
    }

    UART_Bridge::~UART_Bridge() {
        std::vector<int> ws;
        {
            std::lock_guard<std::mutex> g(lock); // waits for a WebSocket handler that uses this bridge
            bridges.erase(std::remove(bridges.begin(), bridges.end(), this), bridges.end());
            ws.swap(wsClients);
        }
        // the WebSocket clients are disconnected (their session ends, onSessionClosed finds no bridge)
        if (httpd_handle_t server = HttpServer::Handle()) {
            for (int fd : ws) httpd_sess_trigger_close(server, fd);
        }
        for (int s : tcpClients) close(s);
        tcpClients.clear();
        if (listenSock >= 0) close(listenSock);
        delete uart; // waits until sent, the pins become inputs
    }

    void UART_Bridge::closeTcp(size_t index) {
        close(tcpClients[index]);
        tcpClients.erase(tcpClients.begin() + index);
    }

    void UART_Bridge::tcpAccept() {
        if (listenSock < 0) return;
        const int s = accept(listenSock, nullptr, nullptr);
        if (s < 0) return; // none waiting (EAGAIN)
        bool full;
        {
            std::lock_guard<std::mutex> g(lock);
            full = ClientCount() >= maxClients;
            if (!full) tcpClients.push_back(s);
        }
        if (full) {
            GlobalLogger.Warn(F("UART_BRIDGE - too many clients, TCP refused: "), uidStr.c_str());
            close(s);
            return;
        }
        setNonBlocking(s);
        int yes = 1;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes)); // small writes (a terminal) go at once
    }

    void UART_Bridge::tcpReceive() {
        uint8_t buf[DALHAL_UART_BRIDGE_CHUNK];
        for (size_t i = 0; i < tcpClients.size();) {
            const int n = recv(tcpClients[i], buf, sizeof(buf), MSG_DONTWAIT);
            if (n > 0) {
                toUart += uart->Write(buf, (size_t)n);
                i++;
            } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
                std::lock_guard<std::mutex> g(lock);
                closeTcp(i); // closed by the client, or broken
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
            for (size_t i = 0; i < tcpClients.size();) {
                const int sent = send(tcpClients[i], buf, n, MSG_DONTWAIT);
                if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                    std::lock_guard<std::mutex> g(lock);
                    closeTcp(i);
                    continue;
                }
                if (sent < (int)n) dropped += n - (sent < 0 ? 0 : sent); // the client is slower than the UART
                i++;
            }
            std::vector<int> ws;
            {
                std::lock_guard<std::mutex> g(lock);
                ws = wsClients;
            }
            httpd_handle_t server = HttpServer::Handle();
            for (int fd : ws) {
                if (server == nullptr || httpd_ws_get_fd_info(server, fd) != HTTPD_WS_CLIENT_WEBSOCKET) continue;
                httpd_ws_frame_t frame = {};
                frame.final = true;
                frame.type = HTTPD_WS_TYPE_BINARY;
                frame.payload = buf;
                frame.len = n;
                if (httpd_ws_send_data(server, fd, &frame) != ESP_OK) dropped += n; // queued to the httpd task
            }
        }
    }

    void UART_Bridge::loop() {
        if (uart == nullptr) return;
        tcpAccept();
        tcpReceive();
        uartToClients();
    }

    std::string UART_Bridge::StatusJson() const {
        std::string s = "{\"uid\":\"" + uidStr + "\"";
        s += ",\"baud\":" + std::to_string(uart ? uart->Baud() : 0);
        s += ",\"tcpPort\":" + std::to_string(tcpPort);
        s += ",\"tcp\":" + std::to_string(tcpClients.size());
        s += ",\"ws\":" + std::to_string(wsClients.size());
        s += ",\"toUart\":" + std::to_string(toUart);
        s += ",\"toNet\":" + std::to_string(toNet);
        s += ",\"dropped\":" + std::to_string(dropped) + "}";
        return s;
    }

    std::string UART_Bridge::Command(const std::string& cmdIn) {
        std::string cmd = cmdIn;
        while (!cmd.empty() && (cmd.back() == '\n' || cmd.back() == '\r' || cmd.back() == ' ')) cmd.pop_back();
        if (cmd == "status") return StatusJson();
        if (cmd == "discard") {
            uart->DiscardInput();
            return "{\"ok\":\"discarded\"}";
        }
        if (cmd.compare(0, 5, "baud ") == 0) {
            const unsigned long baud = strtoul(cmd.c_str() + 5, nullptr, 10);
            if (baud < 300 || baud > 5000000 || !uart->SetBaud((uint32_t)baud)) {
                return "{\"error\":\"baud " + cmd.substr(5) + " not set (300..5000000)\"}";
            }
            return StatusJson(); // until a restart / cfg reload
        }
        if (cmd == "help") {
            return "{\"commands\":[\"status\",\"baud <n> (until restart/cfg reload)\",\"discard\",\"help\"],"
                   "\"data\":\"binary frames, both ways\"}";
        }
        return "{\"error\":\"unknown command, try help\"}";
    }

    void UART_Bridge::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        std::lock_guard<std::mutex> g(lock);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("baud"), uart ? uart->Baud() : (uint32_t)0);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("tcpPort"), (uint32_t)tcpPort);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("tcpClients"), (uint32_t)tcpClients.size());
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("wsClients"), (uint32_t)wsClients.size());
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("toUart"), toUart);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("toNet"), toNet);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("dropped"), dropped);
        if (wsEnabled) {
            sbs.write_json_value_separator();
            const std::string path = DALHAL_UART_BRIDGE_WS_PREFIX + uidStr;
            sbs.write_jsonString(F("ws"), path.c_str());
        }
        sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), uart ? F("running") : F("error"));
    }
}

#endif

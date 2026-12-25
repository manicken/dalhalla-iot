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

// Teensy 4: the same as ports/esp-idf/HTTPClient (keep the two alike), on Network::TcpClient (QNEthernet's
// EthernetClient, lwIP) instead of Network::TcpClient. The subset of the Arduino HTTPClient that DALHAL uses (ThingSpeak,
// REST). Blocking, one request at a time, as the Arduino one.
// HTTP/1.0 requests: the server closes the connection after the response and never answers chunked, so the
// body is everything after the headers. Only http:// (no TLS, as the Arduino Network::TcpClient variant used before).
#pragma once

#include <Arduino.h>
#include <System/Network/Network.h> // Network::TcpClient
#include <string>

#define HTTP_CODE_OK 200
#define HTTPC_ERROR_CONNECTION_REFUSED (-1)
#define HTTPC_ERROR_SEND_PAYLOAD_FAILED (-3)
#define HTTPC_ERROR_NOT_CONNECTED (-4)
#define HTTPC_ERROR_NO_HTTP_SERVER (-7)
#define HTTPC_ERROR_READ_TIMEOUT (-11)

class HTTPClient {
public:
    HTTPClient() = default;
    ~HTTPClient() { end(); }
    HTTPClient(const HTTPClient&) = delete;
    HTTPClient& operator=(const HTTPClient&) = delete;

    bool begin(const char* url) { return begin(ownClient_, url); }
    bool begin(const String& url) { return begin(ownClient_, url.c_str()); }
    bool begin(Network::TcpClient& client, const char* url);
    bool begin(Network::TcpClient& client, const String& url) { return begin(client, url.c_str()); }
    void end();

    void setTimeout(uint16_t timeoutMs) { timeoutMs_ = timeoutMs; }
    void addHeader(const String& name, const String& value);

    /** returns the HTTP status code (> 0) or a negative HTTPC_ERROR_* */
    int GET();
    int POST(const String& payload);
    int POST(const uint8_t* payload, size_t size);

    /** the response body of the last request (at most MAX_BODY bytes) */
    String getString() const { return String(body_.c_str()); }
    int getSize() const { return (int)body_.length(); }

    static constexpr size_t MAX_BODY = 4096;

private:
    int request(const char* method, const uint8_t* payload, size_t size);

    Network::TcpClient ownClient_;
    Network::TcpClient* client_ = nullptr;
    std::string host_;
    uint16_t port_ = 80;
    std::string path_;
    std::string headers_; // extra request header lines, "Name: value\r\n"
    std::string body_;
    uint16_t timeoutMs_ = 5000;
};

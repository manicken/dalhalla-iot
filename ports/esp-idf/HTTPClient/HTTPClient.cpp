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

#include "HTTPClient.h"
#include <cstring>
#include <cstdlib>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

bool HTTPClient::begin(WiFiClient& client, const char* url) {
    end();
    if (url == nullptr || strncmp(url, "http://", 7) != 0) return false; // no TLS, see HTTPClient.h
    const char* hostStart = url + 7;
    const char* pathStart = strchr(hostStart, '/');
    if (pathStart == nullptr) pathStart = hostStart + strlen(hostStart);
    const char* colon = (const char*)memchr(hostStart, ':', (size_t)(pathStart - hostStart));
    const char* hostEnd = colon ? colon : pathStart;
    if (hostEnd == hostStart) return false;
    host_.assign(hostStart, (size_t)(hostEnd - hostStart));
    port_ = 80;
    if (colon) {
        long port = strtol(colon + 1, nullptr, 10);
        if (port <= 0 || port > 65535) return false;
        port_ = (uint16_t)port;
    }
    path_ = (*pathStart == '\0') ? "/" : pathStart;
    client_ = &client;
    return true;
}

void HTTPClient::end() {
    if (client_) client_->stop();
    client_ = nullptr;
    host_.clear();
    path_.clear();
    headers_.clear();
}

void HTTPClient::addHeader(const String& name, const String& value) {
    headers_ += name.c_str();
    headers_ += ": ";
    headers_ += value.c_str();
    headers_ += "\r\n";
}

int HTTPClient::GET() { return request("GET", nullptr, 0); }
int HTTPClient::POST(const String& payload) { return request("POST", (const uint8_t*)payload.c_str(), payload.length()); }
int HTTPClient::POST(const uint8_t* payload, size_t size) { return request("POST", payload, size); }

int HTTPClient::request(const char* method, const uint8_t* payload, size_t size) {
    body_.clear();
    if (client_ == nullptr) return HTTPC_ERROR_NOT_CONNECTED;
    WiFiClient& c = *client_;
    c.setTimeout(timeoutMs_);
    if (!c.connect(host_.c_str(), port_)) return HTTPC_ERROR_CONNECTION_REFUSED;

    std::string req;
    req.reserve(path_.length() + host_.length() + headers_.length() + 96);
    req += method; req += ' '; req += path_; req += " HTTP/1.0\r\nHost: "; req += host_;
    if (port_ != 80) { req += ':'; req += std::to_string(port_); }
    req += "\r\nConnection: close\r\n";
    req += headers_;
    if (payload != nullptr || strcmp(method, "POST") == 0) { req += "Content-Length: "; req += std::to_string(size); req += "\r\n"; }
    req += "\r\n";
    if (c.write((const uint8_t*)req.data(), req.length()) != req.length() ||
        (size > 0 && c.write(payload, size) != size)) {
        c.stop();
        return HTTPC_ERROR_SEND_PAYLOAD_FAILED;
    }

    // read until the server closes the connection (HTTP/1.0), the headers are dropped as they arrive
    std::string head;          // the header part, until the empty line
    bool inBody = false;
    uint32_t lastData = millis();
    uint8_t buf[256];
    while (true) {
        int avail = c.available();
        if (avail > 0) {
            int n = c.read(buf, sizeof(buf));
            if (n <= 0) break;
            lastData = millis();
            size_t i = 0;
            if (!inBody) {
                for (; i < (size_t)n; i++) {
                    head += (char)buf[i];
                    if (head.length() >= 4 && head.compare(head.length() - 4, 4, "\r\n\r\n") == 0) { inBody = true; i++; break; }
                    if (head.length() > 2048) { c.stop(); return HTTPC_ERROR_NO_HTTP_SERVER; } // headers too long
                }
            }
            if (inBody && i < (size_t)n) {
                size_t room = MAX_BODY - body_.length();
                size_t take = ((size_t)n - i < room) ? (size_t)n - i : room;
                body_.append((const char*)buf + i, take);
            }
            continue;
        }
        if (!c.connected()) break;                    // the server closed the connection: done
        if (millis() - lastData >= timeoutMs_) {      // nothing for timeoutMs
            if (!inBody) { c.stop(); return HTTPC_ERROR_READ_TIMEOUT; }
            break; // the headers are complete: keep the status code and the body read so far
        }
        vTaskDelay(1);
    }
    c.stop();

    // status line: "HTTP/1.x 200 OK"
    if (head.compare(0, 5, "HTTP/") != 0) return HTTPC_ERROR_NO_HTTP_SERVER;
    size_t sp = head.find(' ');
    if (sp == std::string::npos) return HTTPC_ERROR_NO_HTTP_SERVER;
    int code = atoi(head.c_str() + sp + 1);
    return code > 0 ? code : HTTPC_ERROR_NO_HTTP_SERVER;
}

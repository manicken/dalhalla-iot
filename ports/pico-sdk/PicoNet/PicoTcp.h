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

/**
  TCP on lwIP's raw API (PicoNet, NO_SYS): the Arduino Client (Network::TcpClient: PubSubClient, HTTPClient) and a
  server (the web server, ports/teensy/ESPAsyncWebServer). The received data stays in lwIP's pbufs until it is read,
  and only what was read is acknowledged (tcp_recved): a slow reader holds the sender back, nothing is dropped.
  A PicoTcpClient is a handle (copies share the connection, as QNEthernet's EthernetClient); the last handle that
  goes closes it. The waits (connect, a full send buffer) poll the network themselves.
*/

#pragma once

#include <Client.h>    // ports/esp-idf/WiFiClient: Arduino's Client interface
#include <IPAddress.h>
#include <stdint.h>
#include <stddef.h>

namespace PicoTcp { struct Conn; }

class PicoTcpClient : public Client {
public:
    PicoTcpClient() = default;
    explicit PicoTcpClient(PicoTcp::Conn* conn);   // takes a new connection (the server)
    PicoTcpClient(const PicoTcpClient& other);
    PicoTcpClient& operator=(const PicoTcpClient& other);
    ~PicoTcpClient() override;

    int connect(IPAddress ip, uint16_t port) override;
    int connect(const char* host, uint16_t port) override;
    size_t write(uint8_t b) override { return write(&b, 1); }
    size_t write(const uint8_t* buf, size_t size) override;
    using Print::write;
    /** as write: all of it or until the connection is gone / the timeout (QNEthernet's name) */
    size_t writeFully(const void* buf, size_t size) { return write(static_cast<const uint8_t*>(buf), size); }
    int available() override;
    int read() override;
    int read(uint8_t* buf, size_t size) override;
    int peek() override;
    /** sends what is queued */
    void flush() override;
    void stop() override;
    /** QNEthernet's name for stop() */
    void close() { stop(); }
    uint8_t connected() override;
    operator bool() override { return conn_ != nullptr; }
    IPAddress remoteIP();
    /** connect and write timeout */
    void setTimeout(uint32_t ms) { timeoutMs_ = ms; }
    /** QNEthernet: closing without waiting (always so here) */
    void setConnectionTimeoutEnabled(bool) {}

private:
    void release();
    PicoTcp::Conn* conn_ = nullptr;
    uint32_t timeoutMs_ = 3000;
};

class PicoTcpServer {
public:
    explicit PicoTcpServer(uint16_t port) : port_(port) {}
    ~PicoTcpServer() { end(); }
    PicoTcpServer(const PicoTcpServer&) = delete;
    PicoTcpServer& operator=(const PicoTcpServer&) = delete;

    bool begin();
    void end();
    /** the next accepted connection, an empty client (false) when there is none */
    PicoTcpClient accept();

    // the accept callback of lwIP fills this (PicoTcp.cpp)
    static constexpr int PENDING_MAX = 4;
    PicoTcp::Conn* pending_[PENDING_MAX] = {};
    int pendingCount_ = 0;

private:
    uint16_t port_;
    struct tcp_pcb* listen_ = nullptr;
};

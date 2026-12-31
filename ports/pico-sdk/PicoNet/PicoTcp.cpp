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

#include "PicoTcp.h"
#include "PicoNet.h"

#include <cstring>
#include <Arduino.h>                  // millis
#include <System/Platform/Platform.h> // WatchdogFeed in the waits

#include "lwip/tcp.h"
#include "lwip/pbuf.h"

namespace PicoTcp {

    struct Conn {
        struct tcp_pcb* pcb = nullptr; // nullptr: gone (closed, reset or freed by lwIP)
        struct pbuf* rx = nullptr;     // received, not read yet
        uint16_t rxOff = 0;            // read bytes of the first pbuf
        bool connected = false;        // established and not closed by the peer
        bool peerClosed = false;
        bool connectDone = false;      // the connect callback or an error came
        err_t error = ERR_OK;
        uint16_t refs = 0;             // PicoTcpClient handles
    };

    static void Detach(Conn* c) {
        if (c->pcb == nullptr) return;
        tcp_arg(c->pcb, nullptr);
        tcp_recv(c->pcb, nullptr);
        tcp_err(c->pcb, nullptr);
        tcp_sent(c->pcb, nullptr);
    }

    static void Close(Conn* c) {
        if (c->pcb != nullptr) {
            Detach(c);
            if (tcp_close(c->pcb) != ERR_OK) tcp_abort(c->pcb); // out of memory for the FIN: reset instead
            c->pcb = nullptr;
        }
        if (c->rx != nullptr) { pbuf_free(c->rx); c->rx = nullptr; }
        c->connected = false;
    }

    static void Free(Conn* c) {
        Close(c);
        delete c;
    }

    static err_t OnRecv(void* arg, struct tcp_pcb* pcb, struct pbuf* p, err_t err) {
        (void)pcb;
        Conn* c = static_cast<Conn*>(arg);
        if (c == nullptr) { if (p) pbuf_free(p); return ERR_OK; }
        if (p == nullptr) { c->peerClosed = true; c->connected = false; return ERR_OK; } // FIN
        if (err != ERR_OK) { pbuf_free(p); return err; }
        if (c->rx == nullptr) c->rx = p;
        else pbuf_cat(c->rx, p);
        return ERR_OK; // acknowledged when it is read (tcp_recved in Read)
    }

    static void OnErr(void* arg, err_t err) {
        Conn* c = static_cast<Conn*>(arg);
        if (c == nullptr) return;
        c->pcb = nullptr; // freed by lwIP
        c->connected = false;
        c->connectDone = true;
        c->error = err;
    }

    static err_t OnConnected(void* arg, struct tcp_pcb* pcb, err_t err) {
        (void)pcb;
        Conn* c = static_cast<Conn*>(arg);
        if (c == nullptr) return ERR_OK;
        c->connectDone = true;
        c->connected = (err == ERR_OK);
        c->error = err;
        return ERR_OK;
    }

    static void Attach(Conn* c, struct tcp_pcb* pcb) {
        c->pcb = pcb;
        tcp_arg(pcb, c);
        tcp_recv(pcb, OnRecv);
        tcp_err(pcb, OnErr);
        tcp_nagle_disable(pcb); // the WebSocket answers are small and wanted at once
    }

    static err_t OnAccept(void* arg, struct tcp_pcb* newpcb, err_t err) {
        PicoTcpServer* s = static_cast<PicoTcpServer*>(arg);
        if (err != ERR_OK || newpcb == nullptr || s == nullptr) return ERR_VAL;
        if (s->pendingCount_ >= PicoTcpServer::PENDING_MAX) { tcp_abort(newpcb); return ERR_ABRT; }
        Conn* c = new Conn();
        Attach(c, newpcb);
        c->connected = true;
        c->connectDone = true;
        s->pending_[s->pendingCount_++] = c;
        return ERR_OK;
    }

    static size_t Available(const Conn* c) {
        return c->rx ? (size_t)(c->rx->tot_len - c->rxOff) : 0;
    }

    static size_t Read(Conn* c, uint8_t* buf, size_t size) {
        size_t n = 0;
        while (n < size && c->rx != nullptr) {
            const size_t inFirst = c->rx->len - c->rxOff;
            const size_t k = (size - n < inFirst) ? size - n : inFirst;
            if (buf) memcpy(buf + n, (const uint8_t*)c->rx->payload + c->rxOff, k);
            n += k;
            c->rxOff = (uint16_t)(c->rxOff + k);
            if (c->rxOff >= c->rx->len) { // the first pbuf is read: drop it, keep the rest of the chain
                struct pbuf* rest = c->rx->next;
                if (rest) pbuf_ref(rest);
                pbuf_free(c->rx); // frees only the first one now (the rest has our reference)
                c->rx = rest;
                c->rxOff = 0;
            }
        }
        if (n > 0 && c->pcb != nullptr) tcp_recved(c->pcb, (u16_t)n); // the window opens again for the sender
        return n;
    }
}

using PicoTcp::Conn;

PicoTcpClient::PicoTcpClient(Conn* conn) : conn_(conn) { if (conn_) conn_->refs++; }
PicoTcpClient::PicoTcpClient(const PicoTcpClient& o) : conn_(o.conn_), timeoutMs_(o.timeoutMs_) { if (conn_) conn_->refs++; }

PicoTcpClient& PicoTcpClient::operator=(const PicoTcpClient& o) {
    if (this != &o) {
        if (o.conn_) o.conn_->refs++;
        release();
        conn_ = o.conn_;
        timeoutMs_ = o.timeoutMs_;
    }
    return *this;
}

PicoTcpClient::~PicoTcpClient() { release(); }

void PicoTcpClient::release() {
    if (conn_ == nullptr) return;
    if (--conn_->refs == 0) PicoTcp::Free(conn_);
    conn_ = nullptr;
}

int PicoTcpClient::connect(IPAddress ip, uint16_t port) {
    stop();
    if (!PicoNet::IsUp()) return 0;
    struct tcp_pcb* pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (pcb == nullptr) return 0;
    Conn* c = new Conn();
    conn_ = c;
    c->refs = 1;
    PicoTcp::Attach(c, pcb);
    ip_addr_t addr;
    IP_ADDR4(&addr, ip[0], ip[1], ip[2], ip[3]);
    if (tcp_connect(pcb, &addr, port, PicoTcp::OnConnected) != ERR_OK) { stop(); return 0; }
    const uint32_t t0 = millis();
    while (!c->connectDone && millis() - t0 < timeoutMs_) {
        PicoNet::Poll();
        Platform::WatchdogFeed();
    }
    if (!c->connected) { stop(); return 0; }
    return 1;
}

int PicoTcpClient::connect(const char* host, uint16_t port) {
    uint32_t a;
    if (!PicoNet::HostByName(host, a)) return 0;
    return connect(IPAddress(a), port);
}

size_t PicoTcpClient::write(const uint8_t* buf, size_t size) {
    if (conn_ == nullptr || buf == nullptr) return 0;
    size_t done = 0;
    uint32_t t0 = millis();
    while (done < size) {
        Conn* c = conn_;
        if (c->pcb == nullptr || !c->connected) break;
        size_t room = tcp_sndbuf(c->pcb);
        if (room == 0 || tcp_sndqueuelen(c->pcb) >= TCP_SND_QUEUELEN) {
            tcp_output(c->pcb);
            if (millis() - t0 > timeoutMs_) break; // the peer does not take it
            PicoNet::Poll(); // the ACKs free the send buffer
            Platform::WatchdogFeed();
            continue;
        }
        size_t k = size - done;
        if (k > room) k = room;
        if (k > 0xFFFF) k = 0xFFFF;
        const err_t e = tcp_write(c->pcb, buf + done, (u16_t)k, TCP_WRITE_FLAG_COPY);
        if (e == ERR_MEM) { tcp_output(c->pcb); PicoNet::Poll(); continue; }
        if (e != ERR_OK) break;
        done += k;
        t0 = millis();
    }
    if (conn_ && conn_->pcb) tcp_output(conn_->pcb);
    return done;
}

int PicoTcpClient::available() {
    if (conn_ == nullptr) return 0;
    if (PicoTcp::Available(conn_) == 0) PicoNet::Poll(); // a reader that waits in a loop (PubSubClient) gets data
    return (int)PicoTcp::Available(conn_);
}

int PicoTcpClient::read() {
    uint8_t b;
    return read(&b, 1) == 1 ? b : -1;
}

int PicoTcpClient::read(uint8_t* buf, size_t size) {
    if (conn_ == nullptr) return -1;
    if (PicoTcp::Available(conn_) == 0) return conn_->connected ? 0 : -1;
    return (int)PicoTcp::Read(conn_, buf, size);
}

int PicoTcpClient::peek() {
    if (conn_ == nullptr || conn_->rx == nullptr) return -1;
    return ((const uint8_t*)conn_->rx->payload)[conn_->rxOff];
}

void PicoTcpClient::flush() {
    if (conn_ && conn_->pcb) tcp_output(conn_->pcb);
}

void PicoTcpClient::stop() {
    if (conn_ == nullptr) return;
    PicoTcp::Close(conn_);
    release();
}

uint8_t PicoTcpClient::connected() {
    if (conn_ == nullptr) return 0;
    if (conn_->connected) return 1;
    return PicoTcp::Available(conn_) > 0 ? 1 : 0; // as Arduino: true while unread data is there
}

IPAddress PicoTcpClient::remoteIP() {
    if (conn_ == nullptr || conn_->pcb == nullptr) return IPAddress();
    return IPAddress(ip4_addr_get_u32(ip_2_ip4(&conn_->pcb->remote_ip)));
}

// ---------------- server ----------------

bool PicoTcpServer::begin() {
    if (listen_ != nullptr) return true;
    struct tcp_pcb* pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (pcb == nullptr) return false;
    if (tcp_bind(pcb, IP4_ADDR_ANY, port_) != ERR_OK) { tcp_close(pcb); return false; }
    listen_ = tcp_listen_with_backlog(pcb, PENDING_MAX);
    if (listen_ == nullptr) { tcp_close(pcb); return false; }
    tcp_arg(listen_, this);
    tcp_accept(listen_, PicoTcp::OnAccept);
    return true;
}

void PicoTcpServer::end() {
    if (listen_ != nullptr) {
        tcp_arg(listen_, nullptr);
        tcp_accept(listen_, nullptr);
        tcp_close(listen_);
        listen_ = nullptr;
    }
    for (int i = 0; i < pendingCount_; i++) PicoTcp::Free(pending_[i]);
    pendingCount_ = 0;
}

PicoTcpClient PicoTcpServer::accept() {
    if (pendingCount_ == 0) return PicoTcpClient();
    Conn* c = pending_[0];
    for (int i = 1; i < pendingCount_; i++) pending_[i - 1] = pending_[i];
    pendingCount_--;
    return PicoTcpClient(c);
}

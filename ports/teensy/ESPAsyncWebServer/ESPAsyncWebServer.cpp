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

#include "ESPAsyncWebServer.h"
#include <string.h>
#include <stdlib.h>
#include <string>
#include <Support/mimetable.h>
#include <lwip/timeouts.h>  // sys_check_timeouts (QNEthernet's lwIP)

using qindesign::network::EthernetClient;

// ---------------- helpers ----------------

static AsyncWebServer* g_servers = nullptr;

static const char* StatusText(int code) {
    switch (code) {
        case 101: return "Switching Protocols";
        case 200: return "OK";
        case 204: return "No Content";
        case 302: return "Found";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 409: return "Conflict";
        case 413: return "Payload Too Large";
        case 431: return "Request Header Fields Too Large";
        case 500: return "Internal Server Error";
        case 503: return "Service Unavailable";
        default:  return "";
    }
}

static int HexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/** url decodes [s, s+len) into a String, plusIsSpace for the query part */
static String UrlDecode(const char* s, size_t len, bool plusIsSpace) {
    String out;
    out.reserve(len);
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        if (c == '%' && i + 2 < len + 0 && HexVal(s[i + 1]) >= 0 && HexVal(s[i + 2]) >= 0) {
            out += (char)(HexVal(s[i + 1]) * 16 + HexVal(s[i + 2]));
            i += 2;
        } else if (c == '+' && plusIsSpace) {
            out += ' ';
        } else {
            out += c;
        }
    }
    return out;
}

static bool EqualsIC(const char* a, size_t aLen, const char* b) {
    size_t bLen = strlen(b);
    if (aLen != bLen) return false;
    for (size_t i = 0; i < aLen; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return false;
    }
    return true;
}

// SHA-1 (FIPS 180-1), only for the WebSocket handshake
struct Sha1 {
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    uint8_t block[64];
    uint32_t blockLen = 0;
    uint64_t total = 0;
    static uint32_t rol(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
    void transform() {
        uint32_t w[80];
        for (int i = 0; i < 16; i++) w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) | ((uint32_t)block[i * 4 + 2] << 8) | block[i * 4 + 3];
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20)      { f = (b & c) | (~b & d);           k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d;                    k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d);  k = 0x8F1BBCDCu; }
            else             { f = b ^ c ^ d;                    k = 0xCA62C1D6u; }
            uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    void update(const uint8_t* p, size_t n) {
        total += n;
        while (n--) { block[blockLen++] = *p++; if (blockLen == 64) { transform(); blockLen = 0; } }
    }
    void final(uint8_t out[20]) {
        const uint64_t bits = total * 8;
        uint8_t pad = 0x80;
        update(&pad, 1);
        pad = 0;
        while (blockLen != 56) update(&pad, 1);
        uint8_t len[8];
        for (int i = 0; i < 8; i++) len[i] = (uint8_t)(bits >> (56 - 8 * i));
        update(len, 8);
        for (int i = 0; i < 20; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
    }
};

static void Base64(const uint8_t* in, size_t len, char* out) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < len) v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < len) v |= in[i + 2];
        out[o++] = tbl[(v >> 18) & 63];
        out[o++] = tbl[(v >> 12) & 63];
        out[o++] = (i + 1 < len) ? tbl[(v >> 6) & 63] : '=';
        out[o++] = (i + 2 < len) ? tbl[v & 63] : '=';
    }
    out[o] = '\0';
}

// ---------------- response ----------------

void AsyncWebServerResponse::addHeader(const String& name, const String& value) {
    if (_hdrCount >= MAX_HEADERS) return;
    _hdrName[_hdrCount] = name;
    _hdrValue[_hdrCount] = value;
    _hdrCount++;
}

// ---------------- request ----------------

void AsyncWebServerRequest::reset() {
    _client = nullptr;
    _method = HTTP_GET;
    _url = String();
    _contentLength = 0;
    for (size_t i = 0; i < _paramCount; i++) _param[i] = AsyncWebParameter();
    _paramCount = 0;
    _sent = false;
}

IPAddress AsyncWebServerRequest::remoteIP() const { return _client ? _client->remoteIP() : IPAddress(); }

bool AsyncWebServerRequest::hasParam(const String& name, bool, bool) const { return getParam(name) != nullptr; }

AsyncWebParameter* AsyncWebServerRequest::getParam(const String& name, bool, bool) const {
    for (size_t i = 0; i < _paramCount; i++) {
        if (_param[i].name() == name) return const_cast<AsyncWebParameter*>(&_param[i]);
    }
    return nullptr;
}

AsyncWebParameter* AsyncWebServerRequest::getParam(size_t i) const {
    return i < _paramCount ? const_cast<AsyncWebParameter*>(&_param[i]) : nullptr;
}

bool AsyncWebServerRequest::sendHead(int code, const char* contentType, size_t length, const AsyncWebServerResponse* extra) {
    if (_sent || _client == nullptr) return false;
    _sent = true;
    char head[256];
    int n = snprintf(head, sizeof(head), "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n",
                     code, StatusText(code), (contentType && *contentType) ? contentType : "text/plain", (unsigned)length);
    if (n < 0) n = 0;
    if ((size_t)n >= sizeof(head)) n = sizeof(head) - 1;
    _client->writeFully(head, (size_t)n);
    if (extra) {
        for (int i = 0; i < extra->_hdrCount; i++) {
            _client->writeFully(extra->_hdrName[i].c_str(), extra->_hdrName[i].length());
            _client->writeFully(": ", 2);
            _client->writeFully(extra->_hdrValue[i].c_str(), extra->_hdrValue[i].length());
            _client->writeFully("\r\n", 2);
        }
    }
    _client->writeFully("\r\n", 2);
    return true;
}

void AsyncWebServerRequest::sendBody(const void* data, size_t len) {
    if (_client == nullptr || len == 0 || _method == HTTP_HEAD) return;
    _client->writeFully(data, len);
}

void AsyncWebServerRequest::send(int code, const String& contentType, const String& content) {
    if (!sendHead(code, contentType.c_str(), content.length(), nullptr)) return;
    sendBody(content.c_str(), content.length());
}

void AsyncWebServerRequest::send(AsyncWebServerResponse* r) {
    if (r == nullptr) return;
    const size_t len = r->_data ? r->_dataLen : r->_text.length();
    if (sendHead(r->_code, r->_type.c_str(), len, r)) {
        sendBody(r->_data ? (const void*)r->_data : (const void*)r->_text.c_str(), len);
    }
    delete r;
}

void AsyncWebServerRequest::send(DalhalFS& fs, const String& path, const String& contentType, bool download) {
    File f = fs.open(path.c_str(), "r");
    if (!f || f.isDirectory()) { send(404, "text/plain", "404: Not Found"); return; }
    const char* type = contentType.length() ? contentType.c_str() : mime::getContentType(std::string(path.c_str()));
    AsyncWebServerResponse extra;
    if (download) {
        const char* name = strrchr(path.c_str(), '/');
        extra.addHeader("Content-Disposition", String("attachment; filename=\"") + (name ? name + 1 : path.c_str()) + "\"");
    }
    if (!sendHead(200, type, (size_t)f.size(), &extra)) { f.close(); return; }
    if (_method != HTTP_HEAD) {
        uint8_t buf[1024];
        int n;
        while ((n = f.read(buf, sizeof(buf))) > 0) {
            if (_client->writeFully(buf, (size_t)n) != (size_t)n) break; // the client is gone
        }
    }
    f.close();
}

void AsyncWebServerRequest::send_P(int code, const String& contentType, const uint8_t* content, size_t len) {
    if (!sendHead(code, contentType.c_str(), len, nullptr)) return;
    sendBody(content, len);
}

void AsyncWebServerRequest::send_P(int code, const String& contentType, const char* content) {
    send_P(code, contentType, reinterpret_cast<const uint8_t*>(content), content ? strlen(content) : 0);
}

AsyncWebServerResponse* AsyncWebServerRequest::beginResponse(int code, const String& contentType, const String& content) {
    AsyncWebServerResponse* r = new AsyncWebServerResponse();
    r->_code = code;
    r->_type = contentType;
    r->_text = content;
    return r;
}

AsyncWebServerResponse* AsyncWebServerRequest::beginResponse_P(int code, const String& contentType, const uint8_t* content, size_t len) {
    AsyncWebServerResponse* r = new AsyncWebServerResponse();
    r->_code = code;
    r->_type = contentType;
    r->_data = content;
    r->_dataLen = len;
    return r;
}

void AsyncWebServerRequest::redirect(const String& url) {
    AsyncWebServerResponse extra;
    extra.addHeader("Location", url);
    sendHead(302, "text/plain", 0, &extra);
}

// ---------------- WebSocket client ----------------

IPAddress AsyncWebSocketClient::remoteIP() const { return _client ? _client->remoteIP() : IPAddress(); }

bool AsyncWebSocketClient::canSend() const { return _client != nullptr && _client->connected(); }

bool AsyncWebSocketClient::sendFrame(uint8_t opcode, const void* data, size_t len) {
    if (!canSend()) return false;
    uint8_t hdr[10];
    size_t h = 0;
    hdr[h++] = (uint8_t)(0x80 | opcode); // FIN, never masked from the server
    if (len < 126) {
        hdr[h++] = (uint8_t)len;
    } else if (len < 65536) {
        hdr[h++] = 126;
        hdr[h++] = (uint8_t)(len >> 8);
        hdr[h++] = (uint8_t)len;
    } else {
        hdr[h++] = 127;
        for (int i = 7; i >= 0; i--) hdr[h++] = (uint8_t)((uint64_t)len >> (8 * i));
    }
    if (_client->writeFully(hdr, h) != h) return false;
    return len == 0 || _client->writeFully(data, len) == len;
}

void AsyncWebSocketClient::text(const char* message, size_t len) { sendFrame(WS_TEXT, message, len); }
void AsyncWebSocketClient::text(const char* message) { if (message) sendFrame(WS_TEXT, message, strlen(message)); }
void AsyncWebSocketClient::binary(const char* message, size_t len) { sendFrame(WS_BINARY, message, len); }
void AsyncWebSocketClient::ping() { sendFrame(WS_PING, nullptr, 0); }

void AsyncWebSocketClient::close(uint16_t code) {
    uint8_t payload[2] = {(uint8_t)(code >> 8), (uint8_t)code};
    sendFrame(WS_DISCONNECT, payload, 2);
    if (_client) _client->close(); // the server loop sees it closed and gives WS_EVT_DISCONNECT
}

// ---------------- WebSocket ----------------

AsyncWebSocketClient* AsyncWebSocket::client(uint32_t id) { return _owner ? _owner->wsClient(this, id) : nullptr; }
size_t AsyncWebSocket::count() const { return _owner ? _owner->wsCount(this) : 0; }
void AsyncWebSocket::textAll(const char* message, size_t len) { if (_owner) _owner->wsSendAll(this, WS_TEXT, message, len); }
void AsyncWebSocket::textAll(const char* message) { if (message) textAll(message, strlen(message)); }
void AsyncWebSocket::binaryAll(const char* message, size_t len) { if (_owner) _owner->wsSendAll(this, WS_BINARY, message, len); }

// ---------------- server ----------------

AsyncWebServer::AsyncWebServer(uint16_t port) : _port(port), _server(port) {
    _nextServer = g_servers;
    g_servers = this;
}

AsyncWebServer::~AsyncWebServer() {
    end();
    for (AsyncWebServer** p = &g_servers; *p; p = &(*p)->_nextServer) {
        if (*p == this) { *p = _nextServer; break; }
    }
    while (_routes) { Route* n = _routes->next; delete _routes; _routes = n; }
    delete[] _conns;
}

void AsyncWebServer::begin() {
    if (_conns == nullptr) _conns = new Conn[DALHAL_HTTP_MAX_CONNECTIONS];
    _server.begin();
    _running = true;
}

void AsyncWebServer::end() {
    if (_conns) {
        for (int i = 0; i < DALHAL_HTTP_MAX_CONNECTIONS; i++) {
            if (_conns[i].state != State::Free) closeConn(_conns[i]);
        }
    }
    if (_running) _server.end();
    _running = false;
}

void AsyncWebServer::on(const char* uri, ArRequestHandlerFunction onRequest) {
    on(uri, HTTP_ANY, onRequest, nullptr, nullptr);
}

void AsyncWebServer::on(const char* uri, WebRequestMethodComposite method, ArRequestHandlerFunction onRequest) {
    on(uri, method, onRequest, nullptr, nullptr);
}

void AsyncWebServer::on(const char* uri, WebRequestMethodComposite method, ArRequestHandlerFunction onRequest,
                        ArUploadHandlerFunction, ArBodyHandlerFunction onBody) {
    Route* r = new Route{String(uri), method, onRequest, onBody, nullptr, false};
    if (_routesTail) _routesTail->next = r; else _routes = r;
    _routesTail = r;
}

void AsyncWebServer::setExclusiveBody(const char* uri) {
    for (Route* r = _routes; r; r = r->next) {
        if (r->uri == uri) r->exclusiveBody = true;
    }
}

void AsyncWebServer::addHandler(AsyncWebSocket* ws) {
    if (ws == nullptr || _wsCount >= MAX_WS) return;
    _ws[_wsCount++] = ws;
    ws->_owner = this;
}

AsyncWebServer::Route* AsyncWebServer::findRoute(const String& url, WebRequestMethodComposite method) {
    for (Route* r = _routes; r; r = r->next) {
        if (!(r->method & method)) continue;
        if (url == r->uri) return r;
        if (url.startsWith(r->uri) && url.length() > r->uri.length() && url.charAt(r->uri.length()) == '/') return r;
    }
    return nullptr;
}

void AsyncWebServer::PollAll() {
    // lwIP's timers (delayed ACKs, retransmissions) more often than QNEthernet's 125 ms poll: with a client that uses
    // Nagle (e.g. Python on Windows) every delayed ACK otherwise stalled an upload for up to a timer period
    sys_check_timeouts();
    for (AsyncWebServer* s = g_servers; s; s = s->_nextServer) s->poll();
}

void AsyncWebServer::accept() {
    while (true) {
        EthernetClient nc = _server.accept();
        if (!nc) return;
        Conn* slot = nullptr;
        for (int i = 0; i < DALHAL_HTTP_MAX_CONNECTIONS; i++) {
            if (_conns[i].state == State::Free) { slot = &_conns[i]; break; }
        }
        if (slot == nullptr) {
            static const char busy[] = "HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            nc.writeFully(busy, sizeof(busy) - 1);
            nc.close();
            continue;
        }
        slot->client = nc;
        slot->client.setConnectionTimeoutEnabled(false); // close() and connect never wait
        slot->state = State::Head;
        slot->headLen = 0;
        slot->lastRx = millis();
    }
}

void AsyncWebServer::closeConn(Conn& c) {
    if (c.state == State::WebSocket && c.ws && c.ws->_handler) {
        c.ws->_handler(c.ws, &c.wsc, WS_EVT_DISCONNECT, nullptr, nullptr, 0);
    }
    free(c.msg);
    c.msg = nullptr;
    c.msgLen = c.msgCap = 0;
    c.msgOpcode = 0;
    c.hdrLen = 0;
    c.ws = nullptr;
    c.wsc._client = nullptr;
    c.route = nullptr;
    c.request.reset();
    c.client.flush();
    c.client.close();
    c.client = EthernetClient();
    c.state = State::Free;
}

void AsyncWebServer::poll() {
    if (!_running || _conns == nullptr) return;
    accept();
    for (int i = 0; i < DALHAL_HTTP_MAX_CONNECTIONS; i++) {
        Conn& c = _conns[i];
        if (c.state == State::Free) continue;
        if (!c.client.connected() && c.client.available() <= 0) { closeConn(c); continue; }
        switch (c.state) {
            case State::Head:
                readHead(c);
                if (c.state == State::Head && millis() - c.lastRx > 10000) closeConn(c); // a half request
                break;
            case State::Body: {
                // Read on while data comes: lwIP's receive window is only ~4 segments, so stopping when the buffer is
                // empty for a moment gave one window per main loop pass (a firmware upload took minutes). A normal
                // body: up to ~30 ms per pass; an exclusive one (/update) in one go. Both stop when nothing came for
                // a while (the sender is slow or gone; the 10 s timeout below handles the rest).
                uint8_t buf[1024];
                const bool exclusive = c.route && c.route->exclusiveBody;
                const uint32_t budget = exclusive ? 120000u : 30u;
                const uint32_t idleMax = exclusive ? 2000u : 3u;
                const uint32_t start = millis();
                uint32_t lastData = start;
                bool got = false;
                while (c.state == State::Body && millis() - start < budget) {
                    if (c.client.available() <= 0) {
                        qindesign::network::Ethernet.loop(); // lwIP: the next received segments
                        sys_check_timeouts();                // its delayed ACK (see PollAll)
                        if (c.client.available() <= 0) {
                            if (millis() - lastData >= idleMax || !c.client.connected()) break;
                            continue;
                        }
                    }
                    size_t want = c.request._contentLength - c.bodyGot;
                    if (want > sizeof(buf)) want = sizeof(buf);
                    const int n = c.client.read(buf, want);
                    if (n <= 0) break;
                    got = true;
                    c.lastRx = lastData = millis();
                    readBody(c, buf, (size_t)n); // dispatches (and leaves Body) with the last part
                    // the next frames out of the 5 slot receive ring at once: QNEthernet refuses a segment when the
                    // client buffer is full and lwIP then drops the following ones (the sender has to retransmit)
                    qindesign::network::Ethernet.loop();
                }
                if (!got && c.state == State::Body && millis() - c.lastRx > 10000) closeConn(c); // the body stopped coming
                break;
            }
            case State::WebSocket: {
                readWs(c);
                if (c.state != State::WebSocket) break;
                // millis() after readWs: it sets lastRx, a "now" from before would be older, now - lastRx wraps
                // around (uint32_t) and closed the connection in the middle of a big message
                const uint32_t t = millis();
                if (t - c.lastRx > 90000) { closeConn(c); break; }  // nothing (not even a pong) for 90 s
                if (t - c.lastPing > 30000) { c.lastPing = t; c.wsc.ping(); }
                break;
            }
            default:
                break;
        }
    }
}

void AsyncWebServer::readHead(Conn& c) {
    while (c.client.available() > 0) {
        const size_t room = sizeof(c.head) - 1 - c.headLen;
        if (room == 0) {
            static const char tooBig[] = "HTTP/1.1 431 Request Header Fields Too Large\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
            c.client.writeFully(tooBig, sizeof(tooBig) - 1);
            closeConn(c);
            return;
        }
        int n = c.client.read(reinterpret_cast<uint8_t*>(c.head) + c.headLen, room);
        if (n <= 0) return;
        c.headLen += (size_t)n;
        c.head[c.headLen] = '\0';
        c.lastRx = millis();
        const char* end = strstr(c.head, "\r\n\r\n");
        if (end) { startRequest(c, (size_t)(end - c.head) + 4); return; }
    }
}

void AsyncWebServer::startRequest(Conn& c, size_t headEnd) {
    AsyncWebServerRequest& req = c.request;
    req.reset();
    req._client = &c.client;

    // request line: METHOD SP target SP version
    char* line = c.head;
    char* sp1 = strchr(line, ' ');
    char* lineEnd = strstr(line, "\r\n");
    char* sp2 = sp1 ? strchr(sp1 + 1, ' ') : nullptr;
    if (!sp1 || !sp2 || sp2 > lineEnd) { req.send(400, "text/plain", "bad request"); closeConn(c); return; }
    const size_t mLen = (size_t)(sp1 - line);
    if (EqualsIC(line, mLen, "GET")) req._method = HTTP_GET;
    else if (EqualsIC(line, mLen, "POST")) req._method = HTTP_POST;
    else if (EqualsIC(line, mLen, "PUT")) req._method = HTTP_PUT;
    else if (EqualsIC(line, mLen, "DELETE")) req._method = HTTP_DELETE;
    else if (EqualsIC(line, mLen, "PATCH")) req._method = HTTP_PATCH;
    else if (EqualsIC(line, mLen, "HEAD")) req._method = HTTP_HEAD;
    else if (EqualsIC(line, mLen, "OPTIONS")) req._method = HTTP_OPTIONS;
    else { req.send(405, "text/plain", "method not allowed"); closeConn(c); return; }

    const char* target = sp1 + 1;
    const size_t targetLen = (size_t)(sp2 - target);
    const char* q = (const char*)memchr(target, '?', targetLen);
    const size_t pathLen = q ? (size_t)(q - target) : targetLen;
    req._url = UrlDecode(target, pathLen, false);
    if (q) {
        const char* p = q + 1;
        const char* end = target + targetLen;
        while (p < end && req._paramCount < AsyncWebServerRequest::MAX_PARAMS) {
            const char* amp = (const char*)memchr(p, '&', (size_t)(end - p));
            const char* partEnd = amp ? amp : end;
            const char* eq = (const char*)memchr(p, '=', (size_t)(partEnd - p));
            if (partEnd > p) {
                if (eq) req._param[req._paramCount++] = AsyncWebParameter(UrlDecode(p, (size_t)(eq - p), true), UrlDecode(eq + 1, (size_t)(partEnd - eq - 1), true));
                else req._param[req._paramCount++] = AsyncWebParameter(UrlDecode(p, (size_t)(partEnd - p), true), String());
            }
            p = partEnd + 1;
        }
    }

    // headers
    bool upgradeWs = false;
    char wsKey[64] = {};
    char* h = lineEnd + 2;
    char* headersEnd = c.head + headEnd - 2;
    while (h < headersEnd) {
        char* e = strstr(h, "\r\n");
        if (!e || e > headersEnd) break;
        char* colon = (char*)memchr(h, ':', (size_t)(e - h));
        if (colon) {
            const size_t nameLen = (size_t)(colon - h);
            char* v = colon + 1;
            while (v < e && (*v == ' ' || *v == '\t')) v++;
            const size_t vLen = (size_t)(e - v);
            if (EqualsIC(h, nameLen, "Content-Length")) {
                req._contentLength = (size_t)strtoul(v, nullptr, 10);
            } else if (EqualsIC(h, nameLen, "Upgrade")) {
                upgradeWs = EqualsIC(v, vLen, "websocket");
            } else if (EqualsIC(h, nameLen, "Sec-WebSocket-Key") && vLen < sizeof(wsKey)) {
                memcpy(wsKey, v, vLen);
                wsKey[vLen] = '\0';
            }
        }
        h = e + 2;
    }

    if (upgradeWs && wsKey[0] && req._method == HTTP_GET) {
        for (int i = 0; i < _wsCount; i++) {
            if (_ws[i]->enabled() && req._url == _ws[i]->url()) {
                c.ws = _ws[i];
                if (!upgrade(c, wsKey)) closeConn(c);
                return;
            }
        }
        req.send(404, "text/plain", "404: Not Found");
        closeConn(c);
        return;
    }

    c.route = findRoute(req._url, req._method);
    c.bodyGot = 0;
    if (req._contentLength > 0) {
        c.state = State::Body;
        const size_t extra = c.headLen - headEnd; // the start of the body came with the headers
        if (extra > 0) {
            const size_t n = extra < req._contentLength ? extra : req._contentLength;
            readBody(c, reinterpret_cast<uint8_t*>(c.head) + headEnd, n);
        }
        return;
    }
    dispatch(c);
}

void AsyncWebServer::readBody(Conn& c, const uint8_t* data, size_t len) {
    AsyncWebServerRequest& req = c.request;
    if (c.route && c.route->onBody) c.route->onBody(&req, const_cast<uint8_t*>(data), len, c.bodyGot, req._contentLength);
    c.bodyGot += len;
    if (c.bodyGot >= req._contentLength) dispatch(c);
}

void AsyncWebServer::dispatch(Conn& c) {
    AsyncWebServerRequest& req = c.request;
    if (c.route && c.route->onRequest) c.route->onRequest(&req);
    else if (_notFound) _notFound(&req);
    else req.send(404, "text/plain", "404: Not Found");
    if (!req._sent) req.send(500, "text/plain", "no answer");
    closeConn(c);
}

bool AsyncWebServer::upgrade(Conn& c, const char* key) {
    static const char GUID[] = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    Sha1 sha;
    sha.update(reinterpret_cast<const uint8_t*>(key), strlen(key));
    sha.update(reinterpret_cast<const uint8_t*>(GUID), sizeof(GUID) - 1);
    uint8_t digest[20];
    sha.final(digest);
    char accept[32];
    Base64(digest, sizeof(digest), accept);
    char resp[192];
    int n = snprintf(resp, sizeof(resp), "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n", accept);
    if (n <= 0 || c.client.writeFully(resp, (size_t)n) != (size_t)n) return false;

    c.state = State::WebSocket;
    c.request.reset();
    c.hdrLen = 0;
    c.msgLen = 0;
    c.msgOpcode = 0;
    c.wsc._client = &c.client;
    c.wsc._server = c.ws;
    c.wsc._id = _nextWsId++;
    c.lastRx = c.lastPing = millis();
    if (c.ws->_handler) c.ws->_handler(c.ws, &c.wsc, WS_EVT_CONNECT, nullptr, nullptr, 0);
    return true;
}

bool AsyncWebServer::wsAppend(Conn& c, const uint8_t* data, size_t len) {
    if (c.msgLen + len > WS_MAX_MESSAGE_LENGTH) return false;
    if (c.msgLen + len > c.msgCap) {
        size_t cap = c.msgCap ? c.msgCap * 2 : 1024;
        while (cap < c.msgLen + len) cap *= 2;
        if (cap > WS_MAX_MESSAGE_LENGTH) cap = WS_MAX_MESSAGE_LENGTH;
        uint8_t* p = (uint8_t*)realloc(c.msg, cap);
        if (p == nullptr) return false;
        c.msg = p;
        c.msgCap = cap;
    }
    memcpy(c.msg + c.msgLen, data, len);
    c.msgLen += len;
    return true;
}

void AsyncWebServer::readWs(Conn& c) {
    while (c.state == State::WebSocket && c.client.available() > 0) {
        // the frame header, byte by byte until it is complete (2..14 bytes)
        size_t need = 2;
        if (c.hdrLen >= 2) {
            const uint8_t len7 = c.hdr[1] & 0x7F;
            need = 2 + (len7 == 126 ? 2 : (len7 == 127 ? 8 : 0)) + ((c.hdr[1] & 0x80) ? 4 : 0);
        }
        if (c.hdrLen < need) {
            int b = c.client.read();
            if (b < 0) return;
            c.hdr[c.hdrLen++] = (uint8_t)b;
            c.lastRx = millis();
            if (c.hdrLen < 2) continue;
            const uint8_t len7 = c.hdr[1] & 0x7F;
            need = 2 + (len7 == 126 ? 2 : (len7 == 127 ? 8 : 0)) + ((c.hdr[1] & 0x80) ? 4 : 0);
            if (c.hdrLen < need) continue;
            // complete
            c.fin = (c.hdr[0] & 0x80) != 0;
            c.opcode = c.hdr[0] & 0x0F;
            size_t p = 2;
            if (len7 == 126) { c.frameLen = ((uint64_t)c.hdr[2] << 8) | c.hdr[3]; p = 4; }
            else if (len7 == 127) { c.frameLen = 0; for (int i = 0; i < 8; i++) c.frameLen = (c.frameLen << 8) | c.hdr[2 + i]; p = 10; }
            else c.frameLen = len7;
            if (!(c.hdr[1] & 0x80)) { c.wsc.close(1002); closeConn(c); return; } // a client must mask
            memcpy(c.mask, c.hdr + p, 4);
            c.frameGot = 0;
            const bool control = (c.opcode & 0x08) != 0;
            if (control && (c.frameLen > sizeof(c.ctrl) || !c.fin)) { c.wsc.close(1002); closeConn(c); return; }
            if (!control) {
                if (c.opcode == WS_CONTINUATION && c.msgOpcode == 0) { c.wsc.close(1002); closeConn(c); return; }
                if (c.opcode != WS_CONTINUATION) {
                    if (c.opcode != WS_TEXT && c.opcode != WS_BINARY) { c.wsc.close(1003); closeConn(c); return; }
                    if (c.msgOpcode != 0) { c.wsc.close(1002); closeConn(c); return; }
                    c.msgOpcode = c.opcode;
                    c.msgLen = 0;
                }
                if (c.msgLen + c.frameLen > WS_MAX_MESSAGE_LENGTH) { c.wsc.close(1009); closeConn(c); return; }
            }
            if (c.frameLen == 0) wsFrameDone(c);
            continue;
        }
        // the payload
        uint8_t buf[512];
        uint64_t left = c.frameLen - c.frameGot;
        size_t want = left < sizeof(buf) ? (size_t)left : sizeof(buf);
        int n = c.client.read(buf, want);
        if (n <= 0) return;
        c.lastRx = millis();
        for (int i = 0; i < n; i++) buf[i] ^= c.mask[(c.frameGot + (uint64_t)i) & 3];
        if (c.opcode & 0x08) {
            memcpy(c.ctrl + c.frameGot, buf, (size_t)n);
        } else if (!wsAppend(c, buf, (size_t)n)) {
            c.wsc.close(1009);
            closeConn(c);
            return;
        }
        c.frameGot += (uint64_t)n;
        if (c.frameGot == c.frameLen) wsFrameDone(c);
    }
}

void AsyncWebServer::wsFrameDone(Conn& c) {
    c.hdrLen = 0;
    switch (c.opcode) {
        case WS_DISCONNECT: {
            uint8_t payload[2] = {0x03, 0xE8}; // 1000
            if (c.frameLen >= 2) { payload[0] = c.ctrl[0]; payload[1] = c.ctrl[1]; }
            c.wsc.sendFrame(WS_DISCONNECT, payload, 2);
            closeConn(c);
            return;
        }
        case WS_PING:
            c.wsc.sendFrame(WS_PONG, c.ctrl, (size_t)c.frameLen);
            return;
        case WS_PONG:
            if (c.ws->_handler) c.ws->_handler(c.ws, &c.wsc, WS_EVT_PONG, nullptr, c.ctrl, (size_t)c.frameLen);
            return;
        default:
            break;
    }
    if (!c.fin) return; // more frames of this message
    AwsFrameInfo info = {};
    info.message_opcode = c.msgOpcode;
    info.num = 0;
    info.final = 1;
    info.masked = 1;
    info.opcode = c.msgOpcode;
    info.len = c.msgLen;
    info.index = 0;
    uint8_t empty = 0;
    if (c.ws->_handler) c.ws->_handler(c.ws, &c.wsc, WS_EVT_DATA, &info, c.msg ? c.msg : &empty, c.msgLen);
    if (c.state != State::WebSocket) return; // closed in the handler
    c.msgOpcode = 0;
    c.msgLen = 0;
    if (c.msgCap > 4096) { free(c.msg); c.msg = nullptr; c.msgCap = 0; } // keep a small buffer only
}

AsyncWebSocketClient* AsyncWebServer::wsClient(const AsyncWebSocket* ws, uint32_t id) {
    if (_conns == nullptr) return nullptr;
    for (int i = 0; i < DALHAL_HTTP_MAX_CONNECTIONS; i++) {
        if (_conns[i].state == State::WebSocket && _conns[i].ws == ws && _conns[i].wsc._id == id) return &_conns[i].wsc;
    }
    return nullptr;
}

size_t AsyncWebServer::wsCount(const AsyncWebSocket* ws) const {
    size_t n = 0;
    if (_conns == nullptr) return 0;
    for (int i = 0; i < DALHAL_HTTP_MAX_CONNECTIONS; i++) {
        if (_conns[i].state == State::WebSocket && _conns[i].ws == ws) n++;
    }
    return n;
}

void AsyncWebServer::wsSendAll(const AsyncWebSocket* ws, uint8_t opcode, const char* data, size_t len) {
    if (_conns == nullptr) return;
    for (int i = 0; i < DALHAL_HTTP_MAX_CONNECTIONS; i++) {
        if (_conns[i].state == State::WebSocket && _conns[i].ws == ws) _conns[i].wsc.sendFrame(opcode, data, len);
    }
}

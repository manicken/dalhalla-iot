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

#pragma once

/*
  Teensy 4: the subset of ESPAsyncWebServer that DALHAL uses (src/System/HttpServer, FS_Http, System, the Arduino
  WebSocketAPI), on QNEthernet (lwIP, no socket limit of its own: MEMP_NUM_TCP_PCB). The same API, so that code
  compiles unchanged, but not async: DALHAL runs in one loop without threads, the server is polled from there
  (AsyncWebServer::PollAll(), from ArduinoOTA.handle() of ports/teensy/ArduinoOTA, which App::Loop and the
  failsafe loop call every pass). A handler runs when its request is complete and its answer is sent at once.
    - HTTP/1.1 requests, one per connection (Connection: close), the query parameters (?a=b, url decoded)
    - a body is given to the body handler of the route in parts (index, total), as ESPAsyncWebServer does
    - WebSocket (RFC 6455): text/binary messages (fragments joined, up to WS_MAX_MESSAGE_LENGTH), ping/pong/close,
      a ping every 30 s and the client is dropped when nothing came for 90 s (a dead network)
  The Pico (pico-sdk backend, targets/pico) uses the same server on PicoTcp (WebNetClient/WebNetServer below), it
  is polled from ports/pico-sdk/ArduinoOTA the same way.
*/


#include <Arduino.h>
#include <functional>
#include <stdint.h>
#include <stddef.h>
#include <LittleFS.h>      // ports/teensy/LittleFS (DalhalFS), ports/pico-sdk/LittleFS (PicoFS)
#include <System/Platform/Platform.h>

// the network under the server: QNEthernet on Teensy, PicoTcp (lwIP raw, ports/pico-sdk/PicoNet) on the Pico.
// WebNetLoop() takes in the next received segments while a body is read.
#if defined(DALHAL_BACKEND_PICOSDK)
#include <PicoTcp.h>
#include <PicoNet.h>
using WebNetClient = PicoTcpClient;
using WebNetServer = PicoTcpServer;
using WebNetFS = PicoFS;
inline void WebNetLoop() { PicoNet::Poll(); }
#else
#include <QNEthernet.h>
using WebNetClient = qindesign::network::EthernetClient;
using WebNetServer = qindesign::network::EthernetServer;
using WebNetFS = DalhalFS;
inline void WebNetLoop() { qindesign::network::Ethernet.loop(); }
#endif

#ifndef FPSTR
#define FPSTR(p) (reinterpret_cast<const __FlashStringHelper*>(p))
#endif

#ifndef DALHAL_HTTP_MAX_CONNECTIONS
#define DALHAL_HTTP_MAX_CONNECTIONS 8     // HTTP + WebSocket at the same time (lwIP: MEMP_NUM_TCP_PCB in platformio.ini)
#endif
#ifndef WS_MAX_MESSAGE_LENGTH
#define WS_MAX_MESSAGE_LENGTH (32 * 1024)  // a received WebSocket message (DALHAL's own limit is 16 KB)
#endif

typedef enum {
    HTTP_GET     = 0b00000001,
    HTTP_POST    = 0b00000010,
    HTTP_DELETE  = 0b00000100,
    HTTP_PUT     = 0b00001000,
    HTTP_PATCH   = 0b00010000,
    HTTP_HEAD    = 0b00100000,
    HTTP_OPTIONS = 0b01000000,
    HTTP_ANY     = 0b01111111,
} WebRequestMethod;
typedef uint8_t WebRequestMethodComposite;

class AsyncWebServer;
class AsyncWebServerRequest;
class AsyncWebSocket;
class AsyncWebSocketClient;

class AsyncWebParameter {
public:
    AsyncWebParameter() = default;
    AsyncWebParameter(const String& name, const String& value) : _name(name), _value(value) {}
    const String& name() const { return _name; }
    const String& value() const { return _value; }
private:
    String _name;
    String _value;
};

class AsyncWebServerResponse {
public:
    void addHeader(const String& name, const String& value);
private:
    friend class AsyncWebServerRequest;
    static constexpr int MAX_HEADERS = 4;
    int _code = 200;
    String _type;
    String _text;                       // a text body ...
    const uint8_t* _data = nullptr;     // ... or a constant one (flash is read like RAM on the Teensy)
    size_t _dataLen = 0;
    String _hdrName[MAX_HEADERS];
    String _hdrValue[MAX_HEADERS];
    int _hdrCount = 0;
};

typedef std::function<void(AsyncWebServerRequest*)> ArRequestHandlerFunction;
typedef std::function<void(AsyncWebServerRequest*, const String& filename, size_t index, uint8_t* data, size_t len, bool final)> ArUploadHandlerFunction;
typedef std::function<void(AsyncWebServerRequest*, uint8_t* data, size_t len, size_t index, size_t total)> ArBodyHandlerFunction;

class AsyncWebServerRequest {
public:
    WebRequestMethodComposite method() const { return _method; }
    const String& url() const { return _url; }
    size_t contentLength() const { return _contentLength; }
    IPAddress remoteIP() const;

    /** the query parameters (?name=value); post is not used (no form bodies) */
    bool hasParam(const String& name, bool post = false, bool file = false) const;
    AsyncWebParameter* getParam(const String& name, bool post = false, bool file = false) const;
    size_t params() const { return _paramCount; }
    AsyncWebParameter* getParam(size_t i) const;

    void send(int code, const String& contentType = String(), const String& content = String());
    void send(AsyncWebServerResponse* response);
    /** a file of the filesystem, the content type from the extension when contentType is empty */
    void send(WebNetFS& fs, const String& path, const String& contentType = String(), bool download = false);

    void send_P(int code, const String& contentType, const uint8_t* content, size_t len);
    void send_P(int code, const String& contentType, const char* content);
    AsyncWebServerResponse* beginResponse(int code, const String& contentType = String(), const String& content = String());
    AsyncWebServerResponse* beginResponse_P(int code, const String& contentType, const uint8_t* content, size_t len);
    void redirect(const String& url);

private:
    friend class AsyncWebServer;
    void reset();
    bool sendHead(int code, const char* contentType, size_t length, const AsyncWebServerResponse* extra);
    void sendBody(const void* data, size_t len);

    WebNetClient* _client = nullptr;
    WebRequestMethodComposite _method = HTTP_GET;
    String _url;
    size_t _contentLength = 0;
    static constexpr int MAX_PARAMS = 16;
    AsyncWebParameter _param[MAX_PARAMS];
    size_t _paramCount = 0;
    bool _sent = false;
};

// ---------------- WebSocket ----------------

typedef enum { WS_EVT_CONNECT, WS_EVT_DISCONNECT, WS_EVT_PONG, WS_EVT_ERROR, WS_EVT_DATA } AwsEventType;
typedef enum { WS_CONTINUATION, WS_TEXT, WS_BINARY, WS_DISCONNECT = 0x08, WS_PING, WS_PONG } AwsFrameType;

typedef struct {
    uint8_t message_opcode;   // WS_TEXT / WS_BINARY of the whole message
    uint32_t num;             // frame number of the message (always 0 here: the message is given whole)
    uint8_t final;
    uint8_t masked;
    uint8_t opcode;
    uint64_t len;             // length of the message
    uint8_t mask[4];
    uint64_t index;           // offset of data in the message (always 0 here)
} AwsFrameInfo;

typedef std::function<void(AsyncWebSocket* server, AsyncWebSocketClient* client, AwsEventType type, void* arg, uint8_t* data, size_t len)> AwsEventHandler;

class AsyncWebSocketClient {
public:
    uint32_t id() const { return _id; }
    IPAddress remoteIP() const;
    bool canSend() const;
    void text(const char* message, size_t len);
    void text(const char* message);
    void text(const String& message) { text(message.c_str(), message.length()); }
#if !defined(DALHAL_FLASH_STRING_IS_CHAR) // ports/common (Pico): F() is a plain const char*
    void text(const __FlashStringHelper* message) { text(reinterpret_cast<const char*>(message)); }
#endif
    void binary(const char* message, size_t len);
    void binary(const uint8_t* message, size_t len) { binary(reinterpret_cast<const char*>(message), len); }
#if !defined(DALHAL_FLASH_STRING_IS_CHAR)
    void binary(const __FlashStringHelper* message, size_t len) { binary(reinterpret_cast<const char*>(message), len); }
#endif

    void close(uint16_t code = 1000);
    void ping();
private:
    friend class AsyncWebServer;
    friend class AsyncWebSocket;
    bool sendFrame(uint8_t opcode, const void* data, size_t len);
    WebNetClient* _client = nullptr;
    AsyncWebSocket* _server = nullptr;
    uint32_t _id = 0;
};

class AsyncWebSocket {
public:
    explicit AsyncWebSocket(const String& url) : _url(url) {}
    const String& url() const { return _url; }
    void onEvent(AwsEventHandler handler) { _handler = handler; }
    void enable(bool e) { _enabled = e; }
    bool enabled() const { return _enabled; }
    void cleanupClients(uint16_t maxClients = DALHAL_HTTP_MAX_CONNECTIONS) { (void)maxClients; }
    AsyncWebSocketClient* client(uint32_t id);
    size_t count() const;
    bool availableForWriteAll() { return true; }
    void textAll(const char* message, size_t len);
    void textAll(const char* message);
    void textAll(const String& message) { textAll(message.c_str(), message.length()); }
    void binaryAll(const char* message, size_t len);
private:
    friend class AsyncWebServer;
    String _url;
    AwsEventHandler _handler;
    bool _enabled = true;
    AsyncWebServer* _owner = nullptr;
};

// ---------------- the server ----------------

class AsyncWebServer {
public:
    explicit AsyncWebServer(uint16_t port);
    ~AsyncWebServer();

    void begin();
    void end();

    /** a route: the uri itself or anything below it (uri/...), as ESPAsyncWebServer */
    void on(const char* uri, ArRequestHandlerFunction onRequest);
    void on(const char* uri, WebRequestMethodComposite method, ArRequestHandlerFunction onRequest);
    void on(const char* uri, WebRequestMethodComposite method, ArRequestHandlerFunction onRequest,
            ArUploadHandlerFunction onUpload, ArBodyHandlerFunction onBody = nullptr);
    void onNotFound(ArRequestHandlerFunction fn) { _notFound = fn; }
    /** Teensy only: the body of this route is read in one go, the main loop waits (e.g. /update: the firmware upload,
        the device restarts after it anyway); other bodies are read in parts of ~30 ms per loop pass */
    void setExclusiveBody(const char* uri);
    void addHandler(AsyncWebSocket* ws);

    /** runs all servers: new connections, requests, WebSocket frames; call it every loop */
    static void PollAll();

    // used by AsyncWebSocket
    AsyncWebSocketClient* wsClient(const AsyncWebSocket* ws, uint32_t id);
    size_t wsCount(const AsyncWebSocket* ws) const;
    void wsSendAll(const AsyncWebSocket* ws, uint8_t opcode, const char* data, size_t len);

private:
    struct Route {
        String uri;
        WebRequestMethodComposite method;
        ArRequestHandlerFunction onRequest;
        ArBodyHandlerFunction onBody;
        Route* next;
        bool exclusiveBody;
    };
    enum class State : uint8_t { Free, Head, Body, WebSocket };
    struct Conn {
        WebNetClient client;
        State state = State::Free;
        uint32_t lastRx = 0;
        // HTTP
        char head[2048];
        size_t headLen = 0;
        AsyncWebServerRequest request;
        Route* route = nullptr;
        size_t bodyGot = 0;
        // WebSocket
        AsyncWebSocket* ws = nullptr;
        AsyncWebSocketClient wsc;
        uint8_t hdr[14];
        uint8_t hdrLen = 0;
        uint8_t opcode = 0;        // of the frame being read
        bool fin = false;
        uint8_t mask[4] = {};
        uint64_t frameLen = 0, frameGot = 0;
        uint8_t msgOpcode = 0;     // of the message (first frame)
        uint8_t* msg = nullptr;    // the message being received
        size_t msgLen = 0, msgCap = 0;
        uint8_t ctrl[125];         // a control frame (ping/close) payload
        uint32_t lastPing = 0;
    };

    void poll();
    void accept();
    void closeConn(Conn& c);
    void readHead(Conn& c);
    void startRequest(Conn& c, size_t headEnd);
    void readBody(Conn& c, const uint8_t* data, size_t len);
    void dispatch(Conn& c);
    bool upgrade(Conn& c, const char* key);
    void readWs(Conn& c);
    void wsFrameDone(Conn& c);
    bool wsAppend(Conn& c, const uint8_t* data, size_t len);
    Route* findRoute(const String& url, WebRequestMethodComposite method);

    uint16_t _port;
    WebNetServer _server;
    bool _running = false;
    Route* _routes = nullptr;
    Route* _routesTail = nullptr;
    ArRequestHandlerFunction _notFound;
    static constexpr int MAX_WS = 4;
    AsyncWebSocket* _ws[MAX_WS] = {};
    int _wsCount = 0;
    Conn* _conns = nullptr;     // DALHAL_HTTP_MAX_CONNECTIONS, allocated at begin()
    uint32_t _nextWsId = 1;
    AsyncWebServer* _nextServer = nullptr;
};

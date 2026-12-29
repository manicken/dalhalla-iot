/*
  Dalhalla IoT — Windows Port
  WebSocket API Implementation for Windows
  
  Uses ASIO (Asynchronous I/O) library for networking

  Copyright (C) 2026 Jannik Svensson
  GNU General Public License v3.0 or later
*/

#include "DALHAL_WebSocketAPI_PC.h"
#include <iostream>
#include <sstream>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <vector>
#include <filesystem>
#include <iterator>
#include <cstdint>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
//#pragma comment(lib, "ws2_32.lib")
//#pragma comment(lib, "mswsock.lib")
//#pragma comment(lib, "advapi32.lib")
#include <windows.h>
#include <bcrypt.h>
//#pragma comment(lib, "bcrypt.lib")
#endif

#include <DALHAL/API/WebSocket/FrontendFiles/DALHAL_VirtualFile.h>
#include <DALHAL/API/WebSocket/FrontendFiles/DALHAL_FileList.h>

#include <DALHAL/API/DALHAL_CommandExecutor.h>

namespace DALHAL {

    // Internal WebSocket Server implementation
    class WebSocketServer {
    public:
        WebSocketServer(int port) : port_(port), running_(false), nextClientId_(1) {}

        ~WebSocketServer() {
            stop();
        }

        bool start() {
            if (running_) return false;
            running_ = true;

            try {
                // Initialize Windows Sockets
                WSADATA wsaData;
                if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
                    std::cerr << "WSAStartup failed\n";
                    running_ = false;
                    return false;
                }

                // Create listening socket
                listenSocket_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                if (listenSocket_ == INVALID_SOCKET) {
                    std::cerr << "socket failed with error\n";
                    WSACleanup();
                    running_ = false;
                    return false;
                }

                // Bind socket
                sockaddr_in serverAddr{};
                serverAddr.sin_family = AF_INET;
                serverAddr.sin_addr.s_addr = inet_addr("127.0.0.1");
                serverAddr.sin_port = htons(port_);

                if (bind(listenSocket_, (sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
                    std::cerr << "bind failed with error\n";
                    closesocket(listenSocket_);
                    WSACleanup();
                    running_ = false;
                    return false;
                }

                // Listen
                if (listen(listenSocket_, SOMAXCONN) == SOCKET_ERROR) {
                    std::cerr << "listen failed with error\n";
                    closesocket(listenSocket_);
                    WSACleanup();
                    running_ = false;
                    return false;
                }

                std::cout << "WebSocket server listening on port " << port_ << std::endl;

                // Start accept thread
                acceptThread_ = std::thread(&WebSocketServer::acceptLoop, this);
                acceptThread_.detach();

                return true;
            }
            catch (const std::exception& e) {
                std::cerr << "WebSocket server start failed: " << e.what() << std::endl;
                running_ = false;
                return false;
            }
        }

        void stop() {
            running_ = false;

            if (listenSocket_ != INVALID_SOCKET) {
                closesocket(listenSocket_);
                listenSocket_ = INVALID_SOCKET;
            }

            // Close all client sockets
            {
                std::lock_guard<std::mutex> lock(clientsMutex_);
                for (auto& pair : clients_) {
                    if (pair.second != INVALID_SOCKET) {
                        closesocket(pair.second);
                    }
                }
                clients_.clear();
            }

            WSACleanup();
        }

        bool isRunning() const {
            return running_;
        }

        int getClientCount() const {
            std::lock_guard<std::mutex> lock(clientsMutex_);
            return static_cast<int>(clients_.size());
        }

        void broadcastMessage(const std::string& msg) {
            std::lock_guard<std::mutex> lock(clientsMutex_);
            for (auto& pair : clients_) {
                sendWebSocketFrame(pair.second, msg, DALHAL::CmdCbType::Control);
            }
        }

        /** false when the client is gone */
        bool sendToClient(int clientId, const std::string& msg, DALHAL::CmdCbType type) {
            std::lock_guard<std::mutex> lock(clientsMutex_);
            auto it = clients_.find(clientId);
            if (it == clients_.end()) return false;
            sendWebSocketFrame(it->second, msg, type);
            return true;
        }

    private:
        int port_;
        bool running_;
        SOCKET listenSocket_ = INVALID_SOCKET;
        std::thread acceptThread_;
        std::map<int, SOCKET> clients_;
        mutable std::mutex clientsMutex_;
        int nextClientId_;

        void acceptLoop() {
            while (running_) {
                sockaddr_in clientAddr{};
                int clientAddrLen = sizeof(clientAddr);

                SOCKET clientSocket = accept(listenSocket_, (sockaddr*)&clientAddr, &clientAddrLen);
                if (clientSocket == INVALID_SOCKET) {
                    if (running_) {
                        std::cerr << "accept failed with error\n";
                    }
                    continue;
                }

                int clientId = nextClientId_++;
                std::string clientIP = inet_ntoa(clientAddr.sin_addr);

                std::cout << "Client #" << clientId << " connected from " << clientIP << std::endl;

                {
                    std::lock_guard<std::mutex> lock(clientsMutex_);
                    clients_[clientId] = clientSocket;
                }

                // Start client handler thread
                std::thread(&WebSocketServer::clientHandler, this, clientId, clientSocket).detach();
            }
        }

        bool sendHttpResponse(SOCKET clientSocket, const char* status, const char* mime, const uint8_t* data, size_t len, bool gzip) {
            std::string header = "HTTP/1.1 ";
            header += status;
            header += "\r\nContent-Length: " + std::to_string(len) + "\r\n";
            header += "Content-Type: ";
            header += mime;
            header += "\r\n";
            if (gzip) {
                header += "Content-Encoding: gzip\r\n";
            }
            header += "Cache-Control: no-store\r\n"; // the simulator is for GUI development: F5 always gets the current file
            header += "Connection: close\r\n\r\n";
            send(clientSocket, header.c_str(), (int)header.length(), 0);

            size_t total = 0;
            while (total < len) {
                int sent = send(clientSocket, (const char*)data + total, (int)(len - total), 0);
                if (sent <= 0) return false;
                total += sent;
            }
            return true;
        };

    public:
        /** where the GUI files come from (WebSocketAPI::SetFrontendSource, the --www= start argument of pc_sim):
            a directory on disk = live mode (edit + F5, no rebuild), empty = only the embedded files as on the device */
        static std::string wwwDir;

        /** "live": FrontendFiles/www found from DALHAL_PC_WWW_DIR (absolute, set by pc_simulation/CMakeLists.txt), else
            by walking up from the working directory and from the directory of the exe (.pio/build/pc_sim/program.exe,
            pc_simulation/test.exe) until a directory has src/DALHAL/API/WebSocket/FrontendFiles/www;
            "embedded": "", anything else: that directory */
        static std::string ResolveWwwDir(const std::string& source) {
            namespace fs = std::filesystem;
            if (source == "embedded") return "";
            auto ok = [](const fs::path& d) { std::error_code ec; return fs::exists(d / "index.html", ec); };
            if (source != "live") return ok(source) ? source : "";
        #if defined(DALHAL_PC_WWW_DIR)
            if (ok(DALHAL_PC_WWW_DIR)) return DALHAL_PC_WWW_DIR;
        #endif
            std::vector<fs::path> starts;
            std::error_code ec;
            starts.push_back(fs::current_path(ec));
        #if defined(_WIN32)
            char exe[MAX_PATH];
            DWORD n = GetModuleFileNameA(nullptr, exe, MAX_PATH);
            if (n > 0 && n < MAX_PATH) starts.push_back(fs::path(exe).parent_path());
        #endif
            const fs::path rel = fs::path("src") / "DALHAL" / "API" / "WebSocket" / "FrontendFiles" / "www";
            for (fs::path d : starts) {
                for (int up = 0; up < 8 && !d.empty(); up++) {
                    if (ok(d / rel)) return (d / rel).lexically_normal().generic_string();
                    if (d == d.parent_path()) break; // the root
                    d = d.parent_path();
                }
            }
            return "";
        }
    private:
        static const char* mimeOf(const std::string& path) {
            auto ends = [&](const char* ext) { size_t n = strlen(ext); return path.size() >= n && path.compare(path.size() - n, n, ext) == 0; };
            if (ends(".html")) return "text/html";
            if (ends(".js")) return "application/javascript";
            if (ends(".css")) return "text/css";
            if (ends(".json")) return "application/json";
            if (ends(".svg")) return "image/svg+xml";
            if (ends(".png")) return "image/png";
            if (ends(".jpg") || ends(".jpeg")) return "image/jpeg";
            if (ends(".gif")) return "image/gif";
            if (ends(".ico")) return "image/x-icon";
            return "application/octet-stream";
        }

        /** serves the same virtual frontend files as the device (FrontendFiles/www, gzip where possible) */
        void sendVirtualFile(SOCKET clientSocket, const char* request, const std::string& body) {
            // request line: "GET /path?query HTTP/1.1"
            std::string path;
            const char* start = strchr(request, ' ');
            if (start != nullptr) {
                start++;
                const char* end = start;
                while (*end != '\0' && *end != ' ' && *end != '?' && *end != '\r' && *end != '\n') { end++; }
                path.assign(start, end);
            }
            if (path.empty() || path == "/") { path = "/index.html"; }

            // the simulated LittleFS is the current directory (as /hal/cfg.json = ./hal/cfg.json)
            namespace fs = std::filesystem;
            const fs::path fsRoot = fs::current_path();
            if (path.find("..") == std::string::npos) {
                // /fs?op=list&path=/dir: the folder listing of the device (FS_Json::List), for ext-loader.js
                // /fs?path=/file: GET reads, PUT writes (raw body), DELETE removes a file (the Config tab, extensions)
                // /fs?op=mounts: one littlefs (the Files tab)
                // /fs?op=mkdir&path=/dir: creates a folder (409 when it exists; the unzip of the Files tab)
                // /fs?op=rename&from=&to=: renames a file or a folder (the Extensions tab)
                // the other /fs operations are not simulated
                if (path == "/fs") {
                    std::string query;
                    const char* q = strchr(request, '?');
                    if (q != nullptr) { const char* qe = q + 1; while (*qe && *qe != ' ' && *qe != '\r' && *qe != '\n') qe++; query.assign(q + 1, qe); }
                    auto param = [&](const char* name) -> std::string {
                        const std::string key = std::string(name) + "=";
                        size_t p = 0;
                        while ((p = query.find(key, p)) != std::string::npos) {
                            if (p == 0 || query[p - 1] == '&') {
                                std::string v = query.substr(p + key.size(), query.find('&', p) - p - key.size());
                                std::string out; // %XX decoding
                                for (size_t i = 0; i < v.size(); i++) {
                                    if (v[i] == '%' && i + 2 < v.size()) { out += (char)strtol(v.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; }
                                    else out += (v[i] == '+') ? ' ' : v[i];
                                }
                                return out;
                            }
                            p += key.size();
                        }
                        return "";
                    };
                    const std::string dirPath = param("path");
                    std::error_code ec;
                    const std::string method(request, strcspn(request, " "));
                    if (param("op") == "mounts") { // one simulated littlefs (the current directory), sizes made up
                        const char* msg = "[{\"fs\":\"littlefs\",\"total\":4194304,\"used\":0}]";
                        sendHttpResponse(clientSocket, "200 OK", "application/json", (const uint8_t*)msg, strlen(msg), false);
                        return;
                    }
                    if (param("op") == "mkdir" && !dirPath.empty() && dirPath.find("..") == std::string::npos) {
                        const fs::path d = fsRoot / fs::path(dirPath.substr(dirPath[0] == '/' ? 1 : 0));
                        const bool existed = fs::exists(d, ec);
                        const bool ok = !existed && fs::create_directories(d, ec);
                        const char* msg = existed ? "exists" : ok ? "{\"ok\":true}" : "could not create";
                        sendHttpResponse(clientSocket, existed ? "409 Conflict" : ok ? "200 OK" : "500 Internal Server Error", ok ? "application/json" : "text/plain", (const uint8_t*)msg, strlen(msg), false);
                        return;
                    }
                    if (param("op") == "rename") { // from, to (a file or a folder; the Extensions tab turns one off with it)
                        const std::string from = param("from"), to = param("to");
                        bool ok = !from.empty() && !to.empty() && from.find("..") == std::string::npos && to.find("..") == std::string::npos;
                        const fs::path a = fsRoot / fs::path(ok ? from.substr(from[0] == '/' ? 1 : 0) : "");
                        const fs::path b = fsRoot / fs::path(ok ? to.substr(to[0] == '/' ? 1 : 0) : "");
                        if (ok && (!fs::exists(a, ec) || fs::exists(b, ec))) ok = false;
                        if (ok) { fs::rename(a, b, ec); ok = !ec; }
                        const char* msg = ok ? "{\"ok\":true}" : "rename failed";
                        sendHttpResponse(clientSocket, ok ? "200 OK" : "409 Conflict", ok ? "application/json" : "text/plain", (const uint8_t*)msg, strlen(msg), false);
                        return;
                    }
                    if (param("op").empty() && !dirPath.empty() && dirPath.find("..") == std::string::npos) {
                        const fs::path file = fsRoot / fs::path(dirPath.substr(dirPath[0] == '/' ? 1 : 0));
                        if (method == "GET") {
                            std::ifstream in(file, std::ios::binary);
                            if (!in || fs::is_directory(file, ec)) { const char* msg = "file not found"; sendHttpResponse(clientSocket, "404 Not Found", "text/plain", (const uint8_t*)msg, strlen(msg), false); return; }
                            std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                            sendHttpResponse(clientSocket, "200 OK", mimeOf(dirPath), (const uint8_t*)data.data(), data.size(), false);
                            return;
                        }
                        if (method == "PUT" || method == "POST") {
                            fs::create_directories(file.parent_path(), ec);
                            std::ofstream out(file, std::ios::binary | std::ios::trunc);
                            if (!out) { const char* msg = "could not write"; sendHttpResponse(clientSocket, "500 Internal Server Error", "text/plain", (const uint8_t*)msg, strlen(msg), false); return; }
                            out.write(body.data(), (std::streamsize)body.size());
                            const char* msg = "{\"ok\":true}";
                            sendHttpResponse(clientSocket, "200 OK", "application/json", (const uint8_t*)msg, strlen(msg), false);
                            return;
                        }
                        if (method == "DELETE") {
                            bool ok = fs::remove(file, ec);
                            const char* msg = ok ? "{\"ok\":true}" : "file not found";
                            sendHttpResponse(clientSocket, ok ? "200 OK" : "404 Not Found", ok ? "application/json" : "text/plain", (const uint8_t*)msg, strlen(msg), false);
                            return;
                        }
                    }
                    const fs::path dir = fsRoot / fs::path(dirPath.empty() ? "" : dirPath.substr(dirPath[0] == '/' ? 1 : 0));
                    if (param("op") != "list" || dirPath.find("..") != std::string::npos || !fs::is_directory(dir, ec)) {
                        const char* msg = "not found (pc_sim: only /fs?op=list)";
                        sendHttpResponse(clientSocket, "404 Not Found", "text/plain", (const uint8_t*)msg, strlen(msg), false);
                        return;
                    }
                    std::string json = "[";
                    for (const auto& e : fs::directory_iterator(dir, ec)) {
                        if (json.size() > 1) json += ",";
                        const bool isDir = e.is_directory(ec);
                        json += "{\"name\":\"" + e.path().filename().string() + "\",\"dir\":" + (isDir ? "true" : "false");
                        if (!isDir) json += ",\"size\":" + std::to_string((unsigned long long)e.file_size(ec));
                        json += "}";
                    }
                    json += "]";
                    sendHttpResponse(clientSocket, "200 OK", "application/json", (const uint8_t*)json.data(), json.size(), false);
                    return;
                }
                // a file in LittleFS /api/ overrides the built in frontend, as on the devices (extensions: /api/ext/..)
                std::ifstream f(fsRoot / fs::path("api" + path), std::ios::binary);
                if (f) {
                    std::string body((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                    sendHttpResponse(clientSocket, "200 OK", mimeOf(path), (const uint8_t*)body.data(), body.size(), false);
                    return;
                }
            }

            // live mode: the file straight from the www directory on disk (edit + F5, no rebuild), also new files that
            // are not embedded yet; the embedded files below when it is not there (or --www=embedded)
            if (!wwwDir.empty() && path.find("..") == std::string::npos) {
                std::ifstream f(wwwDir + path, std::ios::binary);
                if (f) {
                    std::string body((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                    sendHttpResponse(clientSocket, "200 OK", mimeOf(path), (const uint8_t*)body.data(), body.size(), false);
                    return;
                }
            }

            ZeroCopyString zcFilePath(path.c_str() + 1, path.length() - 1); // without leading '/'
            const ApiVirtualFile* vFile = GetApiVirtualFile(zcFilePath);
            if (vFile == nullptr) {
                const char* msg = "file not found";
                sendHttpResponse(clientSocket, "404 Not Found", "text/plain", (const uint8_t*)msg, strlen(msg), false);
                return;
            }
            sendHttpResponse(clientSocket, "200 OK", vFile->mime, vFile->data, vFile->size, vFile->gzip);
        }

        void clientHandler(int clientId, SOCKET clientSocket) {
            char buffer[4096];

            // Receive WebSocket upgrade request
            int recvResult = recv(clientSocket, buffer, sizeof(buffer) - 1, 0);

            if (recvResult > 0) {
                buffer[recvResult] = '\0';
                printf("RX: %.*s\n", recvResult, buffer);

                // Parse HTTP upgrade request
                if (strstr(buffer, "Upgrade: websocket")) {
                    // Extract Sec-WebSocket-Key
                    std::string key = extractWebSocketKey(buffer);
                    if (!key.empty()) {
                        // Send WebSocket upgrade response
                        std::string upgradeResponse = generateWebSocketUpgrade(key);
                        printf("TX: %.*s\n", upgradeResponse.length(), upgradeResponse.c_str());
                        send(clientSocket, upgradeResponse.c_str(), (int)upgradeResponse.length(), 0);
                    }
                } else {
                    // a plain HTTP request: the rest of the body (Content-Length), for the simulated /fs writes
                    std::string req(buffer, recvResult);
                    std::string body;
                    size_t headEnd = req.find("\r\n\r\n");
                    if (headEnd != std::string::npos) {
                        size_t len = 0;
                        const char* cl = strstr(req.c_str(), "Content-Length:");
                        if (cl == nullptr) cl = strstr(req.c_str(), "content-length:");
                        if (cl != nullptr) len = strtoul(cl + 15, nullptr, 10);
                        body = req.substr(headEnd + 4);
                        while (body.size() < len) {
                            int n = recv(clientSocket, buffer, sizeof(buffer), 0);
                            if (n <= 0) break;
                            body.append(buffer, n);
                        }
                        if (body.size() > len) body.resize(len);
                    }
                    sendVirtualFile(clientSocket, req.c_str(), body);
                }
            }

            // Message loop: the frames out of a receive buffer (a frame can come in parts, or several in one recv)
            std::string rx;
            bool closed = false;
            while (running_ && !closed) {
                recvResult = recv(clientSocket, buffer, sizeof(buffer), 0);

                if (recvResult > 0) {
                    rx.append(buffer, (size_t)recvResult);
                    std::string message;
                    int opcode = 0;
                    while (takeWebSocketFrame(rx, message, opcode)) {
                        if (opcode == 0x8) { closed = true; break; } // close
                        if (opcode != 0x1 && opcode != 0x2) continue; // ping/pong/continuation: not used by the frontend
                        const bool binary = opcode == 0x2; // an upload part (DALHAL_FsCommands.h)
                        if (binary) std::cout << "Client #" << clientId << " RX: binary " << message.size() << " bytes" << std::endl;
                        else std::cout << "Client #" << clientId << " RX: " << message << std::endl;

                        CommandExecutor_LOCK_QUEUE();
                        CommandExecutor::g_pending.push({
                            std::move(message),
                            [clientId, this](const ZeroCopyString& body, CmdCbType type) -> bool {
                                // sendToClient(int clientId, const std::string& msg, DALHAL::CmdCbType type)
                                std::string cmd = body.ToString();
                                return sendToClient(clientId, cmd, type);
                            },
                            binary
                        });
                        CommandExecutor_UNLOCK_QUEUE();
                        message.clear();
                    }
                }
                else if (recvResult == 0) {
                    std::cout << "Client #" << clientId << " disconnected\n";
                    break;
                }
                else {
                    std::cerr << "recv failed\n";
                    break;
                }
            }

            // Cleanup
            {
                std::lock_guard<std::mutex> lock(clientsMutex_);
                clients_.erase(clientId);
            }

            closesocket(clientSocket);
        }

        /** takes the first complete frame out of rx (client frames are masked), false when it is not complete yet */
        static bool takeWebSocketFrame(std::string& rx, std::string& out, int& opcode) {
            if (rx.size() < 2) return false;
            const unsigned char* d = (const unsigned char*)rx.data();
            opcode = d[0] & 0x0f;
            const bool masked = (d[1] & 0x80) != 0;
            uint64_t len = d[1] & 0x7f;
            size_t pos = 2;
            if (len == 126) {
                if (rx.size() < 4) return false;
                len = ((uint64_t)d[2] << 8) | d[3];
                pos = 4;
            } else if (len == 127) {
                if (rx.size() < 10) return false;
                len = 0;
                for (int i = 0; i < 8; i++) len = (len << 8) | d[2 + i];
                pos = 10;
            }
            unsigned char mask[4] = {0, 0, 0, 0};
            if (masked) {
                if (rx.size() < pos + 4) return false;
                std::memcpy(mask, d + pos, 4);
                pos += 4;
            }
            if (rx.size() < pos + len) return false;
            out.resize((size_t)len);
            for (size_t i = 0; i < (size_t)len; i++) out[i] = (char)(d[pos + i] ^ mask[i % 4]);
            rx.erase(0, pos + (size_t)len);
            return true;
        }

        // WebSocket frame encoding
        void sendWebSocketFrame(SOCKET socket, const std::string& message, CmdCbType type) {
            std::vector<unsigned char> frame;
            
            // text = 0x81, binary = 0x82
            unsigned char opcode = (type == CmdCbType::Data) ? 0x82 : 0x81;
            frame.push_back(opcode);

            size_t msgLen = message.length();
            if (msgLen < 126) {
                frame.push_back((unsigned char)msgLen);
            } else if (msgLen < 65536) {
                frame.push_back(126);
                frame.push_back((msgLen >> 8) & 0xff);
                frame.push_back(msgLen & 0xff);
            }
            frame.insert(frame.end(), message.begin(), message.end());
            send(socket, (char*)frame.data(), (int)frame.size(), 0);
        }

        std::string extractWebSocketKey(const char* request) {
            const char* keyStart = strstr(request, "Sec-WebSocket-Key: ");
            if (!keyStart) return "";

            keyStart += strlen("Sec-WebSocket-Key: ");
            std::string key(keyStart, 24);  // Key is always 24 chars
            return key;
        }

        std::string sha1Base64(const std::string& input) {
            BCRYPT_ALG_HANDLE hAlg = nullptr;
            BCRYPT_HASH_HANDLE hHash = nullptr;
            DWORD hashLen = 20; // SHA1 is always 20 bytes
            std::vector<uint8_t> hash(hashLen);

            BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA1_ALGORITHM, nullptr, 0);
            BCryptCreateHash(hAlg, &hHash, nullptr, 0, nullptr, 0, 0);
            BCryptHashData(hHash, (PUCHAR)input.c_str(), (ULONG)input.size(), 0);
            BCryptFinishHash(hHash, hash.data(), hashLen, 0);
            BCryptDestroyHash(hHash);
            BCryptCloseAlgorithmProvider(hAlg, 0);

            // Base64 encode
            static const char* b64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            std::string out;
            for (size_t i = 0; i < 20; i += 3) {
                uint32_t n = hash[i] << 16;
                if (i+1 < 20) n |= hash[i+1] << 8;
                if (i+2 < 20) n |= hash[i+2];
                out += b64[(n >> 18) & 63];
                out += b64[(n >> 12) & 63];
                out += (i+1 < 20) ? b64[(n >> 6) & 63] : '=';
                out += (i+2 < 20) ? b64[n & 63] : '=';
            }
            return out;
        }

        std::string generateWebSocketUpgrade(const std::string& key) {
            std::string accept = sha1Base64(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
            return 
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                "Sec-WebSocket-Accept: " + accept + "\r\n"
                "\r\n";
        }
    };

    // Static members
    std::unique_ptr<WebSocketServer> WebSocketAPI::server = nullptr;
    std::mutex WebSocketAPI::serverMutex;
    std::string WebSocketServer::wwwDir;
    static std::string frontendSource = "live";

    void WebSocketAPI::SetFrontendSource(const std::string& source) {
        frontendSource = source.empty() ? "live" : source;
    }

    void WebSocketAPI::setup(int port) {
        std::lock_guard<std::mutex> lock(serverMutex);
        if (!server) {
            server = std::make_unique<WebSocketServer>(port);
            server->start();
            WebSocketServer::wwwDir = WebSocketServer::ResolveWwwDir(frontendSource);
            std::cout << "GUI: http://127.0.0.1:" << port << "/  files: ";
            if (!WebSocketServer::wwwDir.empty()) std::cout << "live from " << WebSocketServer::wwwDir << " (edit + F5)";
            else if (frontendSource == "embedded") std::cout << "embedded (--www=embedded)";
            else std::cout << "embedded, --www=" << frontendSource << ": no index.html there (started outside the repo?)";
            std::cout << std::endl;
        }
    }

    void WebSocketAPI::shutdown() {
        std::lock_guard<std::mutex> lock(serverMutex);
        if (server) {
            server->stop();
            server.reset();
        }
    }

    bool WebSocketAPI::isRunning() {
        std::lock_guard<std::mutex> lock(serverMutex);
        return server && server->isRunning();
    }

    int WebSocketAPI::getClientCount() {
        std::lock_guard<std::mutex> lock(serverMutex);
        return server ? server->getClientCount() : 0;
    }

    void WebSocketAPI::Broadcast(const std::string& msg) {
        std::lock_guard<std::mutex> lock(serverMutex);
        if (server) {
            server->broadcastMessage(msg);
        }
    }

    void WebSocketAPI::Broadcast(const char* msg) {
        Broadcast(std::string(msg));
    }

    void WebSocketAPI::Broadcast(const char* source, const char* msg) {
        std::string combined = std::string(source) + msg;
        Broadcast(combined);
    }

    bool WebSocketAPI::BroadcastCb(const ZeroCopyString& zcStr, CmdCbType type) {
        //printf("WebSocketAPI::BroadcastCb was called:%.*s", zcStr.Length(), zcStr.start);
        Broadcast(zcStr.ToString());
        return true;
    }

    void WebSocketAPI::broadcastMessage(const std::string& msg) {
        Broadcast(msg);
    }

}

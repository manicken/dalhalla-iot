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
#include <System/Platform/Platform.h>
// ESPAsyncWebServer, Arduino backend only (the other backends: DALHAL_WebSocketAPI_Backend.h)
#if defined(DALHAL_HAS_ASYNC_WEBSERVER)




#include "DALHAL_WebSocketAPI.h"
#if defined(ESP32)
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#endif

#include <DALHAL/API/DALHAL_CommandExecutor.h>
#include <DALHAL/API/DALHAL_SerialFramed.h> // the pushed messages also go to the framed serial mode
#include <map>
#include <string>

// longest WebSocket text message accepted (a command line, a script sent to hal/scripts/check), as the ESP-IDF version
#define DALHAL_WS_MAX_MESSAGE_LENGTH (16 * 1024)

#include <DALHAL/Support/DALHAL_Logger.h>

#include <LittleFS.h>
//#include "FrontendFiles/DALHAL_WebSocketAPI_httpFile.h"


#include "FrontendFiles/DALHAL_VirtualFile.h"
#include "FrontendFiles/DALHAL_FileList.h"
#include <System/HttpServer.h>

namespace DALHAL {

    /** the parts of a message that is bigger than one TCP packet, per client, until it is complete */
    static std::map<uint32_t, std::string> rxParts;

    AsyncWebServer* WebSocketAPI::asyncWebserver = nullptr;
    AsyncWebSocket* WebSocketAPI::asyncWebSocket = nullptr;
    bool WebSocketAPI::failsafeMode = false;

    void WebSocketAPI::onWsEvent(AsyncWebSocket *server, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data, size_t len)
    {
        //Serial.println("onWsEvent");

        switch (type) {

        case WS_EVT_CONNECT:
            Serial.print(F("WS client #"));
            Serial.print(client->id());
            Serial.print(F(" connected from "));
            {
                const IPAddress ip = client->remoteIP(); // no toString() on every core (Teensy)
                char text[16];
                snprintf(text, sizeof(text), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
                Serial.print(text);
            }
            Serial.println();
            
            if (failsafeMode) {
                client->text(F("failsafe/recovery mode is active"));
            } else {
                client->text(F("normal mode"));
            }
            break;

        case WS_EVT_DISCONNECT:
            Serial.print(F("WS client #"));
            Serial.print(client->id());
            Serial.print(F(" disconnected"));
            rxParts.erase(client->id());
            
            break;

        case WS_EVT_DATA: {
            AwsFrameInfo *info = (AwsFrameInfo*)arg;

            std::string cmd;
            // a binary message: an upload part (DALHAL_FsCommands.h), the bytes go to the queue as they are
            const bool binary = info->message_opcode == WS_BINARY;
            if (info->message_opcode != WS_TEXT && !binary) return;
            if (info->final && info->index == 0 && info->len == len) {
                cmd.assign((char*)data, len); // the usual case: the whole message at once
            } else {
                // a bigger message comes in parts (info->index = offset in the frame, info->len = frame length)
                std::string& part = rxParts[client->id()];
                if (info->index == 0 && info->num == 0) part.clear();
                if (part.size() + len > DALHAL_WS_MAX_MESSAGE_LENGTH) {
                    Serial.println(F("WS message too long, ignored"));
                    rxParts.erase(client->id());
                    return;
                }
                part.append((char*)data, len);
                if (info->index + len < info->len || !info->final) return; // more to come
                cmd = std::move(part);
                rxParts.erase(client->id());
            }
            //Serial.printf("WS RX: %s\n", cmd.c_str());
            // absolute failsafe command, handled here as the command queue may be the thing that hangs: on ESP32
            // AsyncWebServer runs in its own task, so this works even when the main loop hangs (on Teensy the web
            // server runs in the loop, there the watchdog covers a hang and this is a way into failsafe mode)
            ZeroCopyString zcCmd(cmd.c_str());
            if (!binary && zcCmd.EqualsIC(F("system/EnterRecoveryMode"))) {
                Platform::Abort("******** FORCED_RECOVERY ********");
            }
            //client->text("ACK");
            uint32_t clientId = client->id();

            CommandExecutor_LOCK_QUEUE();
            CommandExecutor::g_pending.push({
                std::move(cmd),
                [clientId](const ZeroCopyString& body, CmdCbType type) -> bool {
                    
                    AsyncWebSocketClient* c = asyncWebSocket->client(clientId);

                    if (!c) {
                        GlobalLogger.Error(F("client gone while WebSocket write"));
                        Serial.println(F("client gone while WebSocket write"));
                        return false;                 // client gone
                    }
                    //bool abortSend = false;
                    uint32_t retryCount = 0;
                    while (!c->canSend()) {
                        delay(1);
                        retryCount++;
                        if (retryCount > 10000) {
                            //abortSend = true;
                            GlobalLogger.Error(F("client could not write WebSocket data"));
                            Serial.println(F("client could not write WebSocket data"));
                            return false;
                        }
                    }      // TCP buffer full / closing
                    if (body.IsFlash()) {
                        // F("...") string on ESP8266, the library copies it straight from flash into its send buffer
                        const __FlashStringHelper* fstr = reinterpret_cast<const __FlashStringHelper*>(body.start);
                        if (type == CmdCbType::Control) c->text(fstr);
                        else if (type == CmdCbType::Data) c->binary(fstr, body.Length());
                    } else if (type == CmdCbType::Control) {
                        // send control as text
                        c->text(body.start, body.Length());
                    } else if (type == CmdCbType::Data) {
                        // send data as binary to make it separate from control
                        c->binary(body.start, body.Length());
                    }
                    return true;
                },
                binary
            });
            CommandExecutor_UNLOCK_QUEUE();

            break;
        }

        case WS_EVT_ERROR:
            Serial.println(F("WS error"));
            break;

        case WS_EVT_PONG:
            Serial.println(F("WS_EVT_PONG"));
            break;

        default:
            Serial.println(F("WS unknown type"));
            break;
        }
    }

    /*void WebSocketAPI::GetRootPage_Handler(AsyncWebServerRequest* request) {

        const __FlashStringHelper* path = F("/api/index.html");

        if (LittleFS.exists(path)) {
            request->send(LittleFS, path, F("text/html"));
            return;
        }

        request->send_P(200, F("text/html"), HTML_WS_CONSOLE);
    }*/

    void WebSocketAPI::GetAnyFile_Handler(AsyncWebServerRequest* request) {
        const String& url = request->url();
        const bool isRoot = url.length() == 1;

        String path;
        // avoid heap fragmentation
        path.reserve(5 + (isRoot ? sizeof("/index.html") : url.length()));

        // /failsafe/ is always the built in frontend, a LittleFS /api/ override can not hide it
        if (url == F("/failsafe")) { // the page loads its files relative to its folder: needs the trailing /
            request->redirect(F("/failsafe/"));
            return;
        }
        const bool isFailsafe = url.startsWith(F("/failsafe/"));

        if (isFailsafe == false) {
            path = F("/api");
            if (isRoot) {
                path += F("/index.html");
            } else {
                path += url;
            }
        }

        if (isFailsafe == false && LittleFS.exists(path)) {
            request->send(LittleFS, path);
        } else {
            
            ZeroCopyString zcFilePath = isRoot ? "index.html" : url.c_str(); // the built in frontend at /
            
            if (isFailsafe == false) {
                if (zcFilePath.StartsWith('/')) {
                    zcFilePath.start++;
                }
            } else if (url.length() == sizeof("/failsafe/") - 1) {
                zcFilePath = "index.html"; // /failsafe/
            } else {
                zcFilePath.start += sizeof("/failsafe/") - 1; // after the /
            }
            const ApiVirtualFile* vFile = GetApiVirtualFile(zcFilePath);
            if (vFile == nullptr && isFailsafe) { // only the built in files
                request->send(404, F("text/plain"), F("404: Not Found"));
                return;
            }
            if (vFile == nullptr) {
                // any other LittleFS file (own pages), a folder gives its index.htm
                if (!isRoot) {
                    String fsPath = url;
                    File f = LittleFS.open(fsPath, "r");
                    if (f && f.isDirectory()) fsPath += fsPath.endsWith("/") ? F("index.htm") : F("/index.htm");
                    f.close();
                    if (LittleFS.exists(fsPath)) {
                        request->send(LittleFS, fsPath);
                        return;
                    }
                }
                request->send(404, F("text/plain"), F("404: Not Found"));
                return;
            }
            AsyncWebServerResponse* response = request->beginResponse_P(200, FPSTR(vFile->mime), vFile->data, vFile->size);
            if (vFile->gzip) {
                response->addHeader(F("Content-Encoding"), F("gzip"));
            }
            request->send(response);
        }
    }

    void WebSocketAPI::setup(bool failsafeMode) {
        WebSocketAPI::failsafeMode = failsafeMode;
        if (asyncWebSocket != nullptr) {
            // already on the server, its owner (main.cpp / failsafe) (re)starts it
            asyncWebSocket->cleanupClients();
            return;
        }
        // the shared server on port 80 (System/HttpServer.h), no own server any more
        asyncWebserver = &HttpServer::Get();
        asyncWebSocket = new AsyncWebSocket("/ws");
        asyncWebSocket->onEvent(onWsEvent);
        asyncWebserver->addHandler(asyncWebSocket);
        // GET of anything no route took: LittleFS /api/ override, built in frontend, other LittleFS files, 404
        asyncWebserver->onNotFound(GetAnyFile_Handler);
        asyncWebSocket->enable(true);

    }


    bool WebSocketAPI::Broadcast(const char* msg, size_t len, CmdCbType type) {
        SerialFramed::Broadcast(msg, len, type); // a client over the serial port (no-op when it is not on)
        if (asyncWebSocket == nullptr) return false;
        if (asyncWebSocket->availableForWriteAll()) {
            if (type == CmdCbType::Control) {
                asyncWebSocket->textAll(msg, len);
                return true;
            } else if (type == CmdCbType::Data) {
                // send data as binary to make it separate from control
                asyncWebSocket->binaryAll(msg, len);
                return true;
            }
        }
        return false;
    }

    bool WebSocketAPI::Broadcast(std::string &msg, CmdCbType type) {
        return Broadcast(msg.c_str(), msg.length(), type);
    }
    bool WebSocketAPI::Broadcast(const char* msg, CmdCbType type) {
        return Broadcast(msg, strlen(msg), type);
    }
    bool WebSocketAPI::Broadcast(const ZeroCopyString& zcStr, CmdCbType type) {
        if (zcStr.IsFlash()) { // only possible on ESP8266
            std::string ramCopy = zcStr.ToString();
            return Broadcast(ramCopy.c_str(), ramCopy.length(), type);
        }
        return Broadcast(zcStr.start, zcStr.Length(), type);
    }
    bool WebSocketAPI::BroadcastCb(const ZeroCopyString& zcStr, CmdCbType type) {
        return Broadcast(zcStr, type);
    }
    bool WebSocketAPI::Broadcast(const char* source, const char* msg, CmdCbType type) {
        std::string msgStr; // also without a WebSocket client: the framed serial mode may be on
        msgStr.reserve(strlen(source) + strlen(msg) + 2);
        msgStr.append(source);
        msgStr.append(msg);
        return Broadcast(msgStr.c_str(), msgStr.length(), type);
    }

}
#endif
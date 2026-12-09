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

#include "rc_serial.h"
#include "rc_net.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <sdkconfig.h>
#include "esp_wifi.h"
#if CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG
#include "hal/usb_serial_jtag_ll.h"
#endif

namespace Recovery {
namespace SerialCmd {

    // wifi/set_b64 with a 32 char SSID and a 64 char password is ~150 chars
    static constexpr uint32_t LINE_SIZE = 256;
    static constexpr uint16_t SCAN_MAX = 30;
    static char line[LINE_SIZE];
    static uint32_t lineLen = 0;
    static bool lineOverflow = false;

    /** one received char, -1 when there is none (both sources are non blocking) */
    static int ReadChar() {
        const int c = fgetc(stdin); // the console UART (VFS without driver: EOF when nothing is there)
        if (c != EOF) return c;
        clearerr(stdin);
#if CONFIG_ESP_CONSOLE_SECONDARY_USB_SERIAL_JTAG
        // the secondary console is output only in ESP-IDF: its receive FIFO is read here (as DALHAL's Serial)
        uint8_t b;
        if (usb_serial_jtag_ll_rxfifo_data_available() && usb_serial_jtag_ll_read_rxfifo(&b, 1) == 1) return b;
#endif
        return -1;
    }

    static const char B64URL[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

    /** base64url without padding into out (size outSize, terminated) */
    static void B64UrlEncode(const uint8_t* in, uint32_t len, char* out, uint32_t outSize) {
        uint32_t o = 0;
        for (uint32_t i = 0; i < len && o + 4 < outSize; i += 3) {
            const uint32_t n = ((uint32_t)in[i] << 16) | (i + 1 < len ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < len ? in[i + 2] : 0);
            out[o++] = B64URL[(n >> 18) & 63];
            out[o++] = B64URL[(n >> 12) & 63];
            if (i + 1 < len) out[o++] = B64URL[(n >> 6) & 63];
            if (i + 2 < len) out[o++] = B64URL[n & 63];
        }
        out[o] = 0;
    }

    static int B64Value(char c) {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '-' || c == '+') return 62;
        if (c == '_' || c == '/') return 63;
        return -1;
    }

    /** base64url (padding allowed) into out (terminated): the length, -1 = invalid char, -2 = longer than max */
    static int B64UrlDecode(const char* in, uint32_t inLen, char* out, uint32_t max) {
        uint32_t bits = 0, nbits = 0, o = 0;
        for (uint32_t i = 0; i < inLen; i++) {
            if (in[i] == '=') break;
            const int v = B64Value(in[i]);
            if (v < 0) return -1;
            bits = (bits << 6) | (uint32_t)v;
            nbits += 6;
            if (nbits >= 8) {
                nbits -= 8;
                if (o >= max) return -2;
                out[o++] = (char)((bits >> nbits) & 0xFF);
            }
        }
        out[o] = 0;
        return (int)o;
    }

    static const char* EncName(wifi_auth_mode_t m) {
        switch (m) {
            case WIFI_AUTH_OPEN: return "OPEN";
            case WIFI_AUTH_WEP: return "WEP";
            case WIFI_AUTH_WPA_PSK: return "WPA";
            case WIFI_AUTH_WPA2_PSK: return "WPA2";
            case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
            case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-E";
            case WIFI_AUTH_WPA3_PSK: return "WPA3";
            case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
            default: return "UNK";
        }
    }

    static void Scan() {
        static wifi_ap_record_t recs[SCAN_MAX]; // ~2.6 KB, not on the stack of the main task
        // the scan first, the answer after it: no WiFi log line can come in the middle of the answer
        const int n = Net::Scan(recs, SCAN_MAX);
        printf("{\"type\":\"start_chunked\"}\r\n[");
        for (int i = 0; i < n; i++) {
            char ssid[48];
            B64UrlEncode(recs[i].ssid, (uint32_t)strnlen((const char*)recs[i].ssid, sizeof(recs[i].ssid)), ssid, sizeof(ssid));
            printf("%s{\"ssid\":\"%s\",\"ch\":%u,\"freq\":%u,\"rssi\":%d,\"encryption\":\"%s\"}", i ? "," : "", ssid,
                   (unsigned)recs[i].primary, recs[i].primary <= 14 ? 2400u : 5000u, (int)recs[i].rssi, EncName(recs[i].authmode));
        }
        printf("]\r\n{\"type\":\"end_chunked\",\"tag\":\"wifi/scan\",\"dataType\":\"json\"}\r\n");
    }

    static void SetB64(const char* args) {
        const char* colon = strchr(args, ':');
        if (colon == nullptr) { printf("wifi/set_b64/error/missingparams\r\n"); return; }
        char ssid[33], pass[65];
        const int ssidLen = B64UrlDecode(args, (uint32_t)(colon - args), ssid, sizeof(ssid) - 1);
        const int passLen = B64UrlDecode(colon + 1, (uint32_t)strlen(colon + 1), pass, sizeof(pass) - 1);
        if (ssidLen == 0) { printf("wifi/set_b64/error/ssid/empty\r\n"); return; }
        if (ssidLen == -1) { printf("wifi/set_b64/error/ssid/invalidchar\r\n"); return; }
        if (ssidLen == -2) { printf("wifi/set_b64/error/ssid/long\r\n"); return; }
        if (passLen == -1) { printf("wifi/set_b64/error/pass/invalidchar\r\n"); return; }
        if (passLen == -2) { printf("wifi/set_b64/error/pass/long\r\n"); return; }
        fputs(Net::SetWiFi(ssid, pass) ? "wifi/set_b64/OK\r\n" : "wifi/set_b64/FAIL\r\n", stdout);
    }

    static void Execute() {
        // trims spaces at both ends
        char* cmd = line;
        while (*cmd == ' ' || *cmd == '\t') cmd++;
        size_t len = strlen(cmd);
        while (len > 0 && (cmd[len - 1] == ' ' || cmd[len - 1] == '\t')) cmd[--len] = 0;
        if (len == 0) return;
        static const char SET_B64[] = "wifi/set_b64/";
        if (strcmp(cmd, "wifi/scan") == 0) Scan();
        else if (strncmp(cmd, SET_B64, sizeof(SET_B64) - 1) == 0) SetB64(cmd + sizeof(SET_B64) - 1);
        else printf("recovery: unknown command \"%s\" (wifi/scan, wifi/set_b64/<ssid>:<password> in base64url)\r\n", cmd);
    }

    void Loop() {
        for (int c = ReadChar(); c >= 0; c = ReadChar()) {
            if (c == '\r' || c == '\n') { // CR, LF or CRLF (an empty line is ignored)
                if (lineOverflow) printf("recovery: serial line longer than %lu chars, discarded\r\n", (unsigned long)(LINE_SIZE - 1));
                else { line[lineLen] = 0; Execute(); }
                lineLen = 0;
                lineOverflow = false;
                continue;
            }
            if (lineLen < LINE_SIZE - 1) line[lineLen++] = (char)c;
            else lineOverflow = true;
        }
    }
}
}

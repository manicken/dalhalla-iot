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

// The pixel output of Adafruit_NeoPixel (and so of WS2812FX) on ESP-IDF: espInit/espShow, which the library
// calls on ESP32, on the ESP-IDF RMT TX driver (driver/rmt_tx.h, IDF 5.x). On Arduino the library's own esp.c
// (Arduino RMT HAL) is used, this file is not built there.
//
// RMT channels are a limited resource (ESP32 8, C3/C6 2 TX): one channel per pin, created at the first show
// and given back when the strip is deleted (the Adafruit_NeoPixel destructor shows 0 bytes, see the
// ARDUINO_ARCH_ESP32 define for Adafruit_NeoPixel.cpp in targets/esp-idf). When no channel is free the ESP-IDF
// driver refuses it: logged once, that strip stays dark, everything else keeps running.
#include <System/Platform/Platform.h>
#if defined(DALHAL_BACKEND_ESPIDF)

#include <driver/rmt_tx.h>
#include <freertos/FreeRTOS.h>
#include <soc/soc_caps.h>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>

namespace {

    constexpr uint32_t RMT_RESOLUTION_HZ = 10 * 1000 * 1000; // 0.1 us per tick
    constexpr int MAX_STRIPS = 8;      // more than any chip has RMT TX channels
    constexpr int TX_TIMEOUT_MS = 100; // 1000 RGB leds take 30 ms

    struct Strip {
        int pin = -1;
        bool is800k = true;
        bool failed = false; // no channel: not tried again on every show (log spam), until released
        rmt_channel_handle_t channel = nullptr;
        rmt_encoder_handle_t encoder = nullptr;
    };
    Strip strips[MAX_STRIPS];

    int channelsInUse() {
        int n = 0;
        for (const Strip& s : strips) if (s.channel) n++;
        return n;
    }

    /** the WS2812 bit timing (as Adafruit esp.c): 800 kHz T0H 0.4 T0L 0.85 T1H 0.8 T1L 0.45 us, 400 kHz 0.5/2.0/1.2/1.3 */
    esp_err_t newEncoder(bool is800k, rmt_encoder_handle_t* out) {
        rmt_bytes_encoder_config_t cfg = {};
        cfg.bit0.level0 = 1; cfg.bit0.duration0 = is800k ? 4 : 5;
        cfg.bit0.level1 = 0; cfg.bit0.duration1 = is800k ? 9 : 20;
        cfg.bit1.level0 = 1; cfg.bit1.duration0 = is800k ? 8 : 12;
        cfg.bit1.level1 = 0; cfg.bit1.duration1 = is800k ? 5 : 13;
        cfg.flags.msb_first = 1;
        return rmt_new_bytes_encoder(&cfg, out);
    }

    void release(Strip& s) {
        if (s.channel) {
            rmt_disable(s.channel);
            rmt_del_channel(s.channel);
        }
        if (s.encoder) rmt_del_encoder(s.encoder);
        s = Strip();
    }

    Strip* stripFor(int pin, bool create) {
        for (Strip& s : strips) if (s.pin == pin) return &s;
        if (!create) return nullptr;
        for (Strip& s : strips) if (s.pin < 0) { s.pin = pin; return &s; }
        return nullptr;
    }

    bool open(Strip& s, bool is800k) {
        rmt_tx_channel_config_t cfg = {};
        cfg.gpio_num = (gpio_num_t)s.pin;
        cfg.clk_src = RMT_CLK_SRC_DEFAULT;
        cfg.resolution_hz = RMT_RESOLUTION_HZ;
        cfg.mem_block_symbols = SOC_RMT_MEM_WORDS_PER_CHANNEL; // one block, refilled by the interrupt
        cfg.trans_queue_depth = 1;
        esp_err_t err = rmt_new_tx_channel(&cfg, &s.channel);
        if (err == ESP_OK) err = rmt_enable(s.channel);
        if (err == ESP_OK) err = newEncoder(is800k, &s.encoder);
        if (err != ESP_OK) {
            int pin = s.pin;
            release(s);
            s.pin = pin;
            s.failed = true;
            std::string msg = "pin " + std::to_string(pin) + ": " + esp_err_to_name(err) + ", RMT channels used by WS2812: " + std::to_string(channelsInUse());
            GlobalLogger.Error(F("WS2812 got no RMT TX channel: "), msg.c_str());
            return false;
        }
        s.is800k = is800k;
        std::string msg = "pin " + std::to_string(s.pin) + (is800k ? ", 800 kHz" : ", 400 kHz") + ", RMT channels used by WS2812: " + std::to_string(channelsInUse());
        GlobalLogger.Info(F("WS2812 RMT TX channel opened: "), msg.c_str());
        return true;
    }

}

/** called by the Adafruit_NeoPixel constructor on IDF 5, nothing to prepare here (the channel comes at the first show) */
extern "C" void espInit() {}

/** sends the pixel bytes (already in the wire order of the strip); numBytes 0 = the strip is deleted: release */
extern "C" void espShow(uint16_t pin, uint8_t* pixels, uint32_t numBytes, uint8_t is800KHz) {
    bool is800k = is800KHz != 0;
    if (numBytes == 0 || pixels == nullptr) {
        Strip* s = stripFor(pin, false);
        if (s) release(*s);
        return;
    }
    Strip* s = stripFor(pin, true);
    if (s == nullptr || s->failed) return;
    if (s->channel == nullptr && !open(*s, is800k)) return;
    if (s->is800k != is800k) { // the type changed: a new encoder for the timing
        rmt_del_encoder(s->encoder);
        s->encoder = nullptr;
        if (newEncoder(is800k, &s->encoder) != ESP_OK) { release(*s); return; }
        s->is800k = is800k;
    }
    rmt_transmit_config_t tx = {};
    tx.loop_count = 0;
    if (rmt_transmit(s->channel, s->encoder, pixels, numBytes, &tx) == ESP_OK) {
        rmt_tx_wait_all_done(s->channel, pdMS_TO_TICKS(TX_TIMEOUT_MS)); // the pixel buffer must stay as it is until sent
    }
}

#endif

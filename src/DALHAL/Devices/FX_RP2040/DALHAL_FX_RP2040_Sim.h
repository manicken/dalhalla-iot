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

/*
  pc_sim only: a model of the RP2040 firmware (pico-pio-multichannel-addressable-led, link.c) on the other end of
  the FX link, so FX_RP2040 is tested without hardware. The same answers as the firmware: the built-in rainbow
  with its 5 params, the brightness cap (hard maximum 55), STATUS, the repeat of a lost answer, and the FX VM
  with the same loader and ops as the firmware (src/DALHAL/FX, a copy of fxvm.c): FX_BEGIN/DATA/END/DEFAULT,
  OPS_GET; a loaded program is rendered at fps into a frame buffer (frameUsAvg is the real render time).
*/

#pragma once

#include "DALHAL_FX_RP2040.h"

#if defined(DALHAL_DEVICE_FX_RP2040) && defined(DALHAL_BACKEND_PC)

#include <cstddef>
#include <cstdint>

#include <DALHAL/FX/fxvm.h>

namespace DALHAL {

    class FX_RP2040_Sim {
    public:
        explicit FX_RP2040_Sim(FX_RP2040* owner);
        static FX_RP2040_Sim* Of(Device* device) { return static_cast<FX_RP2040*>(device)->sim; }

        /** bytes from the ESP32 side */
        void Receive(const uint8_t* data, size_t len);
        /** bytes to the ESP32 side */
        size_t Read(uint8_t* buf, size_t len);
        void Loop();
        ~FX_RP2040_Sim();

        void Reboot();
        void SetConnected(bool c) { connected = c; }

    private:
        static constexpr int PARAMS = 5;
        static constexpr uint8_t HARD_MAX = 55;
        static constexpr size_t OUT_SIZE = 4096;
        static constexpr int CHANNELS = 16, LEDS = 100;
        static constexpr uint32_t FXB_MAX = 16384, MAX_ALLOC = 48 * 1024;

        bool connected = true;
        Drivers::FX_Link::FrameReceiver rx;
        uint8_t out[OUT_SIZE];
        size_t outHead = 0, outTail = 0;
        uint8_t lastTx[Drivers::FX_Link::MAX_ENCODED];
        int lastTxLen = 0;
        int lastSeq = -1, lastType = -1;

        uint16_t bootId = 0;
        uint8_t resetReason = 0;
        uint32_t bootMs = 0;
        uint8_t brightness = 255, maxBrightness = 32, fps = 50, flags = 1, settingsSet = 0;
        uint16_t skip = 0;             // the wiring: the effect renders LEDS - skip per strand
        int32_t params[PARAMS];

        // the FX VM (fxvm.h)
        fxvm_loader_t loader;
        bool xferActive = false;
        uint32_t xferSize = 0, xferCrc = 0, xferNext = 0;
        fxvm_prog_t* prog = nullptr;
        uint8_t effectLoaded = 0;
        uint32_t effectCrc = 0;
        uint8_t* rgb = nullptr;        // CHANNELS * LEDS * 3, two buffers (the prev op)
        int cur = 0;
        uint32_t startMs = 0, lastFrameMs = 0;
        uint16_t frameUsAvg = 0, frameUsMax = 0;
        uint8_t lastErr[4] = {};

        void handle(uint8_t type, uint8_t seq, const uint8_t* p, int n);
        void answer(uint8_t type, uint8_t seq, const Drivers::FX_Link::Writer& w);
        void put(const uint8_t* data, int len);
    };

}

#endif

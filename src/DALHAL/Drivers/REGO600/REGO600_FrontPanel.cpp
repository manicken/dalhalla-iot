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

// FrontPanelModel, see REGO600_FrontPanel.h

#include "REGO600_FrontPanel.h"
#include <cstring>

namespace Drivers {
    namespace REGO600 {

        FrontPanelModel::FrontPanelModel() {
            memset(screen, ' ', sizeof(screen));
            memset(known, 0, sizeof(known));
            memset(wheelQueue, 0, sizeof(wheelQueue));
        }

        bool FrontPanelModel::ApplyWrite(const uint8_t* data, size_t len) {
            if (len < WRITE_LEN) return false;
            bool changed = (byte4 != data[3]) || (byte5 != data[4]);
            byte4 = data[3];
            byte5 = data[4];
            const uint8_t row = data[0], col = data[1];
            const bool valid = row >= 1 && row <= ROWS && col >= 1 && col <= COLS;
            if (valid) {
                const uint8_t index = (uint8_t)((row - 1) * COLS + (col - 1));
                if (screen[index] != data[2] || !CellKnown(index)) changed = true;
                screen[index] = data[2];
                known[index >> 3] |= (uint8_t)(1u << (index & 7));
            }
            if (changed) version++;
            return valid;
        }

        void FrontPanelModel::MarkAllStale() {
            memset(known, 0, sizeof(known));
            version++;
        }

        bool FrontPanelModel::AllKnown() const {
            for (uint8_t i = 0; i < ROWS * COLS; i++) if (!CellKnown(i)) return false;
            return true;
        }

        // the rules of the PIC for a read (panel_front_panel.js read()): a wheel step is read once; a button stays
        // in A while it is still held, a released one is cleared; B loses the wheel bits (the held buttons come
        // back, the simulator leaves B at 0 there)
        void FrontPanelModel::latchAfterRead(uint8_t& a, uint8_t& b, uint8_t held) {
            if (a & WHEEL_EVENT) a = 0;
            else if ((a & BUTTON_MASK) != (b & BUTTON_MASK)) a = 0;
            if (b & (WHEEL_LEFT | 0x03)) b = held;
        }

        void FrontPanelModel::IdleAnswer(uint8_t out[2]) const {
            uint8_t ia = a, ib = b;
            latchAfterRead(ia, ib, held());
            out[0] = ia;
            out[1] = ib;
        }

        void FrontPanelModel::AfterRead() {
            latchAfterRead(a, b, held());
            if (!(a & WHEEL_EVENT) && wheelCount > 0) {
                const bool left = wheelQueue[wheelHead];
                wheelHead = (uint8_t)((wheelHead + 1) % WHEEL_QUEUE);
                wheelCount--;
                loadWheel(left);
            }
            answerChanged = true; // the read used the first answer of the FIFO
        }

        void FrontPanelModel::press(uint8_t bit) {
            const uint8_t m = (uint8_t)(1u << bit);
            a |= m;
            b |= m;
            answerChanged = true;
        }

        void FrontPanelModel::release(uint8_t bit) {
            const uint8_t m = (uint8_t)(1u << bit);
            if (held() & m) return; // still held by the other side (the real panel or a virtual button)
            b &= (uint8_t)~m;
            answerChanged = true;
        }

        void FrontPanelModel::loadWheel(bool left) {
            a = WHEEL_EVENT;
            b = left ? (uint8_t)(WHEEL_LEFT | WHEEL_EVENT) : WHEEL_EVENT;
            answerChanged = true;
        }

        void FrontPanelModel::Wheel(bool left) {
            if (!(a & WHEEL_EVENT) && wheelCount == 0) { loadWheel(left); return; }
            if (wheelCount >= WHEEL_QUEUE) return; // more steps than the REGO600 reads, the rest is lost
            wheelQueue[(wheelHead + wheelCount) % WHEEL_QUEUE] = left;
            wheelCount++;
        }

        void FrontPanelModel::ApplyPanelRead(uint8_t panelA, uint8_t panelB) {
            if (panelA & WHEEL_EVENT) { Wheel((panelB & WHEEL_LEFT) != 0); return; } // B holds only the wheel then
            const uint8_t nowHeld = panelB & BUTTON_MASK;
            const uint8_t pressed = (uint8_t)(nowHeld & ~physHeld);
            const uint8_t released = (uint8_t)(physHeld & ~nowHeld);
            const uint8_t taps = (uint8_t)(panelA & BUTTON_MASK & ~nowHeld & ~physHeld); // pressed and released between two reads
            physHeld = nowHeld;
            for (uint8_t bit = 2; bit <= 6; bit++) {
                const uint8_t m = (uint8_t)(1u << bit);
                if (pressed & m) press(bit);
                if (taps & m) { press(bit); release(bit); }
                if (released & m) release(bit);
            }
        }

    }
}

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
  The front panel of the REGO600 (display, LEDs, buttons, wheel): one PIC16 on I2C address 0x08, the REGO600 is
  the master (protocol from the reverse engineering, rego600_reverseEngineer/80c552-sim/panels/panel_front_panel.js).
    write  5 bytes: row 1-4, column 1-20, the character, byte4, byte5 (one character per transaction)
           byte4: 0x02 pump 0x04 power 0x08 warm water 0x10 alarm 0x20 add heat (LEDs), 0x40 backlight OFF,
                  0x80 the alternative CGRAM table (bars) for the characters 0x01-0x07
           byte5: the same LED bits = blink
    read   2 bytes A, B: buttons bit 2 right, 3 middle, 4 left, 5 power; a wheel step: A = 0x01, B = 0x01 (right)
           or 0x81 (left). A is a latch: a button press stays in A until it is read while released.
  FrontPanelModel is the state between the REGO600 and the real panel (no hardware here, DALHAL_REGO600_Panel moves
  the bytes): the screen copy from the writes, and the A/B answer built from the physical panel and the virtual
  buttons with the same rules as the PIC.
*/

#pragma once

#include <cstdint>
#include <cstddef>

namespace Drivers {
    namespace REGO600 {

        class FrontPanelModel {
        public:
            static constexpr uint8_t ADDR = 0x08;
            static constexpr uint8_t ROWS = 4;
            static constexpr uint8_t COLS = 20;
            static constexpr uint8_t WRITE_LEN = 5;

            static constexpr uint8_t LED_PUMP = 0x02;
            static constexpr uint8_t LED_POWER = 0x04;
            static constexpr uint8_t LED_WARMWATER = 0x08;
            static constexpr uint8_t LED_ALARM = 0x10;
            static constexpr uint8_t LED_ADDHEAT = 0x20;
            static constexpr uint8_t BACKLIGHT_OFF = 0x40;
            static constexpr uint8_t CGRAM_ALT = 0x80;

            enum Button : uint8_t { Right = 2, Middle = 3, Left = 4, Power = 5 };
            static constexpr uint8_t BUTTON_MASK = 0x7C;
            static constexpr uint8_t WHEEL_EVENT = 0x01;
            static constexpr uint8_t WHEEL_LEFT = 0x80;

            FrontPanelModel();

            // ---- the writes of the REGO600 (the screen copy)
            /** one write transaction; false when it is not a valid character write (it is still forwarded) */
            bool ApplyWrite(const uint8_t* data, size_t len);
            /** after a time the writes were not seen (bypass): every cell is unknown until it is written again */
            void MarkAllStale();
            bool CellKnown(uint8_t index) const { return (known[index >> 3] & (1u << (index & 7))) != 0; }
            bool AllKnown() const;
            const uint8_t* Screen() const { return screen; }
            uint8_t Byte4() const { return byte4; }
            uint8_t Byte5() const { return byte5; }
            /** changes when the screen or the LEDs change */
            uint32_t Version() const { return version; }

            // ---- the answer to the reads of the REGO600
            /** the bytes of the next read */
            void Answer(uint8_t out[2]) const { out[0] = a; out[1] = b; }
            /** the bytes of a read after that one when nothing happens meanwhile (the idle answer) */
            void IdleAnswer(uint8_t out[2]) const;
            /** the REGO600 read the answer: the latch rules of the PIC, then the next queued wheel step */
            void AfterRead();
            /** the answer changed since the last TakeAnswerChanged (the TX FIFO has to be filled again) */
            bool TakeAnswerChanged() { const bool c = answerChanged; answerChanged = false; return c; }

            // ---- the inputs
            /** a read of the real panel (its own latch was consumed by that read) */
            void ApplyPanelRead(uint8_t panelA, uint8_t panelB);
            void PressVirtual(Button button) { virtHeld |= (uint8_t)(1u << button); press(button); }
            void ReleaseVirtual(Button button) { virtHeld &= (uint8_t)~(1u << button); release(button); }
            void Wheel(bool left);

        private:
            uint8_t screen[ROWS * COLS];
            uint8_t known[(ROWS * COLS + 7) / 8];
            uint8_t byte4 = 0;
            uint8_t byte5 = 0;
            uint32_t version = 0;

            uint8_t a = 0;
            uint8_t b = 0;
            uint8_t physHeld = 0;   // button bits held on the real panel
            uint8_t virtHeld = 0;   // button bits held by the virtual buttons
            bool answerChanged = true;

            static constexpr uint8_t WHEEL_QUEUE = 16;
            bool wheelQueue[WHEEL_QUEUE]; // true = left
            uint8_t wheelHead = 0;
            uint8_t wheelCount = 0;

            uint8_t held() const { return (uint8_t)(physHeld | virtHeld); }
            void press(uint8_t bit);
            void release(uint8_t bit);
            void loadWheel(bool left);
            static void latchAfterRead(uint8_t& a, uint8_t& b, uint8_t held);
        };

    }
}

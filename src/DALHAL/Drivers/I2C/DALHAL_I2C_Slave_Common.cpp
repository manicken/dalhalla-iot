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

// I2C_Slave, the parts all backends share: the queue of the writes of the master. One producer (the interrupt of
// the slave, PushRx) and one consumer (the loop, Receive), so the two indexes are enough, no lock.
#include "DALHAL_I2C_Slave.h"
#include <cstring>

namespace Drivers {

    void I2C_Slave::PushRx(const uint8_t* data, size_t len) {
        const uint32_t head = rxHead.load(std::memory_order_relaxed);
        const uint32_t tail = rxTail.load(std::memory_order_acquire);
        if (head - tail >= RX_QUEUE) { dropped.fetch_add(1, std::memory_order_relaxed); return; }
        RxItem& item = rx[head % RX_QUEUE];
        if (len > MAX_RX) len = MAX_RX;
        item.len = (uint8_t)len;
        memcpy(item.data, data, len);
        rxHead.store(head + 1, std::memory_order_release);
    }

    size_t I2C_Slave::Receive(uint8_t* buf, size_t max) {
        const uint32_t tail = rxTail.load(std::memory_order_relaxed);
        const uint32_t head = rxHead.load(std::memory_order_acquire);
        if (head == tail) return 0;
        const RxItem& item = rx[tail % RX_QUEUE];
        size_t len = item.len;
        if (len > max) len = max;
        memcpy(buf, item.data, len);
        rxTail.store(tail + 1, std::memory_order_release);
        return len;
    }

}

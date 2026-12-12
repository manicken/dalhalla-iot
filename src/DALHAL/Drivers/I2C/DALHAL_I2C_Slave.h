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

#include <cstdint>
#include <cstddef>
#include <atomic>
#include <System/Platform/Platform.h>

namespace Drivers { // global, as Drivers::I2C_Bus

    /**
     * One I2C slave (7 bit address) on a hardware I2C port, for answering another master (DALHAL_REGO600_Panel).
     * One implementation per backend:
     *   DALHAL_I2C_Slave_ESPIDF.cpp  ESP-IDF slave driver v2 (driver/i2c_slave.h): needs
     *                                CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2=y (targets/esp-idf/sdkconfig.defaults)
     *   DALHAL_I2C_Slave_Sim.cpp     pc_sim: no bus, the master side is simulated (SimMasterWrite / SimMasterRead);
     *                                Arduino: not supported (Open gives nullptr)
     * The port is taken from the pool of I2C_Bus (ClaimPort), so a bus and a slave never share a port.
     *
     * The answer is prepared: SetTx puts the bytes the master gets at its next reads in the TX FIFO (the classic
     * ESP32 can not stretch the clock as a slave, so it can never hold the bus either). Writes of the master are
     * queued by the interrupt and taken with Receive; Reads() counts the read transactions of the master.
     */
    class I2C_Slave {
    public:
        static constexpr size_t MAX_RX = 8;     // bytes kept of one write of the master (more are cut)
        static constexpr size_t RX_QUEUE = 32;  // writes waiting for Receive (more are dropped, see Dropped)
        static constexpr size_t MAX_TX = 30;    // SetTx: less than the 32 byte TX FIFO, all of it goes to the FIFO

        /** takes the port (0..I2C_Bus::PortCount()-1); nullptr when it is not possible (the reason is logged) */
        static I2C_Slave* Open(int port, uint8_t sdaPin, uint8_t sclPin, uint8_t addr7);

        /** stops the slave, gives the port back, the pins become inputs */
        ~I2C_Slave();

        I2C_Slave(const I2C_Slave&) = delete;
        I2C_Slave& operator=(const I2C_Slave&) = delete;

        /** what the master reads next (replaces the TX FIFO), at most MAX_TX bytes; not from an interrupt */
        bool SetTx(const uint8_t* data, size_t len);

        /** the oldest write of the master that is not taken yet: its length, 0 = none */
        size_t Receive(uint8_t* buf, size_t max);

        /** read transactions of the master so far (wraps) */
        uint32_t Reads() const { return reads.load(std::memory_order_acquire); }
        /** writes that were dropped because the queue was full */
        uint32_t Dropped() const { return dropped.load(std::memory_order_relaxed); }

        int Port() const { return port; }

#if defined(DALHAL_BACKEND_PC)
        /** pc_sim: the master writes len bytes to this slave */
        void SimMasterWrite(const uint8_t* data, size_t len);
        /** pc_sim: the master reads len bytes (0xFF when the FIFO is empty, as an idle bus); returns len */
        size_t SimMasterRead(uint8_t* buf, size_t len);
#endif

        // called by the backend (from the interrupt on ESP-IDF), not by the users
        void PushRx(const uint8_t* data, size_t len);
        void CountRead() { reads.fetch_add(1, std::memory_order_release); }

    private:
        I2C_Slave(int port, uint8_t sdaPin, uint8_t sclPin) : port(port), sdaPin(sdaPin), sclPin(sclPin) {}

        struct RxItem { uint8_t len; uint8_t data[MAX_RX]; };
        RxItem rx[RX_QUEUE];
        std::atomic<uint32_t> rxHead{0}; // written by PushRx (the interrupt)
        std::atomic<uint32_t> rxTail{0}; // written by Receive (the loop)
        std::atomic<uint32_t> reads{0};
        std::atomic<uint32_t> dropped{0};

        int port;
        uint8_t sdaPin;
        uint8_t sclPin;
        void* handle = nullptr; // ESP-IDF: i2c_slave_dev_handle_t
#if defined(DALHAL_BACKEND_PC)
        uint8_t simTx[MAX_TX];
        size_t simTxLen = 0;
        size_t simTxPos = 0;
#endif
    };

}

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

// I2C_Slave on the ESP-IDF I2C slave driver version 2 (driver/i2c_slave.h, IDF 5.4+). The version is chosen by
// CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2 (targets/esp-idf/sdkconfig.defaults); without it Open logs that and
// gives nullptr, so the build never depends on it.
//
// The callbacks run in the interrupt: on_receive queues the write of the master, on_request (classic ESP32: after
// a read of the master, as it can not stretch the clock) counts the read. i2c_slave_write takes a semaphore, so
// the TX FIFO is filled from the loop (SetTx), never from the callbacks. CONFIG_I2C_ISR_IRAM_SAFE is not needed:
// while the flash cache is off the hardware still answers from the FIFO, only the callbacks wait (the 32 byte RX
// FIFO keeps the writes meanwhile).
#include "DALHAL_I2C_Slave.h"
#if defined(DALHAL_BACKEND_ESPIDF)

#include <sdkconfig.h>
#include <driver/i2c_slave.h>
#include <driver/gpio.h>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>
#include "DALHAL_I2C_Bus.h"

namespace Drivers {

#if CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2

    static constexpr uint32_t RING_DEPTH = 128; // the driver's own buffers (receive, and a send longer than the FIFO)
    static constexpr int WRITE_TIMEOUT_MS = 10;

    static i2c_slave_dev_handle_t slaveOf(void* handle) { return static_cast<i2c_slave_dev_handle_t>(handle); }

    static bool onReceive(i2c_slave_dev_handle_t, const i2c_slave_rx_done_event_data_t* evt, void* arg) {
        static_cast<I2C_Slave*>(arg)->PushRx(evt->buffer, evt->length);
        return false;
    }

    static bool onRequest(i2c_slave_dev_handle_t, const i2c_slave_request_event_data_t*, void* arg) {
        static_cast<I2C_Slave*>(arg)->CountRead();
        return false;
    }

    I2C_Slave* I2C_Slave::Open(int port, uint8_t sdaPin, uint8_t sclPin, uint8_t addr7) {
        if (!I2C_Bus::ClaimPort(port)) return nullptr; // logged
        i2c_slave_config_t cfg = {};
        cfg.i2c_port = (i2c_port_num_t)port;
        cfg.sda_io_num = (gpio_num_t)sdaPin;
        cfg.scl_io_num = (gpio_num_t)sclPin;
        cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        cfg.send_buf_depth = RING_DEPTH;
        cfg.receive_buf_depth = RING_DEPTH;
        cfg.slave_addr = addr7;
        cfg.addr_bit_len = I2C_ADDR_BIT_LEN_7;
        cfg.flags.enable_internal_pullup = true; // weak (~45k), the bus needs its own pull ups
        i2c_slave_dev_handle_t dev = nullptr;
        esp_err_t err = i2c_new_slave_device(&cfg, &dev);
        if (err != ESP_OK) {
            GlobalLogger.Error(F("I2C slave could not start: "), esp_err_to_name(err));
            I2C_Bus::ReleasePort(port);
            return nullptr;
        }
        I2C_Slave* s = new I2C_Slave(port, sdaPin, sclPin);
        s->handle = dev;
        i2c_slave_event_callbacks_t cbs = {};
        cbs.on_receive = onReceive;
        cbs.on_request = onRequest;
        err = i2c_slave_register_event_callbacks(dev, &cbs, s);
        if (err != ESP_OK) {
            GlobalLogger.Error(F("I2C slave callbacks: "), esp_err_to_name(err));
            delete s;
            return nullptr;
        }
        return s;
    }

    I2C_Slave::~I2C_Slave() {
        if (handle != nullptr) i2c_del_slave_device(slaveOf(handle));
        gpio_reset_pin((gpio_num_t)sclPin);
        gpio_reset_pin((gpio_num_t)sdaPin);
        I2C_Bus::ReleasePort(port);
    }

    bool I2C_Slave::SetTx(const uint8_t* data, size_t len) {
        if (len == 0 || len > MAX_TX) return false;
        uint32_t written = 0;
        return i2c_slave_write(slaveOf(handle), data, (uint32_t)len, &written, WRITE_TIMEOUT_MS) == ESP_OK && written == len;
    }

#else // the slave driver version 1 is configured

    I2C_Slave* I2C_Slave::Open(int port, uint8_t sdaPin, uint8_t sclPin, uint8_t addr7) {
        (void)port; (void)sdaPin; (void)sclPin; (void)addr7;
        GlobalLogger.Error(F("I2C slave needs CONFIG_I2C_ENABLE_SLAVE_DRIVER_VERSION_2=y (targets/esp-idf/sdkconfig.defaults, delete the generated sdkconfig.<env> after changing it)"));
        return nullptr;
    }

    I2C_Slave::~I2C_Slave() {}

    bool I2C_Slave::SetTx(const uint8_t* data, size_t len) { (void)data; (void)len; return false; }

#endif

}

#endif

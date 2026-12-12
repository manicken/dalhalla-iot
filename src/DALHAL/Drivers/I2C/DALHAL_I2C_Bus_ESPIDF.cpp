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

// I2C_Bus on the ESP-IDF I2C master driver (driver/i2c_master.h, IDF 5.x): the bus is routed through the GPIO
// matrix to the configured pins. The driver wants one device handle per address (with its clock), they are
// created when an address is first used and kept until the bus is closed or the clock changes.
#include "DALHAL_I2C_Bus.h"
#if defined(DALHAL_BACKEND_ESPIDF)

#include <driver/i2c_master.h>
#include <driver/gpio.h>
#include <soc/soc_caps.h>
#include <vector>
#include <string>
#include <DALHAL/Support/DALHAL_Logger.h>
#include <Wire.h> // ports/esp-idf/Wire: the TwoWire adapter of Wire()

namespace Drivers { // global, as Drivers::REGO600

#if defined(SOC_HP_I2C_NUM)
    static constexpr int PORT_COUNT = SOC_HP_I2C_NUM; // the LP I2C (C6) has fixed pins, not used here
#else
    static constexpr int PORT_COUNT = SOC_I2C_NUM;
#endif
    static bool portUsed[PORT_COUNT] = {};

    static constexpr int TIMEOUT_MS = 50; // one transfer; a missing device answers NACK at once, this is for a stuck bus

    struct AddrHandle { uint8_t addr; i2c_master_dev_handle_t dev; };
    using DeviceList = std::vector<AddrHandle>;

    static i2c_master_bus_handle_t busOf(void* handle) { return static_cast<i2c_master_bus_handle_t>(handle); }

    /** the device handle for addr, created with the current clock when first used */
    static i2c_master_dev_handle_t deviceFor(void* handle, void* devices, uint8_t addr, uint32_t freq) {
        DeviceList& list = *static_cast<DeviceList*>(devices);
        for (const AddrHandle& a : list) if (a.addr == addr) return a.dev;
        i2c_device_config_t cfg = {};
        cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        cfg.device_address = addr;
        cfg.scl_speed_hz = freq;
        i2c_master_dev_handle_t dev = nullptr;
        if (i2c_master_bus_add_device(busOf(handle), &cfg, &dev) != ESP_OK) return nullptr;
        list.push_back({ addr, dev });
        return dev;
    }

    static void removeDevices(void* devices) {
        DeviceList& list = *static_cast<DeviceList*>(devices);
        for (const AddrHandle& a : list) i2c_master_bus_rm_device(a.dev);
        list.clear();
    }

    int I2C_Bus::PortCount() { return PORT_COUNT; }

    bool I2C_Bus::PortFree(int port) { return port >= 0 && port < PORT_COUNT && !portUsed[port]; }

    bool I2C_Bus::ClaimPort(int port) {
        if (port < 0 || port >= PORT_COUNT) {
            GlobalLogger.Error(F("I2C port does not exist on this chip: "), std::to_string(port).c_str());
            return false;
        }
        if (portUsed[port]) {
            GlobalLogger.Error(F("I2C port is already used by another bus: "), std::to_string(port).c_str());
            return false;
        }
        portUsed[port] = true;
        return true;
    }

    void I2C_Bus::ReleasePort(int port) {
        if (port >= 0 && port < PORT_COUNT) portUsed[port] = false;
    }

    I2C_Bus* I2C_Bus::Open(int port, uint8_t sdaPin, uint8_t sclPin, uint32_t freq) {
        if (port < 0 || port >= PORT_COUNT) {
            GlobalLogger.Error(F("I2C port does not exist on this chip: "), std::to_string(port).c_str());
            return nullptr;
        }
        if (portUsed[port]) {
            GlobalLogger.Error(F("I2C port is already used by another bus: "), std::to_string(port).c_str());
            return nullptr;
        }
        i2c_master_bus_config_t cfg = {};
        cfg.i2c_port = (i2c_port_num_t)port;
        cfg.sda_io_num = (gpio_num_t)sdaPin;
        cfg.scl_io_num = (gpio_num_t)sclPin;
        cfg.clk_source = I2C_CLK_SRC_DEFAULT;
        cfg.glitch_ignore_cnt = 7;
        cfg.flags.enable_internal_pullup = true; // weak (~45k), external pull ups are still needed for real buses
        i2c_master_bus_handle_t bus = nullptr;
        esp_err_t err = i2c_new_master_bus(&cfg, &bus);
        if (err != ESP_OK) {
            GlobalLogger.Error(F("I2C port could not start: "), esp_err_to_name(err));
            return nullptr;
        }
        portUsed[port] = true;
        I2C_Bus* b = new I2C_Bus(port, sdaPin, sclPin, freq);
        b->handle = bus;
        b->devices = new DeviceList();
        return b;
    }

    I2C_Bus::~I2C_Bus() {
        delete wireAdapter;
        removeDevices(devices);
        delete static_cast<DeviceList*>(devices);
        i2c_del_master_bus(busOf(handle));
        gpio_reset_pin((gpio_num_t)sclPin);
        gpio_reset_pin((gpio_num_t)sdaPin);
        portUsed[port] = false;
    }

    TwoWire* I2C_Bus::Wire() const {
        if (wireAdapter == nullptr) wireAdapter = new TwoWire(const_cast<I2C_Bus*>(this));
        return wireAdapter;
    }

    bool I2C_Bus::SetFreq(uint32_t hz) {
        if (hz == 0) return false;
        if (hz == freq) return true; // Adafruit_SSD1306 sets the clock around every transfer
        removeDevices(devices); // the clock is per device handle: they are made again with the new one
        freq = hz;
        return true;
    }

    bool I2C_Bus::Probe(uint8_t addr) {
        return i2c_master_probe(busOf(handle), addr, TIMEOUT_MS) == ESP_OK;
    }

    bool I2C_Bus::Write(uint8_t addr, const uint8_t* data, size_t len) {
        if (len == 0) return Probe(addr);
        i2c_master_dev_handle_t dev = deviceFor(handle, devices, addr, freq);
        return dev && i2c_master_transmit(dev, data, len, TIMEOUT_MS) == ESP_OK;
    }

    size_t I2C_Bus::Read(uint8_t addr, uint8_t* buf, size_t len) {
        if (len == 0) return 0;
        i2c_master_dev_handle_t dev = deviceFor(handle, devices, addr, freq);
        if (!dev || i2c_master_receive(dev, buf, len, TIMEOUT_MS) != ESP_OK) return 0;
        return len;
    }

    bool I2C_Bus::WriteRead(uint8_t addr, const uint8_t* wdata, size_t wlen, uint8_t* rbuf, size_t rlen) {
        if (rlen == 0) return false;
        i2c_master_dev_handle_t dev = deviceFor(handle, devices, addr, freq);
        return dev && i2c_master_transmit_receive(dev, wdata, wlen, rbuf, rlen, TIMEOUT_MS) == ESP_OK;
    }

}

#endif

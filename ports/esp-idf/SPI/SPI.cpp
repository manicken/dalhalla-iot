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

#include "SPI.h"
#include <DALHAL/Support/DALHAL_Logger.h>

#include <cstring>
#include "driver/spi_master.h"
#include "freertos/FreeRTOS.h"

SPIClass SPI;

static inline spi_device_handle_t H(void* d) { return (spi_device_handle_t)d; }

void SPIClass::begin() {
    if (host < 0) GlobalLogger.Error(F("SPI: this SPIClass is not attached to a bus (use a SPI node), nothing is sent"));
}

void SPIClass::end() {
    if (acquired && dev) { spi_device_release_bus(H(dev)); acquired = false; }
    if (dev) { spi_bus_remove_device(H(dev)); dev = nullptr; }
    clock = 0;
}

// adds the device with the wanted clock/mode, or re-adds it when they changed (not inside a transaction)
bool SPIClass::ensureDevice() {
    if (host < 0) return false;
    if (dev && clock == wanted.clock && mode == wanted.dataMode) return true;
    if (dev) { spi_bus_remove_device(H(dev)); dev = nullptr; }
    spi_device_interface_config_t cfg = {};
    cfg.mode = wanted.dataMode & 3;
    cfg.clock_speed_hz = (int)wanted.clock;
    cfg.spics_io_num = -1; // the library drives CS itself
    cfg.queue_size = 1;
    if (wanted.bitOrder == LSBFIRST) cfg.flags = SPI_DEVICE_TXBIT_LSBFIRST | SPI_DEVICE_RXBIT_LSBFIRST;
    spi_device_handle_t h = nullptr;
    const esp_err_t err = spi_bus_add_device((spi_host_device_t)host, &cfg, &h);
    if (err != ESP_OK) {
        GlobalLogger.Error(F("SPI: the device could not be added to the bus: "), esp_err_to_name(err));
        return false;
    }
    dev = h;
    clock = wanted.clock;
    mode = wanted.dataMode;
    return true;
}

void SPIClass::beginTransaction(SPISettings settings) {
    wanted = settings;
    if (!ensureDevice()) return;
    if (!acquired && spi_device_acquire_bus(H(dev), portMAX_DELAY) == ESP_OK) acquired = true;
}

void SPIClass::endTransaction() {
    if (acquired && dev) spi_device_release_bus(H(dev));
    acquired = false;
}

uint8_t SPIClass::transfer(uint8_t data) {
    if (!dev && !ensureDevice()) return 0;
    spi_transaction_t t = {};
    t.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA;
    t.length = 8;
    t.tx_data[0] = data;
    if (spi_device_polling_transmit(H(dev), &t) != ESP_OK) return 0;
    return t.rx_data[0];
}

void SPIClass::transferBytes(const uint8_t* out, uint8_t* in, uint32_t len) {
    if (len == 0 || (!dev && !ensureDevice())) return;
    // a bus is opened with max_transfer_sz 4096 (Drivers::SPI_Bus), send in chunks below that
    static constexpr uint32_t CHUNK = 4092;
    while (len > 0) {
        const uint32_t n = len > CHUNK ? CHUNK : len;
        spi_transaction_t t = {};
        t.length = n * 8;
        t.tx_buffer = out;
        t.rx_buffer = in;
        t.rxlength = in ? n * 8 : 0;
        if (spi_device_polling_transmit(H(dev), &t) != ESP_OK) return;
        if (out) out += n;
        if (in) in += n;
        len -= n;
    }
}

void SPIClass::transfer(void* buf, size_t len) {
    // in place: the driver may use DMA, so send a copy and receive into buf
    uint8_t* p = (uint8_t*)buf;
    alignas(4) uint8_t tmp[64];
    while (len > 0) {
        const size_t n = len > sizeof(tmp) ? sizeof(tmp) : len;
        memcpy(tmp, p, n);
        transferBytes(tmp, p, (uint32_t)n);
        p += n;
        len -= n;
    }
}

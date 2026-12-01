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

#include "DALHAL_SPI_Bus.h"

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)

#include <cstdio>
#include <sdkconfig.h>
#include "driver/spi_master.h"

namespace Drivers {
    namespace SPI_Bus {

#if CONFIG_IDF_TARGET_ESP32
        static const spi_host_device_t hosts[] = { SPI3_HOST, SPI2_HOST }; // VSPI, HSPI
#else
        static const spi_host_device_t hosts[] = { SPI2_HOST };            // FSPI
#endif
        static constexpr uint8_t COUNT = sizeof(hosts) / sizeof(hosts[0]);

        struct State { bool open; int sck, miso, mosi; uint8_t users; };
        static State state[COUNT] = {};

        uint8_t Count() { return COUNT; }

        int Open(uint8_t busIndex, int sck, int miso, int mosi) {
            if (busIndex >= COUNT) {
                printf("SPI: bus %u does not exist on this chip (0..%u)\r\n", busIndex, COUNT - 1);
                return -1;
            }
            State& s = state[busIndex];
            if (s.open) {
                if (s.sck == sck && s.miso == miso && s.mosi == mosi) { s.users++; return hosts[busIndex]; } // shared
                printf("SPI: bus %u is already open with other pins (sck %d miso %d mosi %d)\r\n", busIndex, s.sck, s.miso, s.mosi);
                return -1;
            }
            spi_bus_config_t bus = {};
            bus.sclk_io_num = sck;
            bus.miso_io_num = miso;
            bus.mosi_io_num = mosi;
            bus.quadwp_io_num = -1;
            bus.quadhd_io_num = -1;
            bus.max_transfer_sz = 4096;
            const esp_err_t err = spi_bus_initialize(hosts[busIndex], &bus, SPI_DMA_CH_AUTO);
            if (err != ESP_OK) {
                printf("SPI: bus %u could not be opened: %s\r\n", busIndex, esp_err_to_name(err));
                return -1;
            }
            s = { true, sck, miso, mosi, 1 };
            return hosts[busIndex];
        }

        void Close(uint8_t busIndex) {
            if (busIndex >= COUNT || !state[busIndex].open) return;
            State& s = state[busIndex];
            if (s.users > 1) { s.users--; return; }
            const esp_err_t err = spi_bus_free(hosts[busIndex]);
            if (err != ESP_OK) { printf("SPI: bus %u could not be freed: %s\r\n", busIndex, esp_err_to_name(err)); return; }
            s = {};
        }
    }
}

#endif

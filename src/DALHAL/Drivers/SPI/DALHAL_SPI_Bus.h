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
  The general purpose SPI buses (ESP-IDF spi_master). A bus is opened once (DMA) and shared by every device
  added to it with its own CS (SD card, W5500, ...); the driver serialises their transactions.
  busIndex: ESP32 0 = VSPI (SPI3_HOST), 1 = HSPI (SPI2_HOST); ESP32-C3/C6 0 = FSPI (SPI2_HOST).
  Teensy 4 (DALHAL_SPI_Bus_Teensy.cpp): 0 = SPI, 1 = SPI1, 2 = SPI2 of Teensyduino; the pins must be pins of that
  bus (SPIClass::pinIsSCK/MISO/MOSI, the alternatives included), its users take Port() with their own CS.
  Pico (DALHAL_SPI_Bus_PicoSDK.cpp): 0 = spi0, 1 = spi1; each GPIO has one fixed signal of one bus (GPIO n: bus
  (n / 8) % 2, n % 4 = 0 MISO, 2 SCK, 3 MOSI), the pins must be such pins of the bus.

*/

#pragma once

#include <System/Platform/Platform.h>

#if (defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)) || defined(DALHAL_PLATFORM_TEENSY4) || \
    defined(DALHAL_BACKEND_PICOSDK)
#define DALHAL_SPI_BUS
#endif

#if defined(DALHAL_SPI_BUS)

#include <cstdint>
#if defined(DALHAL_PLATFORM_TEENSY4)
class SPIClass;
#elif defined(DALHAL_BACKEND_PICOSDK)
typedef struct spi_inst spi_inst_t;
#endif

namespace Drivers {
    namespace SPI_Bus {

        /** the number of general purpose SPI buses of the chip */
        uint8_t Count();

        /**
         * Opens bus busIndex with these pins, returns its spi_host_device_t, or -1 (logged).
         * A bus that is already open is shared when the pins are the same, other pins are an error.
         */
        int Open(uint8_t busIndex, int sck, int miso, int mosi);

        /** gives back one Open; the bus is freed when the last user closes it (all its devices must be removed) */
        void Close(uint8_t busIndex);

#if defined(DALHAL_PLATFORM_TEENSY4)
        /** the SPIClass of an open bus (SPI, SPI1, SPI2), nullptr when it is not open */
        SPIClass* Port(uint8_t busIndex);
#elif defined(DALHAL_BACKEND_PICOSDK)
        /** the spi0 / spi1 of an open bus, nullptr when it is not open; its users set the speed (spi_set_baudrate)
            and the format for their own transfers, with their own CS */
        spi_inst_t* Port(uint8_t busIndex);
#endif

    }
}

#endif

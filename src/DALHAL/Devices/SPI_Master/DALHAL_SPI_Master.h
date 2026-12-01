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
  The SPI node of /hal/cfg.json: a SPI bus with its devices ("items", e.g. an SSD1306 display), each with its own CS.
  Two modes (as the I2C node):
    own pins     "sck", "mosi", "miso" (optional), "busindex" (ESP32 0 = VSPI, 1 = HSPI; C3/C6 0)
    system bus   "sys": the uid of a SPI item of /sys/cfg.json (ESP-IDF), the bus is shared with the system's
                 devices on it (W5500, SD card), the driver serialises the transactions
*/

#pragma once

#include "_DevicesRegistry/DALHAL_SPI_Master_DevicesRegistry.h"

#if defined(DALHAL_SPI_MASTER_SUPPORT)

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>

namespace DALHAL {

    namespace JsonSchema { namespace SPI_Master { struct Extractors; } } // forward declaration

    class SPI_Master : public Device {
        friend struct JsonSchema::SPI_Master::Extractors;

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);

    private:
        SPIClass* spi = nullptr;  // nullptr when the bus could not be opened (logged), then there are no devices
        bool busOpened = false;   // ESP-IDF: a Drivers::SPI_Bus::Open to give back (also for a system bus, counted)
        bool systemBus = false;   // "sys": a SPI bus of /sys/cfg.json
        Device** devices = nullptr;
        int deviceCount = 0;

        int sck = -1, miso = -1, mosi = -1;
        uint8_t busIndex = 0;

    public:
        SPI_Master(DeviceCreateContext& context);
        ~SPI_Master() override;

        const Registry::DefineBase* GetRegistryDefine() override;
        void loop() override;
        DeviceFindResult findDevice(UIDPath& path, Device*& outDevice) override;
        void PrintTo(StringBuilderStreamer& sbs) override;
    };

}

#endif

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

#include "DALHAL_SPI_Master.h"

#if defined(DALHAL_SPI_MASTER_SUPPORT)

#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#if defined(DALHAL_BACKEND_ESPIDF)
#include <DALHAL/Drivers/SPI/DALHAL_SPI_Bus.h>
#endif

#include "DALHAL_SPI_Master_JSON_Schema.h"

namespace DALHAL {

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase SPI_Master::RegistryDefine = {
        &SPI_DeviceRegistry,
        Create,
        &JsonSchema::SPI_Master::Root,
    };

    const Registry::DefineBase* SPI_Master::GetRegistryDefine() { return &RegistryDefine; }

    Device* SPI_Master::Create(DeviceCreateContext& context) { return new SPI_Master(context); }

    SPI_Master::SPI_Master(DeviceCreateContext& context) : Device(context.deviceType) {
        JsonSchema::SPI_Master::Extractors::Apply(context, this);
    }

    SPI_Master::~SPI_Master() {
        if (devices != nullptr) {
            for (int i = 0; i < deviceCount; i++) { delete devices[i]; devices[i] = nullptr; }
            delete[] devices;
            devices = nullptr;
            deviceCount = 0;
        }
        if (spi != nullptr) {
            spi->end(); // ESP-IDF: removes its device from the bus, Arduino: gives the SPI peripheral back
            delete spi;
            spi = nullptr;
        }
#if defined(DALHAL_BACKEND_ESPIDF)
        if (busOpened) Drivers::SPI_Bus::Close(busIndex); // a system bus stays open (its own Open is still counted)
        busOpened = false;
#endif
    }

    void SPI_Master::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("sck"), (int32_t)sck);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("miso"), (int32_t)miso);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("mosi"), (int32_t)mosi);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("busindex"), (uint32_t)busIndex);
        if (systemBus) { sbs.write_json_value_separator(); sbs.write_jsonString(F("bus"), F("system (/sys/cfg.json)")); }
        if (spi == nullptr) {
            sbs.write_json_value_separator();
            sbs.write_jsonString(F("error"), F("the SPI bus could not be opened, see the log"));
        }
        sbs.write_json_value_separator();
        sbs.write_jsonMemberStart(F("devices"));
        sbs.write_json_array_begin();
        for (int i = 0; i < deviceCount; i++) {
            if (i > 0) { sbs.write_json_value_separator(); }
            sbs.write_json_object_begin();
            devices[i]->PrintTo(sbs);
            sbs.write_json_object_end();
        }
        sbs.write_json_array_end();
    }

    DeviceFindResult SPI_Master::findDevice(UIDPath& path, Device*& outDevice) {
        return Device::findInArray(devices, deviceCount, path, this, outDevice);
    }

    void SPI_Master::loop() {
        for (int i = 0; i < deviceCount; i++) devices[i]->loop();
    }
}

#endif

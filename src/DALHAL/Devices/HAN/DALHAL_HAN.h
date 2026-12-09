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
  HAN: the HAN port (P1) of a Swedish electricity meter, receive only
    { "type": "HAN", "uid": "han", "uart": 2, "rxpin": 32, "invert": true }
  - rxpin: the data pin (RJ12 pin 5, open collector behind an optocoupler, pull-up to 3.3 V on our side);
    RJ12 pin 2 (data request) must be high (to pin 1, +5 V) for the meter to send
  - invert: true (default) when the optocoupler is connected straight to the pin (the signal is inverted),
    false through an inverting stage (a transistor or a 74HC14)
  - baud: 115200 (default), timeout: seconds without a valid telegram before the values are "not ready" (60)
  The values (read functions, the primary one is "power"):
    energy energyexp renergy renergyexp   kWh / kvarh   1-0:1.8.0 2.8.0 3.8.0 4.8.0
    power powerexp rpower rpowerexp       kW / kvar     1-0:1.7.0 2.7.0 3.7.0 4.7.0
    p1 p1exp p2 p2exp p3 p3exp            kW            1-0:21.7.0 22.7.0 41.7.0 42.7.0 61.7.0 62.7.0
    u1 u2 u3                              V             1-0:32.7.0 52.7.0 72.7.0
    i1 i2 i3                              A             1-0:31.7.0 51.7.0 71.7.0
  A value the meter does not send (e.g. a single phase meter) is "not ready". The read string function gives all
  sent values as JSON. Every valid telegram (right CRC) is a value change (reactive).
*/

#pragma once

#include <cstdint>

#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Core/Types/DALHAL_DeviceFunctionTable.h>
#include <DALHAL/Drivers/UART/DALHAL_UART_Port.h>
#include <DALHAL/Drivers/HAN/DALHAL_HAN_P1Parser.h>

#define DALHAL_DEVICE_HAN

#include <DALHAL/Core/Reactive/DALHAL_ReactiveConfig.h>
#if USING_REACTIVE(HAN)
#include "DALHAL_HAN_Reactive.h"
using HAN_DeviceBase = DALHAL::HAN_Reactive;
#else
using HAN_DeviceBase = DALHAL::Device;
#endif

namespace DALHAL {

    namespace JsonSchema { namespace HAN { struct Extractors; } } // forward declaration

    class HAN : public HAN_DeviceBase {
        friend struct JsonSchema::HAN::Extractors; // the cfg extractor sets the private fields

    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }

        explicit HAN(DeviceCreateContext& context);
        ~HAN() override;

        void loop() override;
        void PrintTo(StringBuilderStreamer& sbs) override;

    private:
        static const DeviceFunctionTable FunctionTable;
        static const FunctionEntry<FunctionTypes::ReadToHALValue> readValueFunctions[];
        static const FunctionEntry<FunctionTypes::ReadString> readStringFunctions[];

        /** one read function per value (I = Drivers::HAN::Obis) */
        template<uint32_t I> static HALOperationResult readObis(Device* device, HALValue& val);
        static HALOperationResult readString_all_Function(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs);

        // from the cfg (DALHAL_HAN_JSON_Schema.cpp)
        uint8_t uartPort = 0;
        uint8_t rxPin = 0;
        bool invert = true;
        uint32_t baud = 115200;
        uint32_t timeoutMs = 60000;

        Drivers::UART_Port* uart = nullptr;
        Drivers::HAN::P1Parser parser;
        uint32_t lastTelegramMs = 0;

        /** opens the UART port (receive only) */
        void start();
        /** a valid telegram within timeoutMs */
        bool fresh() const;
    };

}

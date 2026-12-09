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

// HAN, see DALHAL_HAN.h

#include "DALHAL_HAN.h"

#include <Arduino.h> // millis
#include <cstdio>

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include "DALHAL_HAN_JSON_Schema.h"

#define DALHAL_HAN_RX_BUFFER 1024 // the driver receive buffer, a telegram is ~600 bytes
#define DALHAL_HAN_CHUNK 128      // bytes read per step

namespace DALHAL {

    using Drivers::HAN::Obis;
    using Drivers::HAN::ObisTable;
    using Drivers::HAN::OBIS_COUNT;

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase HAN::RegistryDefine = {
        Create,
        &JsonSchema::HAN::Root,
        DALHAL_REACTIVE_EVENT_TABLE(HAN),
        &HAN::FunctionTable
    };

    Device* HAN::Create(DeviceCreateContext& context) { return new HAN(context); }

    template<uint32_t I>
    HALOperationResult HAN::readObis(Device* device, HALValue& val) {
        const HAN& self = static_cast<const HAN&>(*device);
        if (!self.fresh() || !self.parser.Present((Obis)I)) return HALOperationResult::DataNotReady;
        val = self.parser.value[I];
        return HALOperationResult::Success;
    }

#define DALHAL_HAN_READ_ENTRY(OBIS, NAME, HELP) DALHAL_FUNCTION_ENTRY(NAME, HAN::readObis<(uint32_t)Obis::OBIS>, HELP)

    // the names must match Drivers::HAN::ObisTable (the JSON of the read string function uses that one)
    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadToHALValue> HAN::readValueFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(HAN::readObis<(uint32_t)Obis::PowerImport>, "active power import, kW"),
        DALHAL_HAN_READ_ENTRY(EnergyImport,         "energy",     "active energy import, kWh"),
        DALHAL_HAN_READ_ENTRY(EnergyExport,         "energyexp",  "active energy export, kWh"),
        DALHAL_HAN_READ_ENTRY(ReactiveEnergyImport, "renergy",    "reactive energy import, kvarh"),
        DALHAL_HAN_READ_ENTRY(ReactiveEnergyExport, "renergyexp", "reactive energy export, kvarh"),
        DALHAL_HAN_READ_ENTRY(PowerImport,          "power",      "active power import, kW"),
        DALHAL_HAN_READ_ENTRY(PowerExport,          "powerexp",   "active power export, kW"),
        DALHAL_HAN_READ_ENTRY(ReactivePowerImport,  "rpower",     "reactive power import, kvar"),
        DALHAL_HAN_READ_ENTRY(ReactivePowerExport,  "rpowerexp",  "reactive power export, kvar"),
        DALHAL_HAN_READ_ENTRY(L1PowerImport,        "p1",         "L1 active power import, kW"),
        DALHAL_HAN_READ_ENTRY(L1PowerExport,        "p1exp",      "L1 active power export, kW"),
        DALHAL_HAN_READ_ENTRY(L2PowerImport,        "p2",         "L2 active power import, kW"),
        DALHAL_HAN_READ_ENTRY(L2PowerExport,        "p2exp",      "L2 active power export, kW"),
        DALHAL_HAN_READ_ENTRY(L3PowerImport,        "p3",         "L3 active power import, kW"),
        DALHAL_HAN_READ_ENTRY(L3PowerExport,        "p3exp",      "L3 active power export, kW"),
        DALHAL_HAN_READ_ENTRY(L1Voltage,            "u1",         "L1 voltage, V"),
        DALHAL_HAN_READ_ENTRY(L2Voltage,            "u2",         "L2 voltage, V"),
        DALHAL_HAN_READ_ENTRY(L3Voltage,            "u3",         "L3 voltage, V"),
        DALHAL_HAN_READ_ENTRY(L1Current,            "i1",         "L1 current, A"),
        DALHAL_HAN_READ_ENTRY(L2Current,            "i2",         "L2 current, A"),
        DALHAL_HAN_READ_ENTRY(L3Current,            "i3",         "L3 current, A"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadString> HAN::readStringFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(HAN::readString_all_Function, "all values the meter sends, as a json object"),
    };

    constexpr DeviceFunctionTable HAN::FunctionTable = {
        EmptyFunctionTable<FunctionTypes::Exec>,

        DALHAL_FUNCTION_TABLE_ENTRY(readValueFunctions),
        EmptyFunctionTable<FunctionTypes::WriteHALValue>,

        EmptyFunctionTable<FunctionTypes::BracketOpRead>,
        EmptyFunctionTable<FunctionTypes::BracketOpWrite>,

        DALHAL_FUNCTION_TABLE_ENTRY(readStringFunctions),
        EmptyFunctionTable<FunctionTypes::WriteString>,
    };

    HAN::HAN(DeviceCreateContext& context) : HAN_DeviceBase(context.deviceType) {
        JsonSchema::HAN::Extractors::Apply(context, this); // the cfg values (DALHAL_HAN_JSON_Schema.cpp)
        start();
    }

    void HAN::start() {
        uart = Drivers::UART_Port::Open(uartPort, rxPin, Drivers::UART_Port::NO_PIN, baud, DALHAL_HAN_RX_BUFFER, 0);
        if (uart == nullptr) { GlobalLogger.Error(F("HAN - no UART port (see the log), not started")); return; }
        if (!uart->SetRxInvert(invert)) {
            GlobalLogger.Error(F("HAN - the RX signal can not be inverted on this platform, use an inverting stage and \"invert\": false"));
        }
    }

    HAN::~HAN() {
        delete uart; // the pin becomes an input
    }

    bool HAN::fresh() const {
        return parser.telegrams > 0 && (uint32_t)(millis() - lastTelegramMs) < timeoutMs;
    }

    void HAN::loop() {
        if (uart == nullptr) return;
        uint8_t buf[DALHAL_HAN_CHUNK];
        for (int round = 0; round < 8; round++) { // at most 1 KB per loop
            const size_t n = uart->Read(buf, sizeof(buf));
            if (n == 0) return;
            for (size_t i = 0; i < n; i++) {
                if (!parser.Feed(buf[i])) continue;
                lastTelegramMs = millis();
#if HAS_REACTIVE_VALUE_CHANGE(HAN)
                triggerValueChange();
#endif
            }
        }
    }

    /* static */
    HALOperationResult HAN::readString_all_Function(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs) {
        const HAN& self = static_cast<const HAN&>(*device);
        const bool fresh = self.fresh();
        sbs.write_jsonBool(F("valid"), fresh);
        sbs.write_json_value_separator();
        sbs.write_jsonNumber(F("telegrams"), self.parser.telegrams);
        sbs.write_json_value_separator();
        sbs.write_jsonNumber(F("crcErrors"), self.parser.crcErrors);
        if (!fresh) return HALOperationResult::Success;
        sbs.write_json_value_separator();
        sbs.write_jsonNumber(F("ageMs"), (uint32_t)(millis() - self.lastTelegramMs));
        for (uint32_t i = 0; i < OBIS_COUNT; i++) {
            if (!self.parser.Present((Obis)i)) continue;
            sbs.write_json_value_separator();
            sbs.write_jsonMemberStart(ObisTable[i].name);
            char num[24];
            const int n = snprintf(num, sizeof(num), "%.3f", (double)self.parser.value[i]); // %g would round the energy to 6 digits
            if (n > 0) sbs.write(num, (size_t)n);
        }
        return HALOperationResult::Success;
    }

    void HAN::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("rxpin"), (uint32_t)rxPin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("uart"), (uint32_t)uartPort);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("baud"), baud);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("invert"), invert);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("telegrams"), parser.telegrams);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("crcErrors"), parser.crcErrors);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), (uart == nullptr) ? F("error") : (fresh() ? F("receiving") : F("waiting")));
    }

}

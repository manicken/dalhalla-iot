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

// REGO600_PANEL, see DALHAL_REGO600_Panel.h

#include "DALHAL_REGO600_Panel.h"
#if defined(DALHAL_DEVICE_REGO600_PANEL)

#include <Arduino.h> // millis, pinMode, digitalWrite

#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>

#include "DALHAL_REGO600_Panel_JSON_Schema.h"

#define DALHAL_REGO600_PANEL_WRITES_PER_LOOP 16 // ~0.6 ms each on the panel bus
#define DALHAL_REGO600_PANEL_LOST_MS 1000       // the panel did not answer for this long: "panel" = 0

namespace DALHAL {

    using Drivers::REGO600::FrontPanelModel;

    __attribute__((used, externally_visible))
    constexpr Registry::DefineBase REGO600_Panel::RegistryDefine = {
        Create,
        &JsonSchema::REGO600_Panel::Root,
        DALHAL_REACTIVE_EVENT_TABLE(REGO600_PANEL),
        &REGO600_Panel::FunctionTable
    };

    Device* REGO600_Panel::Create(DeviceCreateContext& context) { return new REGO600_Panel(context); }

    // ---------------------------------------------------------------- functions

    template<uint8_t BUTTON>
    HALOperationResult REGO600_Panel::exec_button(Device* device) {
        REGO600_Panel& self = static_cast<REGO600_Panel&>(*device);
        if (self.mode != Mode::Mitm) return HALOperationResult::ExecutionFailed; // the bypass: not between them
        self.pressVirtual(BUTTON);
        return HALOperationResult::Success;
    }

    template<bool LEFT>
    HALOperationResult REGO600_Panel::exec_wheel(Device* device) {
        REGO600_Panel& self = static_cast<REGO600_Panel&>(*device);
        if (self.mode != Mode::Mitm) return HALOperationResult::ExecutionFailed; // the bypass: not between them
        self.model.Wheel(LEFT);
        return HALOperationResult::Success;
    }

    HALOperationResult REGO600_Panel::read_mitm(Device* device, HALValue& val) {
        val = (uint32_t)(static_cast<REGO600_Panel&>(*device).mode == Mode::Mitm ? 1 : 0);
        return HALOperationResult::Success;
    }

    HALOperationResult REGO600_Panel::read_panel(Device* device, HALValue& val) {
        val = (uint32_t)(static_cast<REGO600_Panel&>(*device).panelOk() ? 1 : 0);
        return HALOperationResult::Success;
    }

    HALOperationResult REGO600_Panel::read_leds(Device* device, HALValue& val) {
        const REGO600_Panel& self = static_cast<REGO600_Panel&>(*device);
        val = (uint32_t)(self.model.Byte4() & (FrontPanelModel::LED_PUMP | FrontPanelModel::LED_POWER |
              FrontPanelModel::LED_WARMWATER | FrontPanelModel::LED_ALARM | FrontPanelModel::LED_ADDHEAT));
        return HALOperationResult::Success;
    }

    HALOperationResult REGO600_Panel::read_backlight(Device* device, HALValue& val) {
        val = (uint32_t)((static_cast<REGO600_Panel&>(*device).model.Byte4() & FrontPanelModel::BACKLIGHT_OFF) ? 0 : 1);
        return HALOperationResult::Success;
    }

    HALOperationResult REGO600_Panel::write_mitm(Device* device, const HALValue& val) {
        if (val.isNumber() == false) return HALOperationResult::WriteValueNaN;
        REGO600_Panel& self = static_cast<REGO600_Panel&>(*device);
        self.enabled = val.toUInt() != 0;
        self.updateMode();
        return HALOperationResult::Success;
    }

    HALOperationResult REGO600_Panel::write_presstime(Device* device, const HALValue& val) {
        if (val.isNumber() == false) return HALOperationResult::WriteValueNaN;
        const uint32_t ms = val.toUInt();
        if (ms < 20 || ms > 10000) return HALOperationResult::WriteValueOutOfRange;
        static_cast<REGO600_Panel&>(*device).pressMs = ms;
        return HALOperationResult::Success;
    }

    /** one row as a JSON string: the printable ASCII as it is, the rest as \u00XX (the codes of the LCD) */
    static void writeRowText(StringBuilderStreamer& sbs, const uint8_t* row, uint8_t len) {
        sbs.write_doublequote();
        for (uint8_t i = 0; i < len; i++) {
            const uint8_t c = row[i];
            if (c == '"' || c == '\\') { sbs.write_char('\\'); sbs.write_char((char)c); }
            else if (c >= 0x20 && c <= 0x7E) sbs.write_char((char)c);
            else { sbs.write_char('\\'); sbs.write_char('u'); sbs.write_asHex((uint16_t)c); }
        }
        sbs.write_doublequote();
    }

    static void writeLeds(StringBuilderStreamer& sbs, const __FlashStringHelper* name, uint8_t bits) {
        sbs.write_jsonMemberStart(name);
        sbs.write_json_object_begin();
        sbs.write_jsonBool(F("power"), (bits & FrontPanelModel::LED_POWER) != 0); sbs.write_json_value_separator();
        sbs.write_jsonBool(F("pump"), (bits & FrontPanelModel::LED_PUMP) != 0); sbs.write_json_value_separator();
        sbs.write_jsonBool(F("addheat"), (bits & FrontPanelModel::LED_ADDHEAT) != 0); sbs.write_json_value_separator();
        sbs.write_jsonBool(F("warmwater"), (bits & FrontPanelModel::LED_WARMWATER) != 0); sbs.write_json_value_separator();
        sbs.write_jsonBool(F("alarm"), (bits & FrontPanelModel::LED_ALARM) != 0);
        sbs.write_json_object_end();
    }

    /* static */
    HALOperationResult REGO600_Panel::readString_screen(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs) {
        (void)zcStrParameters;
        const REGO600_Panel& self = static_cast<const REGO600_Panel&>(*device);
        const Model& m = self.model;
        sbs.write_jsonString(F("mode"), self.modeName());
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("panel"), self.panelOk());
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("complete"), m.AllKnown());
        // the codes of the LCD per row (hex), for the GUI that draws the characters (the CGRAM ones too)
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("raw"));
        sbs.write_json_array_begin();
        for (uint8_t r = 0; r < Model::ROWS; r++) {
            if (r > 0) sbs.write_json_value_separator();
            sbs.write_doublequote();
            for (uint8_t c = 0; c < Model::COLS; c++) sbs.write_asHex(m.Screen()[r * Model::COLS + c]);
            sbs.write_doublequote();
        }
        sbs.write_json_array_end();
        // the cells written since the man in the middle started (a bit per cell, row by row, as hex)
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("known"));
        sbs.write_doublequote();
        for (uint8_t i = 0; i < Model::ROWS * Model::COLS; i += 8) {
            uint8_t bits = 0;
            for (uint8_t k = 0; k < 8; k++) if (m.CellKnown((uint8_t)(i + k))) bits |= (uint8_t)(1u << k);
            sbs.write_asHex(bits);
        }
        sbs.write_doublequote();
        sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("lines"));
        sbs.write_json_array_begin();
        for (uint8_t r = 0; r < Model::ROWS; r++) {
            if (r > 0) sbs.write_json_value_separator();
            writeRowText(sbs, &m.Screen()[r * Model::COLS], Model::COLS);
        }
        sbs.write_json_array_end();
        sbs.write_json_value_separator(); writeLeds(sbs, F("leds"), m.Byte4());
        sbs.write_json_value_separator(); writeLeds(sbs, F("blink"), m.Byte5());
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("backlight"), (m.Byte4() & Model::BACKLIGHT_OFF) == 0);
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("cgramAlt"), (m.Byte4() & Model::CGRAM_ALT) != 0);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("regoReads"), self.readsSeen);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("regoWrites"), self.regoWrites);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("dropped"), self.slave ? self.slave->Dropped() : (uint32_t)0);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("panelErrors"), self.panelErrors);
        return HALOperationResult::Success;
    }

#if defined(DALHAL_BACKEND_PC)
    /* static */ // pc_sim: a read of the REGO600, the answer it gets
    HALOperationResult REGO600_Panel::readString_simread(Device* device, ZeroCopyString zcStrParameters, StringBuilderStreamer& sbs) {
        (void)zcStrParameters;
        REGO600_Panel& self = static_cast<REGO600_Panel&>(*device);
        if (self.slave == nullptr) return HALOperationResult::ExecutionFailed;
        uint8_t ab[2];
        self.slave->SimMasterRead(ab, 2);
        sbs.write_jsonNumber(F("a"), (uint32_t)ab[0]);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("b"), (uint32_t)ab[1]);
        return HALOperationResult::Success;
    }

    static int hexDigit(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    /* static */ // pc_sim: a write of the REGO600, hex bytes ("0203580604", spaces are skipped)
    HALOperationResult REGO600_Panel::writeString_simwrite(Device* device, const ZeroCopyString& zcStrParameters, StringBuilderStreamer& sbs) {
        REGO600_Panel& self = static_cast<REGO600_Panel&>(*device);
        if (self.slave == nullptr) return HALOperationResult::ExecutionFailed;
        uint8_t data[Drivers::I2C_Slave::MAX_RX];
        size_t len = 0;
        int high = -1;
        for (const char* p = zcStrParameters.start; p < zcStrParameters.end; p++) {
            if (*p == ' ') continue;
            const int d = hexDigit(*p);
            if (d < 0 || len >= sizeof(data)) return HALOperationResult::InvalidArgument;
            if (high < 0) { high = d; continue; }
            data[len++] = (uint8_t)((high << 4) | d);
            high = -1;
        }
        if (len == 0 || high >= 0) return HALOperationResult::InvalidArgument;
        self.slave->SimMasterWrite(data, len);
        sbs.write_jsonNumber(F("bytes"), (uint32_t)len);
        return HALOperationResult::Success;
    }
#endif

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::Exec> REGO600_Panel::execFunctions[] = {
        DALHAL_FUNCTION_ENTRY("left", REGO600_Panel::exec_button<FrontPanelModel::Left>, "press the left button (presstime ms)"),
        DALHAL_FUNCTION_ENTRY("middle", REGO600_Panel::exec_button<FrontPanelModel::Middle>, "press the middle button (presstime ms)"),
        DALHAL_FUNCTION_ENTRY("right", REGO600_Panel::exec_button<FrontPanelModel::Right>, "press the right button (presstime ms)"),
        DALHAL_FUNCTION_ENTRY("power", REGO600_Panel::exec_button<FrontPanelModel::Power>, "press the power button (presstime ms)"),
        DALHAL_FUNCTION_ENTRY("wheelleft", REGO600_Panel::exec_wheel<true>, "turn the wheel one step left"),
        DALHAL_FUNCTION_ENTRY("wheelright", REGO600_Panel::exec_wheel<false>, "turn the wheel one step right"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadToHALValue> REGO600_Panel::readValueFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(REGO600_Panel::read_mitm, "1 = the man in the middle runs (the bypass is off)"),
        DALHAL_FUNCTION_ENTRY("mitm", REGO600_Panel::read_mitm, "1 = the man in the middle runs (the bypass is off)"),
        DALHAL_FUNCTION_ENTRY("panel", REGO600_Panel::read_panel, "1 = the real panel answered within 1 s"),
        DALHAL_FUNCTION_ENTRY("leds", REGO600_Panel::read_leds, "the LED bits: 0x02 pump 0x04 power 0x08 warm water 0x10 alarm 0x20 add heat"),
        DALHAL_FUNCTION_ENTRY("backlight", REGO600_Panel::read_backlight, "1 = the backlight is on"),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteHALValue> REGO600_Panel::writeValueFunctions[] = {
        DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("mitm", REGO600_Panel::write_mitm, "1/0: run the man in the middle / the bypass (the pulses stop)", FunctionValueType::_UInt_),
        DALHAL_FUNCTION_ENTRY_WITH_VAL_TYPE("presstime", REGO600_Panel::write_presstime, "ms a virtual button is held, 20-10000", FunctionValueType::_UInt_),
    };

    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::ReadString> REGO600_Panel::readStringFunctions[] = {
        DALHAL_PRIMARY_FUNCTION_ENTRY(REGO600_Panel::readString_screen, "JSON: mode, the screen (raw codes, known cells, text), LEDs, counters"),
#if defined(DALHAL_BACKEND_PC)
        DALHAL_FUNCTION_ENTRY("simread", REGO600_Panel::readString_simread, "pc_sim: a read of the REGO600, the bytes A and B it gets"),
#endif
    };

#if defined(DALHAL_BACKEND_PC)
    __attribute__((used, externally_visible))
    constexpr FunctionEntry<FunctionTypes::WriteString> REGO600_Panel::writeStringFunctions[] = {
        DALHAL_FUNCTION_ENTRY("simwrite", REGO600_Panel::writeString_simwrite, "pc_sim: a write of the REGO600, hex bytes: row col char byte4 byte5"),
    };
#endif

    constexpr DeviceFunctionTable REGO600_Panel::FunctionTable = {
        DALHAL_FUNCTION_TABLE_ENTRY(execFunctions),

        DALHAL_FUNCTION_TABLE_ENTRY(readValueFunctions),
        DALHAL_FUNCTION_TABLE_ENTRY(writeValueFunctions),

        EmptyFunctionTable<FunctionTypes::BracketOpRead>,
        EmptyFunctionTable<FunctionTypes::BracketOpWrite>,

        DALHAL_FUNCTION_TABLE_ENTRY(readStringFunctions),
#if defined(DALHAL_BACKEND_PC)
        DALHAL_FUNCTION_TABLE_ENTRY(writeStringFunctions),
#else
        EmptyFunctionTable<FunctionTypes::WriteString>,
#endif
    };

    // ---------------------------------------------------------------- device

    REGO600_Panel::REGO600_Panel(DeviceCreateContext& context) : REGO600_Panel_DeviceBase(context.deviceType) {
        JsonSchema::REGO600_Panel::Extractors::Apply(context, this); // the cfg values (DALHAL_REGO600_Panel_JSON_Schema.cpp)
        start();
    }

    void REGO600_Panel::start() {
        if (pulsePin >= 0) { pinMode(pulsePin, OUTPUT); digitalWrite(pulsePin, LOW); } // no pulses: the bypass
        panel = Drivers::I2C_Bus::Open(panelBus, panelSdaPin, panelSckPin, panelFreq);
        if (panel == nullptr) { GlobalLogger.Error(F("REGO600_PANEL - the panel bus could not start (see the log)")); return; }
        slave = Drivers::I2C_Slave::Open(regoBus, regoSdaPin, regoSckPin, Model::ADDR);
        if (slave == nullptr) { GlobalLogger.Error(F("REGO600_PANEL - the REGO600 side (I2C slave) could not start (see the log)")); return; }
        readsSeen = slave->Reads();
        fillAnswer();
        mode = Mode::Off;
        updateMode();
    }

    REGO600_Panel::~REGO600_Panel() {
        if (pulsePin >= 0) { digitalWrite(pulsePin, LOW); pinMode(pulsePin, INPUT); }
        delete slave;
        delete panel;
    }

    bool REGO600_Panel::panelOk() const {
        return panelEverOk && (uint32_t)(millis() - lastPanelOkMs) < DALHAL_REGO600_PANEL_LOST_MS;
    }

    const char* REGO600_Panel::modeName() const {
        switch (mode) {
            case Mode::Mitm: return "mitm";
            case Mode::Off: return "bypass";
            default: return "error";
        }
    }

    void REGO600_Panel::pressVirtual(uint8_t button) {
        model.PressVirtual((Model::Button)button);
        uint32_t at = millis() + pressMs;
        if (at == 0) at = 1; // 0 = not pressed
        releaseAtMs[button] = at;
    }

    /** the writes of the REGO600: into the screen copy and to the panel as they are */
    void REGO600_Panel::forwardWrites() {
        uint8_t buf[Drivers::I2C_Slave::MAX_RX];
        for (int i = 0; i < DALHAL_REGO600_PANEL_WRITES_PER_LOOP; i++) {
            const size_t len = slave->Receive(buf, sizeof(buf));
            if (len == 0) return;
            regoWrites++;
            model.ApplyWrite(buf, len);
            if (!panel->Write(Model::ADDR, buf, len)) panelErrors++;
        }
    }

    void REGO600_Panel::pollPanel(uint32_t now) {
        if ((uint32_t)(now - lastPollMs) < pollMs) return;
        lastPollMs = now;
        uint8_t ab[2];
        if (panel->Read(Model::ADDR, ab, 2) != 2) { panelErrors++; return; }
        lastPanelOkMs = now;
        panelEverOk = true;
        model.ApplyPanelRead(ab[0], ab[1]);
    }

    void REGO600_Panel::releaseButtons(uint32_t now) {
        for (uint8_t bit = 2; bit <= 5; bit++) {
            if (releaseAtMs[bit] == 0 || (int32_t)(now - releaseAtMs[bit]) < 0) continue;
            releaseAtMs[bit] = 0;
            model.ReleaseVirtual((Model::Button)bit);
        }
    }

    /** the TX FIFO: the answer of the next read, then the idle answer for the reads after it (a late loop) */
    void REGO600_Panel::fillAnswer() {
        uint8_t tx[Drivers::I2C_Slave::MAX_TX];
        model.Answer(&tx[0]);
        uint8_t idle[2];
        model.IdleAnswer(idle);
        for (size_t i = 2; i + 1 < sizeof(tx); i += 2) { tx[i] = idle[0]; tx[i + 1] = idle[1]; }
        slave->SetTx(tx, sizeof(tx));
    }

    void REGO600_Panel::updateMode() {
        if (mode == Mode::Error) return;
        const Mode next = enabled ? Mode::Mitm : Mode::Off;
        if (next == mode) return;
        mode = next;
        if (mode == Mode::Mitm) { model.MarkAllStale(); panelEverOk = false; } // the writes of the bypass time were not seen
        else if (pulsePin >= 0) { digitalWrite(pulsePin, LOW); pulseLevel = false; }
#if HAS_REACTIVE_STATE_CHANGE(REGO600_PANEL)
        triggerStateChange();
#endif
    }

    /** the keep-alive of the bypass switch: toggles only from the loop, so a crash or a stuck loop stops it */
    void REGO600_Panel::pulse(uint32_t now) {
        if (pulsePin < 0 || mode != Mode::Mitm) return;
        const uint32_t halfPeriodMs = 500u / pulseHz;
        if ((uint32_t)(now - lastPulseMs) < halfPeriodMs) return;
        lastPulseMs = now;
        pulseLevel = !pulseLevel;
        digitalWrite(pulsePin, pulseLevel ? HIGH : LOW);
    }

    void REGO600_Panel::loop() {
        if (mode == Mode::Error) return;
        const uint32_t now = millis();
        if (mode != Mode::Mitm) {
            // the bypass: the REGO600 drives the panel itself, this master must stay off that bus
            uint8_t drop[Drivers::I2C_Slave::MAX_RX];
            while (slave->Receive(drop, sizeof(drop)) != 0) {}
            readsSeen = slave->Reads();
            return;
        }
        forwardWrites();
        const uint32_t reads = slave->Reads();
        if (reads != readsSeen) { readsSeen = reads; model.AfterRead(); } // the first answer was used, the rest were idle
        pollPanel(now);
        releaseButtons(now);
        if (model.TakeAnswerChanged()) fillAnswer();
        pulse(now);
        if (model.Version() != reportedVersion) {
            reportedVersion = model.Version();
#if HAS_REACTIVE_VALUE_CHANGE(REGO600_PANEL)
            triggerValueChange();
#endif
        }
    }

    void REGO600_Panel::PrintTo(StringBuilderStreamer& sbs) {
        Device::PrintTo(sbs);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("regobus"), (uint32_t)regoBus);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("regosdapin"), (uint32_t)regoSdaPin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("regosckpin"), (uint32_t)regoSckPin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("panelbus"), (uint32_t)panelBus);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("panelsdapin"), (uint32_t)panelSdaPin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("panelsckpin"), (uint32_t)panelSckPin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("panelfreq"), panelFreq);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("pulsepin"), (int32_t)pulsePin);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("pulsehz"), pulseHz);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("pollms"), pollMs);
        sbs.write_json_value_separator(); sbs.write_jsonNumber(F("presstime"), pressMs);
        sbs.write_json_value_separator(); sbs.write_jsonString(F("state"), modeName());
        sbs.write_json_value_separator(); sbs.write_jsonBool(F("panel"), panelOk());
    }

}

#endif

/*
  Dalhalla IoT — JSON-configured HAL/DAL + Script Engine
  HAL = Hardware Abstraction Layer
  DAL = Device Abstraction Layer

  Provides IoT firmware building blocks for home automation and smart sensors.

  Copyright (C) 2026 Jannik Svensson

  Permission is hereby granted, free of charge, to any person obtaining a copy
  of this software and associated documentation files (the "Software"), to deal
  in the Software without restriction, including without limitation the rights
  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
  copies of the Software, and to permit persons to whom the Software is
  furnished to do so, subject to the following conditions:

  The above copyright notice and this permission notice shall be included in all
  copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  SOFTWARE.
*/


#include "DALHAL_DevicesRegistry.h"
#include <System/Platform/Platform.h>

// devices that are not ported to the ESP-IDF backend yet, remove a device from this group when its port exists
// (now only the obsolete REST_VAR/REST_CMD, which are not registered anyway)
#if !defined(DALHAL_BACKEND_ESPIDF) && !defined(DALHAL_BACKEND_PICOSDK)
#define DALHAL_REGISTRY_ARDUINO_ONLY_DEVICES

#endif

// all HAL devices to use here
#include <DALHAL/Devices/Script/ScriptVariable/DALHAL_ScriptVariable.h>
#include <DALHAL/Devices/Script/ScriptVariableReadOnly/DALHAL_ScriptVariableReadOnly.h>
#include <DALHAL/Devices/Script/ScriptVariableWriteOnlyTest/DALHAL_ScriptVariableWriteOnlyTest.h>
#include <DALHAL/Devices/Script/ScriptArray/DALHAL_ScriptArray.h>

#include <DALHAL/Devices/GeneralInputs/ButtonInput/DALHAL_ButtonInput.h>
#include <DALHAL/Devices/GeneralInputs/AnalogInput/DALHAL_AnalogInput.h>
#include <DALHAL/Devices/GeneralInputs/DigitalInput/DALHAL_DigitalInput.h>

#include <DALHAL/Devices/GeneralOutputs/DigitalOutput/DALHAL_DigitalOutput.h>
//#include <DALHAL/Devices/GeneralOutputs/PWMAnalogWrite/DALHAL_PWMAnalogWrite.h> OBSOLETE TO BE REMOVED
#include <DALHAL/Devices/GeneralOutputs/SinglePulseOutput/DALHAL_SinglePulseOutput.h>

#include <DALHAL/Devices/I2C_Master/DALHAL_I2C_Master.h> // Drivers/I2C, all backends
#include <DALHAL/Devices/SPI_Master/DALHAL_SPI_Master.h> // ESP32 family (DALHAL_SPI_MASTER_SUPPORT)
#include <DALHAL/Devices/REGO600/DALHAL_REGO600.h> // Drivers/UART, all backends
#include <DALHAL/Devices/UART_Bridge/DALHAL_UART_Bridge.h> // ESP-IDF only (DALHAL_DEVICE_UART_BRIDGE)
#include <DALHAL/Devices/HAN/DALHAL_HAN.h> // the HAN port (P1) of an electricity meter, Drivers/UART, all backends
#include <DALHAL/Devices/REGO600_Panel/DALHAL_REGO600_Panel.h> // ESP-IDF + pc_sim (DALHAL_DEVICE_REGO600_PANEL), I2C slave + master
#include <DALHAL/Devices/FX_RP2040/DALHAL_FX_RP2040.h> // ESP-IDF + pc_sim (DALHAL_DEVICE_FX_RP2040), the RP2040 LED driver (flagpole tree)
#include <DALHAL/Devices/SWD_Bridge/DALHAL_SWD_Bridge.h> // ESP-IDF + pc_sim (DALHAL_DEVICE_SWD_BRIDGE), SWD probe/flash of a microcontroller

#include <DALHAL/Devices/Sensors/OneWireTemp/DALHAL_OneWireTemp.h> // Drivers/OneWire, all backends

#include <DALHAL/Devices/Sensors/DHT/DALHAL_DHT.h> // Drivers/DHT, all backends

#if defined(DALHAL_HAS_WS2812FX)
#include <DALHAL/Devices/Lights/WS2812/DALHAL_WS2812.h> // WS2812FX, ESP-IDF: Drivers/WS2812 (RMT)
#endif

#include <DALHAL/Devices/RF433/DALHAL_TX433.h>

#include <DALHAL/Devices/DeviceContainer/DALHAL_DeviceContainer.h>

#include <DALHAL/Devices/DataStorageServices/ThingSpeak/DALHAL_ThingSpeak.h>

#include <DALHAL/Devices/HomeAssistant/DALHAL_HomeAssistant.h>

#include <DALHAL/Devices/Actuators/Actuator/DALHAL_Actuator.h>
#include <DALHAL/Devices/Actuators/PWM_Servo/DALHAL_PWM_Servo.h>
#include <DALHAL/Devices/Actuators/LatchingRelay/DALHAL_LatchingRelay.h>
#include <DALHAL/Devices/Scheduler/DALHAL_SchedulerRoot.h> // SCHEDULER with its schedule items

#if defined(DALHAL_REGISTRY_ARDUINO_ONLY_DEVICES)
#include <DALHAL/Devices/API/REST_Value/DALHAL_REST_Value.h>
#include <DALHAL/Devices/API/REST_Cmd/DALHAL_REST_Cmd.h>
#endif

// this is only a template device and should only be enabled(uncommented)
// when major changes are done to the system, 
// to make sure that the template is updated as well
#include <DALHAL/Devices/Template/DALHAL__Template_.h> 

// DALHAL_MINIMAL (build flag): only the simple devices (script vars, digital I/O, button, relays, container,
// HomeAssistant), for small builds like 1 MB ESP8266 smart plugs; the code of the others is not linked
// (nothing refers to it any more, --gc-sections drops it)
namespace DALHAL {

    constexpr Registry::Item items[] = {

         /** ---------------- Script-backed Devices ---------------- */
#if !defined(DALHAL_MINIMAL)
        {"VAR", &ScriptVariable::RegistryDefine},
        {"CONSTVAR", &ScriptVariableReadOnly::RegistryDefine},

        {"WRITEVAR", &ScriptVariableWriteOnlyTest::RegistryDefine}, // only a development test device, that is used when testing write only functionality

        {"ARRAY", &ScriptArray::RegistryDefine},
#endif
        /** ---------------- Core Devices ---------------- */
        {"DIN", &DigitalInput::RegistryDefine},
        {"DOUT", &DigitalOutput::RegistryDefine},
#if !defined(DALHAL_MINIMAL)
        {"DPOUT", &SinglePulseOutput::RegistryDefine},
#endif
#if defined(ESP32) || defined(_WIN32) || defined(DALHAL_PLATFORM_TEENSY4)
        {"ADC", &AnalogInput::RegistryDefine},
#endif
        //{"PWM_AW", PWMAnalogWrite::RegistryDefine}, OBSOLETE TO BE REMOVED
        //{"PWM_AW_CFG", PWMAnalogWriteConfig::RegistryDefine}, OBSOLETE TO BE REMOVED

#if !defined(DALHAL_MINIMAL)
        /** ---------------- OneWire / Sensors ---------------- */
#if defined(DALHAL_DEVICE_ONEWIRE_TEMPERATURE_SENSORS)
        {"1WTG", &OneWireTempGroup::RegistryDefine},
        {"1WTB", &OneWireTempBusAtRoot::RegistryDefine},
        {"1WTD", &OneWireTempDeviceAtRoot::RegistryDefine},
#endif

        /** ---------------- Other / Sensors ---------------- */
        {"DHT", &DHT::RegistryDefine},

        /** ---------------- Lights ---------------- */
#if defined(DALHAL_HAS_WS2812FX)
        {"WS2812", &WS2812::RegistryDefine},
#endif


        /** ---------------- Buses ---------------- */
        {"I2C", &I2C_Master::RegistryDefine},
#if defined(DALHAL_SPI_MASTER_SUPPORT)
        {"SPI", &SPI_Master::RegistryDefine},
#endif

        /** ---------------- Heat pump (UART) ---------------- */
#if defined(DALHAL_DEVICE_REGO600_HEATPUMP_CONTROLLER)
        {"REGO600", &REGO600::RegistryDefine},
#endif
#if defined(DALHAL_DEVICE_UART_BRIDGE)
        {"UART_BRIDGE", &UART_Bridge::RegistryDefine}, // the UART over raw TCP and/or WebSocket
#endif
#if defined(DALHAL_DEVICE_HAN)
        {"HAN", &HAN::RegistryDefine}, // electricity meter HAN port (P1), receive only
#endif
#if defined(DALHAL_DEVICE_REGO600_PANEL)
        {"REGO600_PANEL", &REGO600_Panel::RegistryDefine}, // man in the middle on the front panel I2C of the REGO600
#endif
#if defined(DALHAL_DEVICE_FX_RP2040)
        {"FX_RP2040", &FX_RP2040::RegistryDefine}, // the RP2040 LED driver over the FX link (UART)
#endif
#if defined(DALHAL_DEVICE_SWD_BRIDGE)
        {"SWD_BRIDGE", &SWD_Bridge::RegistryDefine}, // SWD port to a microcontroller: probe, firmware update
#endif

        /** ---------------- RF / Communication ---------------- */
        {"TX433", &TX433::RegistryDefine},

        
        /** -------------- Virtual Devices --------- */
        //{"REST_VAR", REST_Value::RegistryDefine}, // obsolete as the REST API cannot handle long running requests, and is extremely unstable
        //{"REST_CMD", REST_Cmd::RegistryDefine}, // obsolete as the REST API cannot handle long running requests, and is extremely unstable

        /** ---------------- Device Containers ---------------- */
        {"CONTAINER", &DeviceContainer::RegistryDefine},
        /** ---------------- Scheduler ---------------- */
        {"SCHEDULER", &SchedulerRoot::RegistryDefine}, // the items have no type, the kind follows from their fields
#endif // !DALHAL_MINIMAL
        /** ---------------- External / Cloud / API Devices ---------------- */
#if !defined(DALHAL_MINIMAL)
        {"THINGSPEAK", &ThingSpeak::RegistryDefine},
#endif
        {"HOMEASSISTANT", &HomeAssistant::RegistryDefine},
#if !defined(DALHAL_MINIMAL)
        /** ---------------- Actuators / Outputs ---------------- */
        {"ACTUATOR", &Actuator::RegistryDefine},
        {"RELAY_LATCHING", &LatchingRelay::RegistryDefine},
#endif
#if (defined(ESP32) || defined(_WIN32) || defined(DALHAL_PLATFORM_TEENSY4)) && !defined(DALHAL_MINIMAL)
        {"PWM_SERVO", &PWM_Servo::RegistryDefine}, // was LEDC_SERVO
#endif

        /** ---------------- Inputs ---------------- */
        {"BUTTON", &ButtonInput::RegistryDefine},

        /** template device */
#if defined(DALHAL_DEVICE__TEMPLATE_) && !defined(DALHAL_MINIMAL)
        {"TEMPLATE", &_Template_::RegistryDefine},
#endif
    };

    constexpr Registry::DeviceRegistry RootDevicesRegistry = {items, sizeof(items)/sizeof(items[0]), "ROOT", "ROOT"};

}
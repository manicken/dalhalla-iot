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

#pragma once




//#include <ArduinoJson.h>
#include <stdlib.h>

#include <DALHAL/Core/Types/DALHAL_ZeroCopyString.h>
#include <DALHAL/API/DALHAL_StringBuilderStreamer.h>
#include <System/Platform/Platform.h> // DALHAL_BACKEND_* for DALHAL_GPIO_BITBANG

/*
    this file is only intended to manage which functions that are assigned to a specific GPIO pin
    that table is stored into a JSON file
    this will also contain the webserver functions, such as retrival of available GPIO pins

    in the client UI:
    GPIO pin selection should be from a predefined list of available GPIO:s
    so that GPIO:s that are assigned to fixed hardware functions such as
    I2C,UART,SPI,SD-card, etc.
    do not collide 
*/

#include <cstdint>

#undef OUT
#undef IN

#define DALHAL_CMD_EXEC_GPIO_LIST_MODE_STRING   "string"
#define DALHAL_CMD_EXEC_GPIO_LIST_MODE_HEX      "hex"
#define DALHAL_CMD_EXEC_GPIO_LIST_MODE_BINARY   "binary"
#define DALHAL_GPIO_MGR_PINFUNC_TYPE             uint32_t



namespace DALHAL {
    namespace GPIO_manager
    {
        namespace PinFunc {
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE Reserved = 0x01;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE SpecialAtBoot = 0x02;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE LOW2BOOT = 0x04;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE HIGH2BOOT = 0x08;        
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE OUT = 0x10;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE IN = 0x20;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE AIN = 0x40;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE AOUT = 0x80;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE UNDERSIDE = 0x100;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE UARTFLASH = 0x200;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE JTAG = 0x400;

           // ── protocols the pin can carry ──
           // through the GPIO matrix (ESP32 family: almost any pin, in hardware) or in software (Arduino bitbang).
           // A field asks for the protocol together with the direction of its signal, e.g. I2C|IN|OUT for SDA,
           // UART|OUT for TX, UART|IN for RX, so an input only pin can be a RX but never a TX.
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE I2C = 0x800;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE UART = 0x1000;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE SPI = 0x2000;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE PWM = 0x4000;    // LEDC on ESP32, analogWrite on ESP8266
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE PULSE = 0x8000;  // exact pulse timing: RMT on ESP32 (WS2812, 1-Wire, DHT, RF433, IR), bitbang on Arduino
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE TOUCH = 0x10000; // capacitive touch, fixed pins

           // ── dedicated pins ──
           // fixed hardware pins of a peripheral (IO MUX on ESP32, the only hardware pins on ESP8266): no GPIO matrix
           // in between, so the highest data rates (e.g. SPI 80 MHz instead of 40 MHz). The cfg editor shows them, so
           // they can be chosen on purpose; a pin with a dedicated function has the protocol bit above too.
           // Which signal of the peripheral it is (VSPI_MOSI, U0TXD ...) is the hw name of the pin (gpio_pin::hw).
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE DED_I2C = 0x100000;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE DED_UART = 0x200000;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE DED_SPI = 0x400000;
           constexpr DALHAL_GPIO_MGR_PINFUNC_TYPE DED_SDMMC = 0x800000;
        }

// every protocol that the GPIO matrix of the ESP32 family can put on a pin (the direction is checked by IN/OUT)
#define DALHAL_GPIO_MATRIX  (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::UART | GPIO_manager::PinFunc::SPI | GPIO_manager::PinFunc::PWM | GPIO_manager::PinFunc::PULSE)

// "Arduino any gpio support": the protocols Arduino does in software on any pin (ESP8266: Wire, SoftwareSerial,
// OneWire, DHT). Only the Arduino backend has these drivers, so it is on there and off on ESP-IDF, where only real
// hardware support counts; define DALHAL_GPIO_NO_BITBANG to have the strict hardware rules on Arduino too.
// Teensy 4: Wire and the serial ports are hardware on fixed pins, only the pulse timing (OneWire, DHT) is software
#if defined(DALHAL_PLATFORM_TEENSY4) && !defined(DALHAL_GPIO_NO_BITBANG)
#define DALHAL_GPIO_BITBANG  (GPIO_manager::PinFunc::PULSE)
#elif defined(DALHAL_BACKEND_ARDUINO) && !defined(DALHAL_GPIO_NO_BITBANG)
#define DALHAL_GPIO_BITBANG  (GPIO_manager::PinFunc::I2C | GPIO_manager::PinFunc::UART | GPIO_manager::PinFunc::PULSE)
#else
#define DALHAL_GPIO_BITBANG  0
#endif

        enum PinReservationType {
            FREE,
            DYNAMIC,
            STATIC,
            SYSTEM_RESERVED
        };

        /*enum class PinFunc : DALHAL_GPIO_MGR_PINFUNC_TYPE {
            
        };*/

        typedef struct {
            PGM_P Name;
            DALHAL_GPIO_MGR_PINFUNC_TYPE func;
        } PinFuncDef;

        enum class PrintListMode {
            String,
            Hex,
            Binary
        };

        enum class CheckPinResult {
            Success,
            NotFound,
            InUse,
            ModeMismatch
        };

#if defined(ESP32) || defined(_WIN32) || defined(__linux__) || defined(__APPLE__)
        using BASE_MSG_TYPE = char;
        #define BASE_MSG_TYPE_FUNC(msg) msg
        #define BASE_MSG_TYPE_GET_FUNC(msg) F(msg)
#elif defined(ESP8266)
        using BASE_MSG_TYPE = __FlashStringHelper;
        #define BASE_MSG_TYPE_FUNC(msg) F(msg)
        #define BASE_MSG_TYPE_GET_FUNC(msg) msg
#else   // flash that is read like RAM (Teensy 4, RP2040 ...): a plain char*, F() of a variable is not possible there
        using BASE_MSG_TYPE = char;
        #define BASE_MSG_TYPE_FUNC(msg) msg
        #define BASE_MSG_TYPE_GET_FUNC(msg) reinterpret_cast<const __FlashStringHelper*>(msg)
#endif

        struct CheckPinResultError {
            const BASE_MSG_TYPE* baseMsg;

            std::string msg;

            CheckPinResultError(const BASE_MSG_TYPE* baseMsg, std::string msg) : baseMsg(baseMsg), msg(msg) {}
        };

        typedef struct {
            int8_t pin; // int8 should be enought for most targets as that mean 127 pins
            DALHAL_GPIO_MGR_PINFUNC_TYPE func;
            const char* hw; // the dedicated hardware signals of the pin (e.g. "VSPI_MOSI"), nullptr when none
        } gpio_pin;

        //std::string describePinFunctions(DALHAL_GPIO_MGR_PINFUNC_TYPE pinFuncMask);
        void describePinFunctions(DALHAL_GPIO_MGR_PINFUNC_TYPE pinFuncMask, StringBuilderStreamer& sbs);
        
        void ClearAllReservations();
        /**
         * Validates and reserves a pin during configuration load/reload phase.
         *
         * This function is only used while building system state from config.
         * It assumes that dynamic reservations have been cleared prior to use.
         *
         * Not intended for incremental runtime allocation.
         */
        CheckPinResult TryReservePin(uint8_t pin, DALHAL_GPIO_MGR_PINFUNC_TYPE pinFuncMask);
        /**
         * Locks a pin for a part of the system that is found at boot (e.g. the SD card), before the config is
         * loaded: ClearAllReservations() keeps it and a cfg.json device that uses it gets an error naming the owner.
         * owner must be a static string. A DYNAMIC reservation (made while /sys/cfg.json was validated) is taken
         * over. False when the pin is not in the list or already locked by the system.
         */
        bool ReserveSystemPin(uint8_t pin, const char* owner);
        /** true when the pin is in the list and not reserved at all */
        bool IsPinFree(uint8_t pin);
        /** true when the pin is in the list and reserved (by the cfg, a device or the system) */
        bool IsPinReserved(uint8_t pin);
        /** gives a pin of ReserveSystemPin() back (e.g. the boot probe found nothing) */
        void ReleaseSystemPin(uint8_t pin);

        /** the item that the following TryReservePin() calls are for (its uid path, set while a cfg is validated) */
        void SetReserveOwner(const std::string& owner);
        const std::string& GetReserveOwner();
        /** keeps which pins the cfg that is being loaded uses, and by which item (hal/meta/gpio "used"), call after
            its validation, before the devices are created (DeviceManager::ParseJSON) */
        void SnapshotCfgUse();
        /** no cfg loaded any more (unload) */
        void ClearCfgUse();
        CheckPinResultError GetCheckPinResultError(CheckPinResult res, uint8_t pin, DALHAL_GPIO_MGR_PINFUNC_TYPE pinFuncMask);

        void triStateAvailablePins();

        void GetList(ZeroCopyString& zcMode, StringBuilderStreamer& sbs);
    }
}
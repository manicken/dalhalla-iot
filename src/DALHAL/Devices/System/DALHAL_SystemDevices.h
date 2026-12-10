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
  The item types of /sys/cfg.json (docs/SYSTEM_CONFIG.md): hardware that is set up at boot before the DALHAL
  runtime, validated with the same JsonSchema system as /hal/cfg.json against SystemRegistry.
  A permanent item locks its pins (GPIO_manager::ReserveSystemPin) when it is created; /hal/cfg.json devices
  can not use them.

    SPI    a SPI bus (ESP-IDF): "bus" index, "sck", "miso", "mosi"; SD/W5500 refer to it by its uid, a SPI node of
           /hal/cfg.json too ("sys": uid; choosing it is the opt-in, a bus without such a node stays the system's)
    I2C    an I2C bus: "bus" port, "sda", "scl", "freq"; an I2C node of /hal/cfg.json may use it ("sys": uid)
    SD_SDMMC  the SD card on the SDMMC port (ESP32 only, fixed pins): "width" 4|1, "pullup" (a GPIO that powers the
              pull-ups); without an SD item the boot autodetect looks for it
    SD_SPI    the SD card on a SPI bus (ESP-IDF): "spi" (uid of a SPI item), "cs", "khz"
              SD_SDMMC and SD_SPI share one instance (registry countGroup "SD"): one card, mounted at /sd
    W5500  Ethernet: "bus": <uid of a SPI item>, "cs", "irq" (optional, else polled), "rst" (optional),
           "mhz", static fallback "ip"/"gateway"/"subnet"/"dns" (used when DHCP gives no address)
    BootDisplay  an SSD1306 on I2C that shows the boot (DALHAL_BootDisplay.h), temporary: own pins "sda", "scl"
           ("bus" port, "freq"), or "sys": the uid of an I2C item; "addr" (hex, 3C), "height" 32|64, "onBootEnd"
           keep|clear|off
*/

#pragma once

#include <System/Platform/Platform.h>

#if defined(DALHAL_PLATFORM_ESP32)

#include <string>
#include <DALHAL/Core/Types/DALHAL_Device.h>
#include <DALHAL/Core/Types/DALHAL_Registry.h>
#include <DALHAL/Drivers/I2C/DALHAL_I2C_Bus.h>

namespace DALHAL {

    /** the registry of the /sys/cfg.json item types */
    extern const Registry::DeviceRegistry SystemRegistry;

#if defined(DALHAL_BACKEND_ESPIDF)
    class Sys_SPI : public Device {
    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

        explicit Sys_SPI(DeviceCreateContext& context);
        uint8_t busIndex = 0;
        int sck = -1, miso = -1, mosi = -1;
        bool open = false;
    };
#endif

    /** NTP: the time zone (POSIX TZ, with DST), the servers and how often the clock is synced again */
    class Sys_NTP : public Device {
    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

        explicit Sys_NTP(DeviceCreateContext& context);
    };

    class Sys_I2C : public Device {
    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

        explicit Sys_I2C(DeviceCreateContext& context);
        // the bus lives as long as the firmware runs (never deleted), /hal/cfg.json nodes borrow it ("sys")
        Drivers::I2C_Bus* bus = nullptr;
        int sda = -1, scl = -1;
    };

    /** the state of the SD card (both SD types) */
    class Sys_SD_Base : public Device {
    public:
        explicit Sys_SD_Base(const char* type) : Device(type) {}
        void PrintTo(StringBuilderStreamer& sbs) override;
        bool mounted = false;
    };

    class Sys_SD_SDMMC : public Sys_SD_Base {
    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        explicit Sys_SD_SDMMC(DeviceCreateContext& context);
    };

    class Sys_SD_SPI : public Sys_SD_Base {
    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        explicit Sys_SD_SPI(DeviceCreateContext& context);
    };

    class Sys_W5500 : public Device {
    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

        explicit Sys_W5500(DeviceCreateContext& context);
        bool configured = false;
    };

    /** the boot display (DALHAL_BootDisplay.h, DALHAL_Sys_BootDisplay.cpp), temporary: its own pins are reserved
        DYNAMIC while /sys/cfg.json is validated and are free for /hal/cfg.json */
    class Sys_BootDisplay : public Device {
    public:
        static const Registry::DefineBase RegistryDefine;
        static Device* Create(DeviceCreateContext& context);
        const Registry::DefineBase* GetRegistryDefine() override { return &RegistryDefine; }
        void PrintTo(StringBuilderStreamer& sbs) override;

        explicit Sys_BootDisplay(DeviceCreateContext& context);
        enum class OnBootEnd : uint8_t { Keep, Clear, Off };
        OnBootEnd onBootEnd = OnBootEnd::Keep;
        Drivers::I2C_Bus* bus = nullptr;  // the bus it draws on (own or the system's)
        bool ownsBus = false;             // own pins: closed when the boot ends, the pins become inputs
        int sda = -1, scl = -1;
        uint8_t addr = 0x3C;
        uint8_t height = 64;
        void* panel = nullptr;            // Adafruit_SSD1306*, nullptr = not started / released
        bool released = false;
    };

    /** the SPI item with this uid (created before its users), nullptr when there is none; ESP-IDF only */
    Device* FindSystemSpiBus(const char* uid);
    /** the I2C item with this uid, nullptr when there is none (used by I2C nodes of /hal/cfg.json, "sys") */
    Sys_I2C* FindSystemI2CBus(const char* uid);
}

#endif

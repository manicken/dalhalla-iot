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

#include "DALHAL_SystemRegistry.h"

#if defined(DALHAL_SYSTEM_CONFIG)

#if defined(DALHAL_PLATFORM_ESP32)
#include <sdkconfig.h>   // CONFIG_IDF_TARGET_*
#include <soc/soc_caps.h> // SOC_SDMMC_HOST_SUPPORTED
#include <System/Network/Links/EthW5500Link.h> // DALHAL_NET_W5500_SUPPORT
#endif

#include <DALHAL/Devices/System/Sys_SPI/DALHAL_Sys_SPI.h>
#include <DALHAL/Devices/System/Sys_I2C/DALHAL_Sys_I2C.h>
#include <DALHAL/Devices/System/Sys_NTP/DALHAL_Sys_NTP.h>
#include <DALHAL/Devices/System/Sys_SD/DALHAL_Sys_SD_SDMMC.h>
#include <DALHAL/Devices/System/Sys_SD/DALHAL_Sys_SD_SPI.h>
#include <DALHAL/Devices/System/Sys_W5500/DALHAL_Sys_W5500.h>
#include <DALHAL/Devices/System/Sys_BootDisplay/DALHAL_Sys_BootDisplay.h>
#include <DALHAL/Devices/System/Sys_Heartbeat/DALHAL_Sys_Heartbeat.h>
#include <DALHAL/Devices/System/Sys_Network/DALHAL_Sys_Network.h>

namespace DALHAL {

    // the instance limits (maxCount, countGroup) are what the hardware/drivers have: the SPI buses of the chip
    // (Drivers::SPI_Bus), one SDMMC port and one mounted card (/sd) for both SD types, one W5500 link
    // Teensy 4: SPI/SPI1/SPI2, the built-in SD slot of the 4.1 (SD_SDMMC) or a card on SPI
#if defined(DALHAL_PLATFORM_ESP32)
#if CONFIG_IDF_TARGET_ESP32
    constexpr uint8_t SPI_BUS_COUNT = 2; // VSPI, HSPI
    constexpr uint8_t I2C_PORT_COUNT = 2;
#else
    constexpr uint8_t SPI_BUS_COUNT = 1; // FSPI
    constexpr uint8_t I2C_PORT_COUNT = 1;
#endif
#endif

    constexpr Registry::Item systemItems[] = {
        {"Network", &Sys_Network::RegistryDefine, 1},
        {"Heartbeat", &Sys_Heartbeat::RegistryDefine, 1},
#if defined(DALHAL_PLATFORM_ESP32)
#if defined(DALHAL_BACKEND_ESPIDF)
        {"SPI", &Sys_SPI::RegistryDefine, SPI_BUS_COUNT},
#endif
        {"I2C", &Sys_I2C::RegistryDefine, I2C_PORT_COUNT},
        {"BootDisplay", &Sys_BootDisplay::RegistryDefine, 1},
        {"NTP", &Sys_NTP::RegistryDefine, 1},
#if SOC_SDMMC_HOST_SUPPORTED && CONFIG_IDF_TARGET_ESP32
        {"SD_SDMMC", &Sys_SD_SDMMC::RegistryDefine, 1, "SD"},
#endif
#if defined(DALHAL_BACKEND_ESPIDF)
        {"SD_SPI", &Sys_SD_SPI::RegistryDefine, 1, "SD"},
#endif
#if defined(DALHAL_BACKEND_ESPIDF) && DALHAL_NET_W5500_SUPPORT
        {"W5500", &Sys_W5500::RegistryDefine, 1},
#endif
#endif // DALHAL_PLATFORM_ESP32
#if defined(DALHAL_PLATFORM_TEENSY4)
        {"SPI", &Sys_SPI::RegistryDefine, 3}, // SPI, SPI1, SPI2
#if defined(ARDUINO_TEENSY41)
        {"SD_SDMMC", &Sys_SD_SDMMC::RegistryDefine, 1, "SD"}, // the built-in slot
#endif
        {"SD_SPI", &Sys_SD_SPI::RegistryDefine, 1, "SD"},
        {"W5500", &Sys_W5500::RegistryDefine, 1}, // instead of the built-in Ethernet (Network::EthNativeLink)
#endif // DALHAL_PLATFORM_TEENSY4
#if defined(DALHAL_BACKEND_PICOSDK)
        {"SPI", &Sys_SPI::RegistryDefine, 2}, // spi0, spi1
        {"W5500", &Sys_W5500::RegistryDefine, 1}, // the Ethernet of the Pico (MACRAW + lwIP)
#endif
        Registry::TerminatorItem,
 // never empty (Arduino ESP32-C3 has none of the above), not counted
    };

    constexpr Registry::DeviceRegistry SystemRegistry = {systemItems, sizeof(systemItems) / sizeof(systemItems[0]) - 1, "SYSTEM", "SYSTEM"};

}

#endif

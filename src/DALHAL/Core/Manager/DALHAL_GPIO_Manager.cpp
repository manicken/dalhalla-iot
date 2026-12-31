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

#include "DALHAL_GPIO_Manager.h"
#include <DALHAL/Support/ConvertHelper.h> // for Convert::toBin & Convert::toHex
#include <DALHAL/Support/DALHAL_Logger.h>
#include <DALHAL/Core/JsonConfig/DALHAL_JSON_Config_Strings.h>

#include <System/Platform/Platform.h> // Platform::ChipName()
#if defined(ESP32)
#include <driver/gpio.h> // gpio_config, used by triStateAvailablePins
#endif

namespace DALHAL {

    namespace GPIO_manager
    {
        static const gpio_pin NA_PIN = {-1, 0, nullptr};

        // func: what the pin can do (DALHAL_GPIO_Manager.h PinFunc), hw: its dedicated hardware signals (shown in the cfg editor)
        // ESP32 family: the GPIO matrix puts I2C/UART/SPI/PWM/RMT on any pin (DALHAL_GPIO_MATRIX), the direction is IN/OUT,
        // the DED_ bits are the IO MUX pins (no matrix in between, the fastest), from the IO MUX tables of the datasheets.
        // ESP8266: only the DED_ pins are hardware, the rest is done in software on Arduino (DALHAL_GPIO_BITBANG).
        constexpr gpio_pin available_gpio_list[] {
    #if defined(ESP8266)

            {0, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | PinFunc::PWM | DALHAL_GPIO_BITBANG)},  // (reserved for programming) only safe to use as a output
            {1, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::PWM | PinFunc::UART | PinFunc::DED_UART | DALHAL_GPIO_BITBANG), "U0TXD"},  // TXD0 (reserved for programming/UART) only safe to use as a output
            {2, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::PWM | PinFunc::UART | PinFunc::DED_UART | DALHAL_GPIO_BITBANG), "U1TXD"},  // TXD1 (reserved for debug) only safe to use as a output
            //{3, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // RXD0 (reserved for programming/UART)
            {4, (PinFunc::OUT | PinFunc::IN | PinFunc::PWM | DALHAL_GPIO_BITBANG)},    // I2C SDA (Arduino default, software I2C)
            {5, (PinFunc::OUT | PinFunc::IN | PinFunc::PWM | DALHAL_GPIO_BITBANG)},    // I2C SCL (Arduino default, software I2C)
            //{6, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // SDCLK (reserved for spi flash)
            //{7, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // SDD0 (reserved for spi flash)
            //{8, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // SDD1 (reserved for spi flash)
            //{9, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // SDD2 (reserved for spi flash)
            //{10, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // SDD3 (reserved for spi flash)
            //{11, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // SDCMD (reserved for spi flash)
            {12, (PinFunc::OUT | PinFunc::IN | PinFunc::PWM | PinFunc::SPI | PinFunc::DED_SPI | DALHAL_GPIO_BITBANG), "HSPI_MISO"}, // SPI MISO
            {13, (PinFunc::OUT | PinFunc::IN | PinFunc::PWM | PinFunc::SPI | PinFunc::DED_SPI | PinFunc::UART | PinFunc::DED_UART | DALHAL_GPIO_BITBANG), "HSPI_MOSI/U0RXD(swap)"}, // SPI MOSI
            {14, (PinFunc::OUT | PinFunc::IN | PinFunc::PWM | PinFunc::SPI | PinFunc::DED_SPI | DALHAL_GPIO_BITBANG), "HSPI_CLK"}, // SPI SCLK
            {15, (PinFunc::OUT | PinFunc::IN | PinFunc::PWM | PinFunc::SPI | PinFunc::DED_SPI | PinFunc::UART | PinFunc::DED_UART | DALHAL_GPIO_BITBANG), "HSPI_CS/U0TXD(swap)"}, // SPI CS/TXD2

    #elif defined(ESP32DEV) || defined(_WIN32) || defined(__linux__) || defined(__MAC__)
            {0, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX | PinFunc::TOUCH)}, // ADC2_1/TOUCH1 (reserved for programming, better to just keep it a output)
            {1, (PinFunc::Reserved | PinFunc::SpecialAtBoot), "U0TXD"}, // U0_TXD (reserved for programmer/debug)
            {2, (PinFunc::OUT | PinFunc::IN | PinFunc::LOW2BOOT | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SDMMC), "SD_DATA0"}, // ADC2_2/TOUCH2/SD_DATA0 (must be LOW during boot/is connected to onboard LED, could be a output function only pin)
            {3, (PinFunc::Reserved | PinFunc::SpecialAtBoot), "U0RXD"}, // U0_RXD (reserved for programmer/debug cannot be shared directly)
            {4, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SDMMC), "SD_DATA1"},  // ADC2_0/TOUCH0/SD_DATA1 (ADC2 cannot be used together with WiFi)
            {5, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "VSPI_CS0"},  // VSPI_CS (must be HIGH during boot better to keep it a output only)

            {6, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // U1_CTS/SPI_CLK (reserved for flash)
            {7, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // U2_RTS/SPI_MISO (reserved for flash)
            {8, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // U2_CTS/SPI_MOSI (reserved for flash)
            {9, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // U1_RXD/SPI_HD (reserved for flash)
            {10, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // U1_TXD/SPI_WP (reserved for flash)
            {11, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // U1_RTX/SPI_CS (reserved for flash)

            {12, (PinFunc::OUT | PinFunc::IN | PinFunc::LOW2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SPI | PinFunc::DED_SDMMC), "HSPI_MISO/SD_DATA2"}, // ADC2_5/TOUCH5/HSPI_MISO/SD_DATA2 (must be LOW during boot, could be a output function only pin)
            {13, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SPI | PinFunc::DED_SDMMC), "HSPI_MOSI/SD_DATA3"}, // ADC2_4/TOUCH4/HSPI_MOSI/SD_DATA3 (ADC2 cannot be used together with WiFi)
            {14, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SPI | PinFunc::DED_SDMMC), "HSPI_CLK/SD_CLK"}, // ADC2_6/TOUCH6/HSPI_CLK/SD_CLK (ADC2 cannot be used together with WiFi)
            {15, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SPI | PinFunc::DED_SDMMC), "HSPI_CS0/SD_CMD"}, // ADC2_3/TOUCH3/HSPI_CS/SD_CMD (must be HIGH during boot, could be a output function only pin)
            {16, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)}, // U2_RXD (default pin, through the matrix)
            {17, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)}, // U2_TXD (default pin, through the matrix)
            {18, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "VSPI_CLK"}, // VSPI_CLK
            {19, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "VSPI_MISO"}, // VSPI_MISO
            {21, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)}, // I2C_SDA (Arduino default pin, I2C has no IO MUX pins, always through the matrix)
            {22, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)}, // I2C_SCL (Arduino default pin)
            {23, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "VSPI_MOSI"}, // VSPI_MOSI
            {25, (PinFunc::OUT | PinFunc::IN | PinFunc::AOUT | DALHAL_GPIO_MATRIX)}, // ADC2_8/DAC1 (ADC2 cannot be used together with WiFi)
            {26, (PinFunc::OUT | PinFunc::IN | PinFunc::AOUT | DALHAL_GPIO_MATRIX)}, // ADC2_9/DAC2 (ADC2 cannot be used together with WiFi)
            {27, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH)}, // ADC2_7/TOUCH7 (ADC2 cannot be used together with WiFi)
            {32, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH)}, // ADC1_4/TOUCH9/XTAL32
            {33, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH)}, // ADC1_5/TOUCH8/XTAL32
            {34, (PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)}, // ADC1_6 (input only: UART RX, SPI MISO, RMT RX)
            {35, (PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)}, // ADC1_7 (input only)
            {36, (PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)}, // ADC1_0/SensVP (input only)
            {39, (PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},  // ADC1_3/SensVN (input only)

    #elif defined(ESP32WROVER_E_IE)
            {0, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX | PinFunc::TOUCH)}, // ADC2_1/TOUCH1 (reserved for programming, better to just keep it a output)
            {1, (PinFunc::Reserved | PinFunc::OUT | PinFunc::SpecialAtBoot), "U0TXD"}, // U0_TXD (reserved for programmer/debug)
            {2, (PinFunc::OUT | PinFunc::IN | PinFunc::LOW2BOOT | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SDMMC), "SD_DATA0"}, // ADC2_2/TOUCH2/SD_DATA0 (must be LOW during boot/is connected to onboard LED, could be a output function only pin)
            {3, (PinFunc::Reserved | PinFunc::SpecialAtBoot), "U0RXD"}, // U0_RXD (reserved for programmer/debug cannot be shared directly)
            {4, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SDMMC), "SD_DATA1"},  // ADC2_0/TOUCH0/SD_DATA1 (ADC2 cannot be used together with WiFi)
            {5, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "VSPI_CS0"},  // VSPI_CS (must be HIGH during boot better to keep it a output only)
            // GPIO 6-11 are not available on the module they are internally connected to the flash
            {6, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // U1_CTS/SPI_CLK (reserved for flash)
            {7, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // U2_RTS/SPI_MISO (reserved for flash)
            {8, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // U2_CTS/SPI_MOSI (reserved for flash)
            {9, (PinFunc::Reserved | PinFunc::SpecialAtBoot)},  // U1_RXD/SPI_HD (reserved for flash)
            {10, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // U1_TXD/SPI_WP (reserved for flash)
            {11, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // U1_RTX/SPI_CS (reserved for flash)

            {12, (PinFunc::OUT | PinFunc::IN | PinFunc::LOW2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SPI | PinFunc::DED_SDMMC), "HSPI_MISO/SD_DATA2"}, // ADC2_5/TOUCH5/HSPI_MISO/SD_DATA2 (must be LOW during boot, could be a output function only pin)
            {13, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SPI | PinFunc::DED_SDMMC), "HSPI_MOSI/SD_DATA3"}, // ADC2_4/TOUCH4/HSPI_MOSI/SD_DATA3 (ADC2 cannot be used together with WiFi)
            {14, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SPI | PinFunc::DED_SDMMC), "HSPI_CLK/SD_CLK"}, // ADC2_6/TOUCH6/HSPI_CLK/SD_CLK (ADC2 cannot be used together with WiFi)
            {15, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX | PinFunc::TOUCH | PinFunc::DED_SPI | PinFunc::DED_SDMMC), "HSPI_CS0/SD_CMD"}, // ADC2_3/TOUCH3/HSPI_CS/SD_CMD (must be HIGH during boot, could be a output function only pin)

            {18, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "VSPI_CLK"}, // VSPI_CLK
            {19, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "VSPI_MISO"}, // VSPI_MISO
            {21, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)}, // I2C_SDA (Arduino default pin, through the matrix)
            {22, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)}, // I2C_SCL (Arduino default pin)
            {23, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "VSPI_MOSI"}, // VSPI_MOSI
            {25, (PinFunc::OUT | PinFunc::IN | PinFunc::AOUT | DALHAL_GPIO_MATRIX)}, // ADC2_8/DAC1 (ADC2 cannot be used together with WiFi)
            {26, (PinFunc::OUT | PinFunc::IN | PinFunc::AOUT | DALHAL_GPIO_MATRIX)}, // ADC2_9/DAC2 (ADC2 cannot be used together with WiFi)
            {27, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH)}, // ADC2_7/TOUCH7 (ADC2 cannot be used together with WiFi)
            {32, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH)}, // ADC1_4/TOUCH9/XTAL32
            {33, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::TOUCH)}, // ADC1_5/TOUCH8/XTAL32
            {34, (PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)}, // ADC1_6 (input only)
            {35, (PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)}, // ADC1_7 (input only)
            {36, (PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)}, // ADC1_0/SensVP (input only)
            {39, (PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},  // ADC1_3/SensVN (input only)

    #elif defined(waveshare_esp32c3_zero)
            {0, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},
            {1, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},
            {2, (PinFunc::OUT | PinFunc::IN | PinFunc::LOW2BOOT | PinFunc::SpecialAtBoot | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIQ"}, // strapping pin
            {3, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},
            {4, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIHD"},
            {5, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIWP"},
            {6, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPICLK"},
            {7, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPID"},
            {8, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)},
            {9, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX)}, // strapping pin
            {10, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPICS0"}, // onboard ws2812 LED
        //#if ARDUINO_USB_CDC_ON_BOOT || ARDUINO_USB_MODE
            {18, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // USB_DP
            {19, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // USP_DM
        //#else
        //    {18, (PinFunc::OUT | PinFunc::IN)}, // USB_DP
        //    {19, (PinFunc::OUT | PinFunc::IN)}, // USP_DM
        //#endif
            {20, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::UARTFLASH | DALHAL_GPIO_MATRIX | PinFunc::DED_UART), "U0RXD"}, // flash standard UART RxD
            {21, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::UARTFLASH | DALHAL_GPIO_MATRIX | PinFunc::DED_UART), "U0TXD"}, // flash standard UART TxD
    #elif defined(seeed_xiao_esp32c3)

            {2, (PinFunc::OUT | PinFunc::IN | PinFunc::LOW2BOOT | PinFunc::SpecialAtBoot | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIQ"}, // strapping pin
            {3, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},
            {4, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | PinFunc::JTAG | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIHD"},
            {5, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | PinFunc::JTAG | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIWP"},
            {6, (PinFunc::OUT | PinFunc::IN | PinFunc::JTAG | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPICLK"},
            {7, (PinFunc::OUT | PinFunc::IN | PinFunc::JTAG | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPID"},
            {8, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)},
            {9, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX)}, // strapping pin
            {10, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPICS0"},
            {20, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::UARTFLASH | DALHAL_GPIO_MATRIX | PinFunc::DED_UART), "U0RXD"}, // flash standard UART RxD
            {21, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::UARTFLASH | DALHAL_GPIO_MATRIX | PinFunc::DED_UART), "U0TXD"}, // flash standard UART TxD
    #elif defined(esp32c3_wroom_02u)
            // the bare module (WROOM-02 / 02U, 4 MB flash): all its GPIOs are on pads, GPIO11-17 are the flash
            {0, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},
            {1, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},
            {2, (PinFunc::OUT | PinFunc::IN | PinFunc::LOW2BOOT | PinFunc::SpecialAtBoot | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIQ"}, // strapping pin (must be high at boot)
            {3, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},
            {4, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | PinFunc::JTAG | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIHD"},
            {5, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | PinFunc::JTAG | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIWP"},
            {6, (PinFunc::OUT | PinFunc::IN | PinFunc::JTAG | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPICLK"},
            {7, (PinFunc::OUT | PinFunc::IN | PinFunc::JTAG | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPID"},
            {8, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX)}, // strapping pin (must be high for the serial download)
            {9, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | DALHAL_GPIO_MATRIX)}, // strapping pin (BOOT)
            {10, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPICS0"},
            {18, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // USB_D- (USB Serial/JTAG)
            {19, (PinFunc::Reserved | PinFunc::SpecialAtBoot)}, // USB_D+ (USB Serial/JTAG)
            {20, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::UARTFLASH | DALHAL_GPIO_MATRIX | PinFunc::DED_UART), "U0RXD"}, // flash standard UART RxD
            {21, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::UARTFLASH | DALHAL_GPIO_MATRIX | PinFunc::DED_UART), "U0TXD"}, // flash standard UART TxD
    #elif defined(waveshare_esp32c6_zero)
            {0, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},

            {1, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},
            {2, (PinFunc::OUT | PinFunc::IN | PinFunc::LOW2BOOT | PinFunc::SpecialAtBoot | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIQ"}, // strapping pin
            {3, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX)},
            {4, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIHD"},
            {5, (PinFunc::OUT | PinFunc::IN | PinFunc::AIN | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI), "FSPIWP"},
            // underside pins 6-9, 12, 13
            {6, (PinFunc::OUT | PinFunc::IN | PinFunc::UNDERSIDE | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI | PinFunc::DED_I2C), "FSPICLK/LP_I2C_SDA"},
            {7, (PinFunc::OUT | PinFunc::IN | PinFunc::UNDERSIDE | DALHAL_GPIO_MATRIX | PinFunc::DED_SPI | PinFunc::DED_I2C), "FSPID/LP_I2C_SCL"},
            {8, (PinFunc::OUT | PinFunc::IN | PinFunc::UNDERSIDE | DALHAL_GPIO_MATRIX)}, // onboard ws2812 LED
            {9, (PinFunc::OUT | PinFunc::IN | PinFunc::HIGH2BOOT | PinFunc::SpecialAtBoot | PinFunc::UNDERSIDE | DALHAL_GPIO_MATRIX)}, // strapping pin
            {12, (PinFunc::Reserved | PinFunc::SpecialAtBoot | PinFunc::UNDERSIDE)}, // USB_DM
            {13, (PinFunc::Reserved | PinFunc::SpecialAtBoot | PinFunc::UNDERSIDE)}, // USP_DP

            {14, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)},
            {15, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)},
            {16, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::UARTFLASH | DALHAL_GPIO_MATRIX | PinFunc::DED_UART), "U0TXD"}, // flash standard UART TxD
            {17, (PinFunc::OUT | PinFunc::IN | PinFunc::SpecialAtBoot | PinFunc::UARTFLASH | DALHAL_GPIO_MATRIX | PinFunc::DED_UART), "U0RXD"}, // flash standard UART RxD
            {18, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)},
            {19, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)},
            {20, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)},
            {21, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)},
            {22, (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_MATRIX)},
            // underside pin
            {23, (PinFunc::OUT | PinFunc::IN | PinFunc::UNDERSIDE | DALHAL_GPIO_MATRIX)},

    #elif defined(ARDUINO_TEENSY41)
            // Teensy 4.1 (i.MX RT1062): no GPIO matrix, I2C/UART/SPI only on their fixed pins (the DED_ bits, with the
            // protocol bit), PWM (FlexPWM/QuadTimer) and analog (A0-A17) on the pins below; 3.3 V, not 5 V tolerant.
            // Pins 42-47 are the SD card socket (SDIO), 48-54 the pads for the extra memory chips: not listed.
            #define T4_IO (PinFunc::OUT | PinFunc::IN | DALHAL_GPIO_BITBANG)
            {0, (T4_IO | PinFunc::PWM | PinFunc::UART | PinFunc::DED_UART | PinFunc::SPI | PinFunc::DED_SPI), "RX1/CS1"},
            {1, (T4_IO | PinFunc::PWM | PinFunc::UART | PinFunc::DED_UART | PinFunc::SPI | PinFunc::DED_SPI), "TX1/MISO1"},
            {2, (T4_IO | PinFunc::PWM)},
            {3, (T4_IO | PinFunc::PWM)},
            {4, (T4_IO | PinFunc::PWM)},
            {5, (T4_IO | PinFunc::PWM)},
            {6, (T4_IO | PinFunc::PWM)},
            {7, (T4_IO | PinFunc::PWM | PinFunc::UART | PinFunc::DED_UART), "RX2"},
            {8, (T4_IO | PinFunc::PWM | PinFunc::UART | PinFunc::DED_UART), "TX2"},
            {9, (T4_IO | PinFunc::PWM)},
            {10, (T4_IO | PinFunc::PWM | PinFunc::SPI | PinFunc::DED_SPI), "CS"},
            {11, (T4_IO | PinFunc::PWM | PinFunc::SPI | PinFunc::DED_SPI), "MOSI"},
            {12, (T4_IO | PinFunc::PWM | PinFunc::SPI | PinFunc::DED_SPI), "MISO"},
            {13, (T4_IO | PinFunc::PWM | PinFunc::SPI | PinFunc::DED_SPI), "SCK/LED"},
            {14, (T4_IO | PinFunc::PWM | PinFunc::AIN | PinFunc::UART | PinFunc::DED_UART), "A0/TX3"},
            {15, (T4_IO | PinFunc::PWM | PinFunc::AIN | PinFunc::UART | PinFunc::DED_UART), "A1/RX3"},
            {16, (T4_IO | PinFunc::AIN | PinFunc::UART | PinFunc::DED_UART | PinFunc::I2C | PinFunc::DED_I2C), "A2/RX4/SCL1"},
            {17, (T4_IO | PinFunc::AIN | PinFunc::UART | PinFunc::DED_UART | PinFunc::I2C | PinFunc::DED_I2C), "A3/TX4/SDA1"},
            {18, (T4_IO | PinFunc::PWM | PinFunc::AIN | PinFunc::I2C | PinFunc::DED_I2C), "A4/SDA"},
            {19, (T4_IO | PinFunc::PWM | PinFunc::AIN | PinFunc::I2C | PinFunc::DED_I2C), "A5/SCL"},
            {20, (T4_IO | PinFunc::AIN | PinFunc::UART | PinFunc::DED_UART), "A6/TX5"},
            {21, (T4_IO | PinFunc::AIN | PinFunc::UART | PinFunc::DED_UART), "A7/RX5"},
            {22, (T4_IO | PinFunc::PWM | PinFunc::AIN), "A8"},
            {23, (T4_IO | PinFunc::PWM | PinFunc::AIN), "A9"},
            {24, (T4_IO | PinFunc::PWM | PinFunc::AIN | PinFunc::UART | PinFunc::DED_UART | PinFunc::I2C | PinFunc::DED_I2C), "A10/TX6/SCL2"},
            {25, (T4_IO | PinFunc::PWM | PinFunc::AIN | PinFunc::UART | PinFunc::DED_UART | PinFunc::I2C | PinFunc::DED_I2C), "A11/RX6/SDA2"},
            {26, (T4_IO | PinFunc::AIN | PinFunc::SPI | PinFunc::DED_SPI), "A12/MOSI1"},
            {27, (T4_IO | PinFunc::AIN | PinFunc::SPI | PinFunc::DED_SPI), "A13/SCK1"},
            {28, (T4_IO | PinFunc::PWM | PinFunc::UART | PinFunc::DED_UART), "RX7"},
            {29, (T4_IO | PinFunc::PWM | PinFunc::UART | PinFunc::DED_UART), "TX7"},
            {30, (T4_IO)},
            {31, (T4_IO)},
            {32, (T4_IO)},
            {33, (T4_IO | PinFunc::PWM)},
            {34, (T4_IO | PinFunc::UART | PinFunc::DED_UART), "RX8"},
            {35, (T4_IO | PinFunc::UART | PinFunc::DED_UART), "TX8"},
            {36, (T4_IO | PinFunc::PWM)},
            {37, (T4_IO | PinFunc::PWM)},
            {38, (T4_IO | PinFunc::AIN), "A14"},
            {39, (T4_IO | PinFunc::AIN | PinFunc::SPI | PinFunc::DED_SPI), "A15/MISO1(alt)"},
            {40, (T4_IO | PinFunc::AIN), "A16"},
            {41, (T4_IO | PinFunc::AIN), "A17"},
            #undef T4_IO
    #elif defined(DALHAL_PLATFORM_RP2040)
            // Raspberry Pi Pico (RP2040): every GPIO has PWM, PIO (pulse timing), I2C and SPI (one signal of one
            // bus per pin, the hw name), some UART; ADC on 26-28 (29 = VSYS/3 on the Pico); 3.3 V, not 5 V
            // tolerant. 23 (regulator mode), 24 (VBUS sense) and 25 (the LED) are on the board, not on the header.
            #define RP_IO (PinFunc::OUT | PinFunc::IN | PinFunc::PULSE)
            {0, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI0 MISO/I2C0 SDA/TX0"},
            {1, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI0 CS/I2C0 SCL/RX0"},
            {2, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI0 SCK/I2C1 SDA"},
            {3, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI0 MOSI/I2C1 SCL"},
            {4, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI0 MISO/I2C0 SDA/TX1"},
            {5, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI0 CS/I2C0 SCL/RX1"},
            {6, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI0 SCK/I2C1 SDA"},
            {7, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI0 MOSI/I2C1 SCL"},
            {8, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI1 MISO/I2C0 SDA/TX1"},
            {9, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI1 CS/I2C0 SCL/RX1"},
            {10, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI1 SCK/I2C1 SDA"},
            {11, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI1 MOSI/I2C1 SCL"},
            {12, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI1 MISO/I2C0 SDA/TX0"},
            {13, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI1 CS/I2C0 SCL/RX0"},
            {14, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI1 SCK/I2C1 SDA"},
            {15, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI1 MOSI/I2C1 SCL"},
            {16, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI0 MISO/I2C0 SDA/TX0"},
            {17, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI0 CS/I2C0 SCL/RX0"},
            {18, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI0 SCK/I2C1 SDA"},
            {19, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI0 MOSI/I2C1 SCL"},
            {20, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI0 MISO/I2C0 SDA/TX1"},
            {21, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART), "SPI0 CS/I2C0 SCL/RX1"},
            {22, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI), "SPI0 SCK/I2C1 SDA"},
            {26, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::AIN), "SPI1 SCK/I2C1 SDA/ADC0"},
            {27, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::AIN), "SPI1 MOSI/I2C1 SCL/ADC1"},
            {28, (RP_IO | PinFunc::PWM | PinFunc::I2C | PinFunc::SPI | PinFunc::UART | PinFunc::AIN), "SPI1 MISO/I2C0 SDA/TX0/ADC2"},
            {24, (PinFunc::IN), "VBUS sense"},
            {25, (PinFunc::OUT), "LED"},
            {29, (PinFunc::AIN), "ADC3/VSYS/3"},
            #undef RP_IO
    #endif
            //{255, 0x00} // terminator item
        }; // const gpio_pin available_gpio_list[] {
        constexpr size_t available_gpio_list_size = sizeof(available_gpio_list) / sizeof(available_gpio_list[0]);

        constexpr PinFuncDef PinModeStrings[] = {
            {"Reserved", (PinFunc::Reserved)},
            {"SpecialAtBoot", (PinFunc::SpecialAtBoot)},
            {"LOW2BOOT", (PinFunc::LOW2BOOT)},
            {"HIGH2BOOT", (PinFunc::HIGH2BOOT)},
            {"OUT", (PinFunc::OUT)},
            {"IN", (PinFunc::IN)},
            {"AIN", (PinFunc::AIN)},
            {"AOUT", (PinFunc::AOUT)},
            {"UNDERSIDE", (PinFunc::UNDERSIDE)},
            {"UARTFLASH", (PinFunc::UARTFLASH)},
            {"JTAG", (PinFunc::JTAG)},
            {"I2C", (PinFunc::I2C)},
            {"UART", (PinFunc::UART)},
            {"SPI", (PinFunc::SPI)},
            {"PWM", (PinFunc::PWM)},
            {"PULSE", (PinFunc::PULSE)},
            {"TOUCH", (PinFunc::TOUCH)},
            {"DED_I2C", (PinFunc::DED_I2C)},
            {"DED_UART", (PinFunc::DED_UART)},
            {"DED_SPI", (PinFunc::DED_SPI)},
            {"DED_SDMMC", (PinFunc::DED_SDMMC)},
            //{nullptr, 0} // terminator item
        };
        constexpr size_t PinModeStrings_size = sizeof(PinModeStrings) / sizeof(PinModeStrings[0]);
        
        PinReservationType reservedPins[available_gpio_list_size];
        static const char* systemPinOwner[available_gpio_list_size]; // the owner of a SYSTEM_RESERVED pin
        static std::string reserveOwner;                             // the item being validated (SetReserveOwner)
        static std::string dynamicOwner[available_gpio_list_size];   // the item of a DYNAMIC reservation
        static std::string cfgUser[available_gpio_list_size];        // the loaded cfg: the item that uses the pin

        void SetReserveOwner(const std::string& owner) { reserveOwner = owner; }
        const std::string& GetReserveOwner() { return reserveOwner; }

        void SnapshotCfgUse() {
            for (int i = 0; i < (int)available_gpio_list_size; i++) {
                cfgUser[i] = (reservedPins[i] == PinReservationType::DYNAMIC) ? (dynamicOwner[i].empty() ? std::string("cfg") : dynamicOwner[i]) : std::string();
            }
        }

        void ClearCfgUse() {
            for (int i = 0; i < (int)available_gpio_list_size; i++) cfgUser[i].clear();
        }

        void describePinFunctions(DALHAL_GPIO_MGR_PINFUNC_TYPE pinFuncMask, StringBuilderStreamer& sbs) {

            bool anyFunc = false;
            sbs.write_doublequote();
            for (int i=0; i < (int)PinModeStrings_size; ++i) {
                const PinFuncDef& pinModeDef = PinModeStrings[i];
                if (pinModeDef.Name == nullptr) continue; // failsafe

                if (pinFuncMask & pinModeDef.func) {
                    
                    if (anyFunc) { sbs.write_char('|'); }
                    sbs.write(pinModeDef.Name);
                    anyFunc = true;
                }
            }
            if (anyFunc == false) {
                sbs.write(F("None"));
            }
            sbs.write_doublequote();
        }

        const gpio_pin& GetPinInfo(uint8_t pin, int& index) {
           for (int i = 0; i < (int)available_gpio_list_size; i++) {
                const gpio_pin& pinDef = available_gpio_list[i];
                if (pinDef.pin == pin) {
                    index = i;
                    return pinDef;
                }
           }
           index = -1;
           return NA_PIN;
        }

        void ClearAllReservations() {
            for (int i=0;i<(int)available_gpio_list_size;i++) {
                if (reservedPins[i] == PinReservationType::DYNAMIC) {
                    reservedPins[i] = PinReservationType::FREE;
                    dynamicOwner[i].clear();
                }
            }
        }

        bool ReserveSystemPin(uint8_t pin, const char* owner) {
            int index = 0;
            GetPinInfo(pin, index);
            // DYNAMIC: reserved by the validation of /sys/cfg.json, the system object that uses it takes it over
            if (index == -1 || reservedPins[index] == PinReservationType::SYSTEM_RESERVED || reservedPins[index] == PinReservationType::STATIC) return false;
            reservedPins[index] = PinReservationType::SYSTEM_RESERVED;
            systemPinOwner[index] = owner;
            return true;
        }

        bool IsPinFree(uint8_t pin) {
            int index = 0;
            GetPinInfo(pin, index);
            return index != -1 && reservedPins[index] == PinReservationType::FREE;
        }

        bool IsPinReserved(uint8_t pin) {
            int index = 0;
            GetPinInfo(pin, index);
            return index != -1 && reservedPins[index] != PinReservationType::FREE;
        }

        void ReleaseSystemPin(uint8_t pin) {
            int index = 0;
            GetPinInfo(pin, index);
            if (index == -1 || reservedPins[index] != PinReservationType::SYSTEM_RESERVED) return;
            reservedPins[index] = PinReservationType::FREE;
            systemPinOwner[index] = nullptr;
        }

        CheckPinResult TryReservePin(uint8_t pin, DALHAL_GPIO_MGR_PINFUNC_TYPE pinFuncMask) {
            int index = 0;
            const gpio_pin& pinInfo = GetPinInfo(pin, index);

            if (index == -1) {
                return CheckPinResult::NotFound;
            }

            if (reservedPins[index] != PinReservationType::FREE) {
                return CheckPinResult::InUse;
            }

            if ((pinFuncMask & pinInfo.func) != pinFuncMask) {
                return CheckPinResult::ModeMismatch;
            }

            // state change happens ONLY here
            reservedPins[index] = PinReservationType::DYNAMIC;
            dynamicOwner[index] = reserveOwner;

            return CheckPinResult::Success;
        }

        CheckPinResultError GetCheckPinResultError(CheckPinResult res, uint8_t pin, DALHAL_GPIO_MGR_PINFUNC_TYPE pinFuncMask) {
            if (res == CheckPinResult::InUse) {
                int index = 0;
                GetPinInfo(pin, index);
                if (index != -1 && reservedPins[index] == PinReservationType::SYSTEM_RESERVED) {
                    std::string owner = systemPinOwner[index] ? systemPinOwner[index] : "the system";
                    return {BASE_MSG_TYPE_FUNC("CheckIfPinAvailable error - pin locked at boot by: "), owner + ", GPIO " + std::to_string(pin)};
                }
                return {BASE_MSG_TYPE_FUNC("CheckIfPinAvailable error - pin allready reserved: "), std::to_string(pin)};
            } else if (res == CheckPinResult::ModeMismatch) {
                int index = 0;
                const gpio_pin& pinInfo = GetPinInfo(pin, index); // index is passed by ref
                std::string errStr = "GPIO " + std::to_string(pin) + " needs 0x" + Convert::toHex((uint32_t)pinFuncMask) + ", has 0x" + Convert::toHex((uint32_t)pinInfo.func) + ", missing:";
                const DALHAL_GPIO_MGR_PINFUNC_TYPE missing = pinFuncMask & ~pinInfo.func;
                for (int i = 0; i < (int)PinModeStrings_size; ++i) {
                    if (missing & PinModeStrings[i].func) { errStr += ' '; errStr += PinModeStrings[i].Name; }
                }
                return {BASE_MSG_TYPE_FUNC("CheckIfPinAvailable error - pinmode mismatch: "), errStr};
            } else if (res == CheckPinResult::NotFound) {
                return {BASE_MSG_TYPE_FUNC("Pin to reserve - not found: "), std::to_string(pin)};
            }
            return {BASE_MSG_TYPE_FUNC("unknown"), ""}; // std::string from nullptr is undefined behaviour
        }

        void triStateAvailablePins() {
#if defined(ESP32)

            gpio_config_t io_conf{};
            io_conf.mode = GPIO_MODE_INPUT;
            io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
            io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
            io_conf.intr_type = GPIO_INTR_DISABLE;

            uint64_t mask = 0;

            for (int i = 0; i < (int)available_gpio_list_size; ++i) {
                const auto& g = available_gpio_list[i];

                if (reservedPins[i] == PinReservationType::SYSTEM_RESERVED) continue; // in use by the system (SD card)
                if (g.func & (
                    PinFunc::Reserved |
                    PinFunc::SpecialAtBoot |
                    PinFunc::UARTFLASH
                )) {
                    continue;
                }

                mask |= (1ULL << g.pin);
            }

            io_conf.pin_bit_mask = mask;

            esp_err_t res = gpio_config(&io_conf);
            if (res != ESP_OK) {
                printf("Failed to tri-state GPIO manager pins: %d\n", res);
            }

#elif defined(ESP8266) || defined(DALHAL_PLATFORM_TEENSY4) || defined(DALHAL_PLATFORM_RP2040)

            for (int i = 0; i < (int)available_gpio_list_size; ++i) {

                const auto& g = available_gpio_list[i];

                if (reservedPins[i] == PinReservationType::SYSTEM_RESERVED) continue; // in use by the system (SD card)
                if (g.func & (
                    PinFunc::Reserved |
                    PinFunc::SpecialAtBoot |
                    PinFunc::UARTFLASH
                )) {
                    continue;
                }

                pinMode(g.pin, INPUT);   // closest equivalent to "tri-state"
            }
#endif
        }

        void GetList(ZeroCopyString& zcMode, StringBuilderStreamer& sbs)
        {
            GPIO_manager::PrintListMode listMode = GPIO_manager::PrintListMode::Hex; // set the default here

            ZeroCopyString zcPrintMode = zcMode.SplitOffHead('/');
            if (zcPrintMode.NotEmpty()) {
                if (zcPrintMode == DALHAL_CMD_EXEC_GPIO_LIST_MODE_STRING)
                    listMode = GPIO_manager::PrintListMode::String;
                else if (zcPrintMode == DALHAL_CMD_EXEC_GPIO_LIST_MODE_BINARY)
                    listMode = GPIO_manager::PrintListMode::Binary;
                else if (zcPrintMode == DALHAL_CMD_EXEC_GPIO_LIST_MODE_HEX)
                    listMode = GPIO_manager::PrintListMode::Hex;
                //else // default set above
                //    listMode = DALHAL_CMD_EXEC_GPIO_LIST_MODE_DEFAULT; // default
            }
            sbs.write_json_object_begin();
    #if defined(ESP8266)
            sbs.write_jsonString(F("MCU"), F("ESP8266"));
    #elif defined(ESP32)
            sbs.write_jsonString(F("MCU"), F("ESP32"));
    #elif defined(DALHAL_PLATFORM_TEENSY4)
            sbs.write_jsonString(F("MCU"), F("TEENSY4"));
    #elif defined(DALHAL_PLATFORM_RP2040)
            sbs.write_jsonString(F("MCU"), F("RP2040"));
    #elif defined(_WIN32) || defined(__linux__)
            sbs.write_jsonString(F("MCU"), F("PC_SIM"));
    #else
            sbs.write_jsonString(F("MCU"), F("UNKNOWN"));
    #endif
            sbs.write_json_value_separator(); sbs.write_jsonString(F("variant"), Platform::ChipName());
            if (listMode != PrintListMode::String) {
                sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("PinModes"));
                sbs.write_json_object_begin();
                
                for (int i=0;i<(int)PinModeStrings_size;++i)
                {
                    if (i>0) { sbs.write_json_value_separator(); }
                    sbs.write_jsonMemberStart(PinModeStrings[i].Name);

                    sbs.write_doublequote();
                    DALHAL_GPIO_MGR_PINFUNC_TYPE modeMask = PinModeStrings[i].func;
                    if (listMode == PrintListMode::Binary) {
                        sbs.write_asBin(modeMask);
                    }
                    else {
                        sbs.write_asHex(modeMask);
                    }
                    sbs.write_doublequote();
                    
                }
                sbs.write_json_object_end(); 
            }
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("list")); sbs.write_json_object_begin();

           // if (available_gpio_list_lenght == -1) set_available_gpio_list_length();
            for (int i=0;i<(int)available_gpio_list_size;i++)
            {
                if (i>0) { sbs.write_json_value_separator(); }
                
                sbs.write_doublequote();
                sbs.write((int32_t)available_gpio_list[i].pin);
                sbs.write_doublequote();
                sbs.write_char(':');
                DALHAL_GPIO_MGR_PINFUNC_TYPE modeMask = available_gpio_list[i].func;
                if (listMode == PrintListMode::String) {
                    describePinFunctions(modeMask, sbs); // writes its own quotes
                } else {
                    sbs.write_doublequote();
                    if (listMode == PrintListMode::Binary) {
                        sbs.write_asBin(modeMask);
                    }
                    else { // (listMode == PrintListMode::Hex) 
                        sbs.write_asHex(modeMask);
                    }
                    sbs.write_doublequote();
                }                      
            }
            sbs.write_json_object_end();

            // "hw": { "pin": "dedicated hardware signals" } for the pins that have them (e.g. "23":"VSPI_MOSI")
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("hw")); sbs.write_json_object_begin();
            bool anyHw = false;
            for (int i = 0; i < (int)available_gpio_list_size; i++) {
                if (available_gpio_list[i].hw == nullptr) continue;
                if (anyHw) { sbs.write_json_value_separator(); }
                anyHw = true;
                sbs.write_doublequote();
                sbs.write((int32_t)available_gpio_list[i].pin);
                sbs.write_doublequote();
                sbs.write_char(':');
                sbs.write_doublequote();
                sbs.write(available_gpio_list[i].hw);
                sbs.write_doublequote();
            }
            sbs.write_json_object_end();

            // "locked": { "pin": "owner" } for the pins locked at boot (ReserveSystemPin), cfg.json can not use them
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("locked")); sbs.write_json_object_begin();
            bool anyLocked = false;
            for (int i = 0; i < (int)available_gpio_list_size; i++) {
                if (reservedPins[i] != PinReservationType::SYSTEM_RESERVED) continue;
                if (anyLocked) { sbs.write_json_value_separator(); }
                anyLocked = true;
                sbs.write_doublequote();
                sbs.write((int32_t)available_gpio_list[i].pin);
                sbs.write_doublequote();
                sbs.write_char(':');
                sbs.write_doublequote();
                sbs.write(systemPinOwner[i] ? systemPinOwner[i] : "system");
                sbs.write_doublequote();
            }
            sbs.write_json_object_end();

            // "used": { "pin": "uid path" } the pins the loaded /hal/cfg.json uses (SnapshotCfgUse)
            sbs.write_json_value_separator(); sbs.write_jsonMemberStart(F("used")); sbs.write_json_object_begin();
            bool anyUsed = false;
            for (int i = 0; i < (int)available_gpio_list_size; i++) {
                if (cfgUser[i].empty()) continue;
                if (anyUsed) { sbs.write_json_value_separator(); }
                anyUsed = true;
                sbs.write_doublequote();
                sbs.write((int32_t)available_gpio_list[i].pin);
                sbs.write_doublequote();
                sbs.write_char(':');
                sbs.write_doublequote();
                sbs.write(cfgUser[i].c_str()); // uids: [a-zA-Z0-9_] and ':' only, nothing to escape
                sbs.write_doublequote();
            }
            sbs.write_json_object_end();

            sbs.write_json_object_end(); // end of whole json object
        }
    }
}
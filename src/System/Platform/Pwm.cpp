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

#include "Pwm.h"

#if defined(DALHAL_BACKEND_ARDUINO)
#include <Arduino.h>
#endif
#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ARDUINO)
#include <esp_arduino_version.h>
#elif defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)
#include <driver/ledc.h>
#elif defined(DALHAL_BACKEND_PICOSDK)
#include <hardware/pwm.h>
#include <hardware/gpio.h>
#include <hardware/clocks.h>
#elif defined(DALHAL_PLATFORM_PC)
#include <cstdio>
#endif

namespace Platform {
namespace Pwm {

#if defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ARDUINO) && (ESP_ARDUINO_VERSION_MAJOR >= 3)

    bool Attach(const Output& out, uint32_t freqHz, uint8_t resolutionBits) {
        return ledcAttachChannel(out.pin, freqHz, resolutionBits, out.channel);
    }

    void Write(const Output& out, uint32_t duty) {
        ledcWrite(out.pin, duty);
    }

    void Detach(const Output& out) {
        ledcDetach(out.pin);
    }

#elif defined(DALHAL_PLATFORM_ESP32) && defined(DALHAL_BACKEND_ESPIDF)

    // LEDC low speed mode exists on every ESP32 chip, channels share timers in pairs as on arduino-esp32
    static ledc_channel_t ToChannel(uint8_t channel) { return (ledc_channel_t)(channel % LEDC_CHANNEL_MAX); }
    static ledc_timer_t ToTimer(uint8_t channel) { return (ledc_timer_t)((ToChannel(channel) / 2) % LEDC_TIMER_MAX); }

    bool Attach(const Output& out, uint32_t freqHz, uint8_t resolutionBits) {
        ledc_timer_config_t timerCfg = {};
        timerCfg.speed_mode = LEDC_LOW_SPEED_MODE;
        timerCfg.duty_resolution = (ledc_timer_bit_t)resolutionBits;
        timerCfg.timer_num = ToTimer(out.channel);
        timerCfg.freq_hz = freqHz;
        timerCfg.clk_cfg = LEDC_AUTO_CLK;
        if (ledc_timer_config(&timerCfg) != ESP_OK) {
            return false;
        }
        ledc_channel_config_t chCfg = {};
        chCfg.gpio_num = out.pin;
        chCfg.speed_mode = LEDC_LOW_SPEED_MODE;
        chCfg.channel = ToChannel(out.channel);
        chCfg.intr_type = LEDC_INTR_DISABLE;
        chCfg.timer_sel = ToTimer(out.channel);
        chCfg.duty = 0;
        chCfg.hpoint = 0;
        return ledc_channel_config(&chCfg) == ESP_OK;
    }

    void Write(const Output& out, uint32_t duty) {
        ledc_set_duty(LEDC_LOW_SPEED_MODE, ToChannel(out.channel), duty);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, ToChannel(out.channel));
    }

    void Detach(const Output& out) {
        ledc_stop(LEDC_LOW_SPEED_MODE, ToChannel(out.channel), 0);
        gpio_reset_pin((gpio_num_t)out.pin);
    }

#elif defined(DALHAL_PLATFORM_ESP32)

    bool Attach(const Output& out, uint32_t freqHz, uint8_t resolutionBits) {
        if (ledcSetup(out.channel, freqHz, resolutionBits) == 0) {
            return false;
        }
        ledcAttachPin(out.pin, out.channel);
        return true;
    }

    void Write(const Output& out, uint32_t duty) {
        ledcWrite(out.channel, duty);
    }

    void Detach(const Output& out) {
        ledcDetachPin(out.pin);
    }

#elif defined(DALHAL_PLATFORM_ESP8266)

    bool Attach(const Output& out, uint32_t freqHz, uint8_t resolutionBits) {
        pinMode(out.pin, OUTPUT);
        analogWriteFreq(freqHz);
        analogWriteResolution(resolutionBits);
        return true;
    }

    void Write(const Output& out, uint32_t duty) {
        analogWrite(out.pin, duty);
    }

    void Detach(const Output& out) {
        pinMode(out.pin, INPUT);
    }

#elif defined(DALHAL_PLATFORM_TEENSY4)

    // frequency is per timer (pins sharing a FlexPWM/QuadTimer module share it),
    // resolution is global in the core so it is stored per pin and set before every write
    static uint8_t pinBits[CORE_NUM_DIGITAL] = {};

    bool Attach(const Output& out, uint32_t freqHz, uint8_t resolutionBits) {
        if (out.pin >= CORE_NUM_DIGITAL || digitalPinHasPWM(out.pin) == false) {
            return false;
        }
        pinBits[out.pin] = resolutionBits;
        analogWriteFrequency(out.pin, (float)freqHz);
        return true;
    }

    void Write(const Output& out, uint32_t duty) {
        if (out.pin >= CORE_NUM_DIGITAL || pinBits[out.pin] == 0) return;
        analogWriteResolution(pinBits[out.pin]);
        analogWrite(out.pin, (int)duty);
    }

    void Detach(const Output& out) {
        if (out.pin >= CORE_NUM_DIGITAL) return;
        pinBits[out.pin] = 0;
        pinMode(out.pin, INPUT);
    }

#elif defined(DALHAL_BACKEND_PICOSDK)

    // RP2040: every pin 0..29 has a PWM output, two pins (A/B) share one slice and so its frequency and
    // resolution (wrap); the counter runs at sys clock / divider (8.4 fractional divider, max 255.94)
    bool Attach(const Output& out, uint32_t freqHz, uint8_t resolutionBits) {
        if (out.pin > 29 || freqHz == 0 || resolutionBits == 0 || resolutionBits > 16) return false;
        const uint slice = pwm_gpio_to_slice_num(out.pin);
        const uint32_t wrap = (1u << resolutionBits) - 1;
        float div = (float)clock_get_hz(clk_sys) / ((float)freqHz * (float)(wrap + 1));
        if (div < 1.0f) div = 1.0f;          // the frequency is then lower than asked for: the max at this resolution
        if (div > 255.9375f) div = 255.9375f; // the frequency is then higher than asked for: the min at this resolution
        pwm_config cfg = pwm_get_default_config();
        pwm_config_set_clkdiv(&cfg, div);
        pwm_config_set_wrap(&cfg, (uint16_t)wrap);
        pwm_init(slice, &cfg, true);
        pwm_set_gpio_level(out.pin, 0);
        gpio_set_function(out.pin, GPIO_FUNC_PWM);
        return true;
    }

    void Write(const Output& out, uint32_t duty) {
        if (out.pin > 29) return;
        pwm_set_gpio_level(out.pin, (uint16_t)(duty > 0xFFFF ? 0xFFFF : duty));
    }

    void Detach(const Output& out) {
        if (out.pin > 29) return;
        pwm_set_gpio_level(out.pin, 0);
        gpio_init(out.pin); // SIO input (the slice keeps running for the other pin of it)
    }

#elif defined(DALHAL_PLATFORM_PC)

    bool Attach(const Output& out, uint32_t freqHz, uint8_t resolutionBits) {

        printf("\r\n Pwm::Attach pin:%u ch:%u freq:%u bits:%u\r\n", out.pin, out.channel, (unsigned)freqHz, resolutionBits);
        return true;
    }

    void Write(const Output& out, uint32_t duty) {
        printf("\r\n Pwm::Write pin:%u duty:%u\r\n", out.pin, (unsigned)duty);
    }

    void Detach(const Output& out) {
        (void)out;
    }

#endif

}
}

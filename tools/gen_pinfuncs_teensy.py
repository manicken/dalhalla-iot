"""Teensy 4.0 / 4.1 pin function tables for www/pinfuncs.js, generated from the Teensyduino sources: the pads from
cores/teensy4/core_pins.h, the PWM units from cores/teensy4/pwm.c; the ADC channels (analog.c pin_to_channel) and the
peripheral pins (HardwareSerial1-8.cpp, SPI.cpp, WireIMXRT.cpp, FlexCAN_T4.tpp, the Audio library) are the tables
below, read from those sources (Teensyduino 1.162) - check them when a new Teensyduino moves a pin.

Used by tools/gen_pinfuncs.py (it writes the whole pinfuncs.js). Alone it prints the two tables:
usage: python tools/gen_pinfuncs_teensy.py [<framework-arduinoteensy>]"""
import os, re, sys

DEFAULT_FRAMEWORK = os.path.expanduser('~/.platformio/packages/framework-arduinoteensy')


def tables(framework=DEFAULT_FRAMEWORK):
    """the lines of the teensy40 + teensy41 entries of PIN_FUNCS (with their comment)"""
    core = open(os.path.join(framework, 'cores/teensy4/core_pins.h'), encoding='utf-8', errors='replace').read()
    pwm = open(os.path.join(framework, 'cores/teensy4/pwm.c'), encoding='utf-8', errors='replace').read()

    def section(text, start, end):
        a = text.index(start); b = text.index(end, a + len(start))
        return text[a:b]

    def pads(sec):
        return {int(m.group(1)): m.group(2) for m in re.finditer(r'#define CORE_PIN(\d+)_CONFIG\s+IOMUXC_SW_MUX_CTL_PAD_GPIO_(\S+)', sec)}

    PADS = {
        40: pads(section(core, '#if defined(__IMXRT1062__) && defined(ARDUINO_TEENSY40)', '#elif defined(__IMXRT1062__) && defined(ARDUINO_TEENSY41)')),
        41: pads(section(core, '#elif defined(__IMXRT1062__) && defined(ARDUINO_TEENSY41)', '#elif defined(__IMXRT1062__) && defined(ARDUINO_TEENSY_MICROMOD)')),
    }

    def pwm_names(sec):
        out = {}
        for m in re.finditer(r'//\s*(FlexPWM(\d)_(\d)_([XAB])|QuadTimer(\d)_(\d))\s+(\d+)\s*//', sec):
            pin = int(m.group(7))
            out[pin] = (f'PWM{m.group(2)}_{m.group(3)}{m.group(4)}' if m.group(2) else f'QT{m.group(5)}_{m.group(6)}')
        return out

    tbl = section(pwm, 'const struct pwm_pin_info_struct pwm_pin_info[] = {', '};')
    common = pwm_names(tbl[:tbl.index('#ifdef ARDUINO_TEENSY40')])
    PWM = {
        40: {**common, **pwm_names(section(tbl, '#ifdef ARDUINO_TEENSY40', '#endif'))},
        41: {**common, **pwm_names(section(tbl, '#ifdef ARDUINO_TEENSY41', '#endif'))},
    }

    # analog.c pin_to_channel: A0..A13 on 14..27 (both boards), A14..A17 on 38..41 (4.1 only); 128+ = only on ADC2
    ADC = {14: (0, 7), 15: (1, 8), 16: (2, 12), 17: (3, 11), 18: (4, 6), 19: (5, 5), 20: (6, 15), 21: (7, 0),
           22: (8, 13), 23: (9, 14), 24: (10, 1), 25: (11, 2), 26: (12, 128 + 3), 27: (13, 128 + 4)}
    ADC41 = {38: (14, 128 + 1), 39: (15, 128 + 2), 40: (16, 9), 41: (17, 10)}

    # HardwareSerial1-8.cpp (rx/tx pins, alt pins), SPI.cpp (MISO, MOSI, SCK, CS), WireIMXRT.cpp, FlexCAN_T4.tpp,
    # Audio library (output_i2s*.cpp, input_i2s*.cpp, output_spdif3, input_spdif3, output_mqs comments)
    COMMON = {
        0: ['RX1', 'CS1', 'CRX2'], 1: ['TX1', 'MISO1', 'CTX2'],
        2: ['OUT2'], 3: ['LRCLK2'], 4: ['BCLK2'], 5: ['IN2'], 6: ['OUT1D'],
        7: ['RX2', 'OUT1A'], 8: ['TX2', 'IN1'], 9: ['OUT1C'],
        10: ['CS', 'MQSR'], 11: ['MOSI', 'CTX1'], 12: ['MISO', 'MQSL'], 13: ['SCK', 'CRX1'],
        14: ['TX3', 'SPDIF_OUT'], 15: ['RX3', 'SPDIF_IN'], 16: ['RX4', 'SCL1'], 17: ['TX4', 'SDA1'],
        18: ['SDA'], 19: ['SCL'], 20: ['TX5', 'LRCLK1'], 21: ['RX5', 'BCLK1'], 22: ['CTX1'], 23: ['CRX1', 'MCLK1'],
        24: ['TX6', 'SCL2'], 25: ['RX6', 'SDA2'], 26: ['MOSI1'], 27: ['SCK1'],
        28: ['RX7'], 29: ['TX7'], 30: ['CRX3'], 31: ['CTX3'], 32: ['OUT1B'], 33: ['MCLK2'],
    }
    EXTRA = {
        # 4.0: 34-39 are the SD pads on the underside (SPI2, SDIO, Serial5 alt, Wire1 alt)
        40: {34: ['MISO2', 'SD_DAT1'], 35: ['MOSI2', 'SD_DAT0', 'CTS5'], 36: ['CS2', 'SD_CLK', 'SDA1(alt)'],
             37: ['SCK2', 'SD_CMD', 'SCL1(alt)'], 38: ['RX5(alt)', 'SD_DAT3'], 39: ['TX5(alt)', 'SD_DAT2']},
        41: {34: ['RX8'], 35: ['TX8'], 36: ['CS'], 37: ['CS'], 38: ['CS1'], 39: ['MISO1(alt)'], 40: [], 41: [],
             # 42-47: the SD card socket (SDIO), also SPI2
             42: ['MISO2', 'SD_DAT1'], 43: ['MOSI2', 'SD_DAT0', 'CTS5'], 44: ['CS2', 'SD_CLK', 'SDA1(alt)'],
             45: ['SCK2', 'SD_CMD', 'SCL1(alt)'], 46: ['RX5(alt)', 'SD_DAT3'], 47: ['TX5(alt)', 'SD_DAT2'],
             # 48-54: the pads for the extra memory chips (PSRAM / flash) on the underside
             48: ['RX8(alt)', 'MEM'], 49: ['SCK2(alt)', 'MEM'], 50: ['MOSI2(alt)', 'CTS8', 'MEM'], 51: ['MEM'],
             52: ['RX1(alt)', 'MEM'], 53: ['TX1(alt)', 'MEM'], 54: ['MISO2(alt)', 'MEM']},
    }

    def table(board):
        pins = range(40) if board == 40 else range(55)
        rows = []
        for p in pins:
            f = []
            if p in PADS[board]: f.append(PADS[board][p])
            adc = ADC.get(p) or (ADC41.get(p) if board == 41 else None)
            if adc:
                a, ch = adc
                f.append(f'A{a}')
                f.append(f'ADC2_IN{ch - 128}' if ch >= 128 else f'ADC1_IN{ch}')
            f += COMMON.get(p, []) + EXTRA[board].get(p, [])
            if p in PWM[board]: f.append(PWM[board][p])
            rows.append(f"    {p}: [{', '.join(repr(x) for x in [f'PIN{p}'] + f)}],")
        return '\n'.join(rows)


    out = [
        "  // Teensy 4.0 / 4.1 (i.MX RT1062), the Arduino pin numbers: PINn, the i.MX pad, A<n> + ADC channel, the",
        "  // Teensyduino peripheral pins (Serial/SPI/Wire/CAN/audio, (alt) = the alternative pin), then the PWM unit.",
        "  // GENERATED by tools/gen_pinfuncs_teensy.py from the Teensyduino sources (core_pins.h, pwm.c, analog.c,",
        "  // HardwareSerial*.cpp, SPI, Wire, FlexCAN_T4, Audio).",
    ]
    for b in (40, 41):
        out.append(f'  teensy{b}: {{')
        out += table(b).split('\n')
        out.append('  },')
    return out


if __name__ == '__main__':
    print('\n'.join(tables(sys.argv[1] if len(sys.argv) > 1 else DEFAULT_FRAMEWORK)))

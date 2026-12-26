"""Generates www/pinfuncs.js from the ESP-IDF soc headers (io_mux_reg.h + adc/dac/touch/rtc_io channel headers)
plus a few analog functions the headers do not list (from the Espressif datasheets).

usage: python tools/gen_pinfuncs.py <framework-espidf>/components/soc src/DALHAL/API/WebSocket/FrontendFiles/www/pinfuncs.js <idf version>
New chip: add its name to the loop at the end (+ EXTRA for its analog pins) and the key to pinFunctions() matches
the chip name of hal/meta/gpio "variant" ("ESP32-S3" -> esp32s3).
The Teensy 4.0 / 4.1 tables come from tools/gen_pinfuncs_teensy.py (the Teensyduino sources in the PlatformIO
packages, or the path in the environment variable TEENSY_FRAMEWORK)."""
import os, re, sys, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_pinfuncs_teensy

SOC = sys.argv[1]
OUT = sys.argv[2]
IDF_VER = sys.argv[3]

# analog / special functions not in io_mux_reg.h (datasheets: ESP32 v5.3 tab 2-1, ESP32-C3 tab 2-4/2-6, ESP32-C6 tab 2-4/2-7/2-9)
EXTRA = {
    'esp32': {32: ['XTAL_32K_P'], 33: ['XTAL_32K_N'], 36: ['SENSOR_VP'], 37: ['SENSOR_CAPP'], 38: ['SENSOR_CAPN'], 39: ['SENSOR_VN']},
    'esp32c3': {18: ['USB_D-'], 19: ['USB_D+']},
    'esp32c6': {12: ['USB_D-'], 13: ['USB_D+'],
                0: ['LP_UART_DTRN'], 1: ['LP_UART_DSRN'], 2: ['LP_UART_RTSN'], 3: ['LP_UART_CTSN'],
                4: ['LP_UART_RXD'], 5: ['LP_UART_TXD'], 6: ['LP_I2C_SDA'], 7: ['LP_I2C_SCL']},
}

def read(p):
    try:
        with open(p, encoding='utf-8', errors='replace') as f:
            return f.read()
    except FileNotFoundError:
        return ''

def chip(name):
    inc = os.path.join(SOC, name, 'include', 'soc')
    mux = read(os.path.join(SOC, name, 'register', 'soc', 'io_mux_reg.h'))
    pads = collections.OrderedDict()  # pad -> {func index: name}
    for pad_fn, idx in re.findall(r'#define\s+FUNC_(\w+)\s+(\d+)', mux):
        pads.setdefault(pad_fn, int(idx))
    # split FUNC_<PAD>_<FUNC>: the pad is found via the GPIOn function of the same prefix
    bypad = collections.defaultdict(dict)
    names = list(pads.keys())
    gpio_of = {}
    for n in names:
        m = re.match(r'(\w+?)_GPIO(\d+)$', n)
        if m:
            gpio_of[m.group(1)] = int(m.group(2))
    for n, idx in pads.items():
        pad = max((p for p in gpio_of if n.startswith(p + '_')), key=len, default=None)
        if pad is None:
            continue
        fn = n[len(pad) + 1:]
        bypad[pad][idx] = fn
    res = {}
    for pad, g in gpio_of.items():
        funcs = []
        for idx in sorted(bypad[pad]):
            fn = bypad[pad][idx]
            if re.fullmatch(r'GPIO\d+(_0)?', fn):
                continue
            funcs.append(fn)
        if pad != f'GPIO{g}' and pad not in funcs:
            funcs.insert(0, pad)
        res[g] = {'mux': funcs, 'ana': []}
    def add(g, f):
        res.setdefault(g, {'mux': [], 'ana': []})['ana'].append(f)
    adc = read(os.path.join(inc, 'adc_channel.h'))
    for u, ch, g in re.findall(r'#define\s+ADC(\d)_CHANNEL_(\d+)_GPIO_NUM\s+(\d+)', adc):
        add(int(g), f'ADC{u}_CH{ch}')
    dac = read(os.path.join(inc, 'dac_channel.h'))
    for ch, g in re.findall(r'#define\s+DAC_CHAN(\d)_GPIO_NUM\s+(\d+)', dac):
        add(int(g), f'DAC_{int(ch) + 1}')
    touch = read(os.path.join(inc, 'touch_sensor_channel.h'))
    for ch, g in re.findall(r'#define\s+TOUCH_PAD_NUM(\d+)_GPIO_NUM\s+(\d+)', touch):
        add(int(g), f'TOUCH{ch}')
    rtc = read(os.path.join(inc, 'rtc_io_channel.h'))
    rtcname = 'LP_GPIO' if name == 'esp32c6' else 'RTC_GPIO'
    for g, ch in re.findall(r'#define\s+RTCIO_GPIO(\d+)_CHANNEL\s+(\d+)', rtc):
        add(int(g), f'{rtcname}{ch}')
    for g, fs in EXTRA.get(name, {}).items():
        for f in fs:
            if f not in res.get(g, {'mux': []})['mux']:
                add(g, f)
    return {g: [f'GPIO{g}'] + v['ana'] + v['mux'] for g, v in sorted(res.items())}

out = []
out.append('/**')
out.append(' * pinfuncs.js — every function of every GPIO per chip, for the "all functions" checkbox of the GPIO windows.')
out.append(' * GENERATED from the ESP-IDF ' + IDF_VER + ' soc headers (io_mux_reg.h: the IO MUX functions in function order,')
out.append(' * adc/dac/touch_sensor/rtc_io_channel.h: the analog and RTC/LP functions) plus the analog pins the headers do not list')
out.append(' * (XTAL_32K, SENSOR_*, USB_D-/D+, the C6 LP IO MUX), checked against the Espressif chip datasheets')
out.append(' * (ESP32 v5.3 tab 2-1/A.4, ESP32-C3 tab 2-4/2-6, ESP32-C6 tab 2-4/2-7/2-9).')
out.append(' * Order per pin: GPIOn, analog/RTC, then the IO MUX functions (F0, F1, ...). Any signal can additionally be routed')
out.append(' * through the GPIO matrix (not listed: it would be every peripheral on every pin).')
out.append(' * The Teensy 4.0 / 4.1 tables (keys teensy40 / teensy41 = gpio.variant) have their own note below.')
out.append(' */')
out.append('const PIN_FUNCS = {')
for name in ('esp32', 'esp32c3', 'esp32c6'):
    t = chip(name)
    out.append(f'  {name}: {{')
    for g, fs in t.items():
        out.append(f'    {g}: [' + ', '.join(f"'{f}'" for f in fs) + '],')
    out.append('  },')
out += gen_pinfuncs_teensy.tables(os.environ.get('TEENSY_FRAMEWORK', gen_pinfuncs_teensy.DEFAULT_FRAMEWORK))
out.append('};')
out.append('')
out.append('/** the functions of a pin, matched on the chip of the device (gpio.variant: "ESP32", "ESP32-C3", ...) */')
out.append('function pinFunctions(variant, gpio) {')
out.append("  const key = String(variant || 'esp32').toLowerCase().replace(/[^a-z0-9]/g, '');")
out.append("  const t = PIN_FUNCS[key === 'pc' ? 'esp32' : key] || {}; // pc_sim: the esp32dev pin table; no table (ESP8266, S3 ...): nothing rather than wrong data")
out.append('  return t[gpio] || [];')
out.append('}')
out.append('')
with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
    f.write('\n'.join(out))
print('ok')

"""
PlatformIO extra script for the Teensy environments.
- ports/teensy (LittleFS the way DALHAL uses it, on the LittleFS library of Teensyduino; Ticker polled from the
  loop; HTTPClient, ESPAsyncWebServer (polled) and ArduinoOTA (HEX over HTTP) on QNEthernet) lives outside src/, build_src_filter only works inside src_dir: added here as an extra source folder.
- The include dirs of ports/teensy must come before the library dirs, as ports/teensy/LittleFS/LittleFS.h has the
  same name as the library header (and takes it with #include_next). CPPPATH (build_flags -I) comes after the
  library dirs the dependency finder adds, so they go into CCFLAGS, which come before every CPPPATH -I on the
  command line, for src/ and the libraries alike.
"""
import os

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

project_dir = env.subst("$PROJECT_DIR")
ports = os.path.join(project_dir, "ports", "teensy")

for sub in ("LittleFS", "Ticker", "HTTPClient", "ESPAsyncWebServer", "ArduinoOTA"):
    env.Append(CCFLAGS=["-I" + os.path.join(ports, sub)])

# QNEthernetDriver: qnethernet_external_driver.h, found by QNEthernet itself (both drivers, chosen while running).
# CPPPATH, not CCFLAGS: no name clash there, and SCons only follows the #includes (rebuilds QNEthernet + lwIP when
# that header changes, it sets lwIP options) through CPPPATH dirs
env.Append(CPPPATH=[os.path.join(ports, "QNEthernetDriver")])

# the recovery updater (targets/teensy-recovery/README.md): the flash layout + the HEX flash writer are shared
recovery_dir = os.path.join(project_dir, "targets", "teensy-recovery")
recovery_shared = os.path.join(recovery_dir, "shared")
env.Append(CCFLAGS=["-I" + recovery_shared])
import sys  # noqa: E402
sys.dont_write_bytecode = True  # no __pycache__ in the repo
sys.path.insert(0, os.path.join(recovery_dir, "tools"))
import teensy_layout  # noqa: E402
layout = teensy_layout.layout(env.subst("$BOARD"))

# for the #include_next of ports/teensy/LittleFS/LittleFS.h in the ports sources (src/ gets it from the finder)
framework_dir = env.PioPlatform().get_package_dir("framework-arduinoteensy")
env.Append(CPPPATH=[os.path.join(framework_dir, "libraries", "LittleFS", "src"),
                    os.path.join(framework_dir, "libraries", "SPI"),    # LittleFS.h includes SPI.h
                    os.path.join(project_dir, "src"),                    # HTTPClient: System/Network/Network.h
                    os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"), "QNEthernet", "src")])

env.BuildSources(os.path.join("$BUILD_DIR", "ports_teensy"), ports)
env.BuildSources(os.path.join("$BUILD_DIR", "teensy_recovery_shared"), recovery_shared)

# ---- upload over the network ----
# upload_port an IP or host name (platformio.ini or --upload-port): POST firmware.hex to /update of the running
# DALHAL (ports/teensy/ArduinoOTA) with tools/teensy_http_upload.py; otherwise the normal USB upload.
import re  # noqa: E402

upload_port = env.subst("$UPLOAD_PORT").strip()
if upload_port and re.match(r"^(https?://)?[A-Za-z0-9.-]+\.[A-Za-z0-9-]+(:\d+)?/?$", upload_port) \
        and not upload_port.upper().startswith("COM"):
    env.Replace(
        UPLOAD_PROTOCOL="custom",
        UPLOADCMD='"$PYTHONEXE" "%s" "%s" $SOURCE' % (os.path.join(project_dir, "tools", "teensy_http_upload.py"),
                                                      upload_port),
    )
    print("pio_teensy.py: upload over the network to %s (/update)" % upload_port)

# ---- the linker script: DALHAL (src/) runs from flash ----
# Teensyduino puts all code in ITCM and all constant data in DTCM (both RAM1, 512 KB shared in 32 KB blocks): with
# all of DALHAL that is more than RAM1. The board script is copied with src/ code and constants moved to flash
# (executed in place through the 32 KB cache, as FLASHMEM/PROGMEM would do); the core, the libraries and ports/teensy
# stay in RAM1 (interrupts, the network, the flash routines of OTA). Hot code in src/ can still be put in RAM with
# FASTRUN. The object files of src/ are matched by their path (<build>/src/...). The SD card libraries (SD, SdFat:
# ~55 KB, nothing timing critical, SDIO works with its FIFO) go to flash too, matched by their archive.
if not env.GetOption("clean"):
    board = env.BoardConfig()
    ld_name = board.get("build.arduino.ldscript", "")
    ld_src = ld_name if os.path.isabs(ld_name) else os.path.join(framework_dir, "cores", "teensy4", ld_name)
    with open(ld_src, "r") as f:
        ld = f.read()
    anchor = "\t\t*(.progmem*)\n"
    if anchor not in ld:
        print("pio_teensy.py: *(.progmem*) not found in %s, DALHAL code stays in RAM1" % ld_src)
    else:
        ld = ld.replace(anchor, anchor + "\t\t*?src?*.o(.text* .rodata*)\n"
                        "\t\t*libSdFat.a:*(.text* .rodata*)\n\t\t*libSD.a:*(.text* .rodata*)\n", 1)
        # DALHAL is linked for the app area of the recovery layout (the boot selector + the updater are below it)
        flash_line = "FLASH (rx): ORIGIN = 0x60000000, LENGTH = 7936K"
        if flash_line not in ld:
            raise RuntimeError("pio_teensy.py: '%s' not found in %s" % (flash_line, ld_src))
        ld = ld.replace(flash_line, "FLASH (rx): ORIGIN = 0x%08X, LENGTH = 0x%X" % (
            0x60000000 + layout["TB_APP_OFF"], layout["TB_APP_END"] - layout["TB_APP_OFF"]))
        build_dir = env.subst("$BUILD_DIR")
        os.makedirs(build_dir, exist_ok=True)
        ld_out = os.path.join(build_dir, "dalhal_" + os.path.basename(ld_name))
        with open(ld_out, "w") as f:
            f.write(ld)
        board.update("build.ldscript", ld_out)   # so the framework script keeps it
        env.Replace(LDSCRIPT_PATH=ld_out)
        # the map: what ends up where (ITCM / flash), e.g. for deciding what has to run from RAM
        env.Append(LINKFLAGS=["-Wl,-Map=" + os.path.join(build_dir, "firmware.map")])

# ---- QNEthernet: TCP flow control (receive window opened when the data is read) ----
# QNEthernet copies received TCP data into a per connection buffer of one window and opens the window again at once
# (altcp_recved in its recv callback), before the program has read anything. A sender then sends more than fits,
# a full buffer refuses a segment and lwIP drops the following ones until it is taken: the sender retransmits
# (a firmware upload of 2 MB: 19 % of the segments dropped, ~20 s). The patch moves altcp_recved to
# EthernetClient::read(), so the window is what is really free and the sender slows down instead.
# Applied to the installed library (idempotent, marked "DALHAL patch"); also from a build middleware, so a fresh
# install of the library is patched before it is compiled. A changed library version only gives a warning.
QN_MARK = "DALHAL patch"
QN_PATCHES = {
    os.path.join("qnethernet", "internal", "ConnectionManager.cpp"): [(
        "  }\n\n  altcp_recved(tpcb, p->tot_len);\n  (void)pbuf_free(p);\n\n  return ERR_OK;\n}\n",
        "  }\n\n  // " + QN_MARK + ": the window is opened when the data is read (EthernetClient::read)\n"
        "  if (state == nullptr) {\n    altcp_recved(tpcb, p->tot_len);\n  }\n  (void)pbuf_free(p);\n\n  return ERR_OK;\n}\n",
    )],
    os.path.join("qnethernet", "QNEthernetClient.cpp"): [(
        "  return (*state)->buf[(*state)->bufPos++];\n}\n",
        "  const int c = (*state)->buf[(*state)->bufPos++];\n"
        "  altcp_recved((*state)->pcb, 1);  // " + QN_MARK + ": open the window for what was read\n"
        "  return c;\n}\n",
    ), (
        "  (*state)->bufPos += actualSize;\n  return actualSize;\n}\n",
        "  (*state)->bufPos += actualSize;\n"
        "  altcp_recved((*state)->pcb, static_cast<u16_t>(actualSize));  // " + QN_MARK + ": open the window for what was read\n"
        "  return actualSize;\n}\n",
    )],
}

# ---- QNEthernet W5500 driver: INT like ESP-IDF, bounded waits ----
# DALHAL compiles this driver itself (ports/teensy/QNEthernetDriver/qn_driver_w5500.cpp). As shipped:
# - its INT mode does SPI in the ISR, so spi.usingInterrupt() masks IRQ_GPIO6789 (every pin interrupt) during each
#   SPI transaction, and a send waits for the "send ok" ISR inside such a transaction: back to back frames hang.
#   It also never sets SIMR (the INT pin would never go low), and the "received" flag of the ISR is never read.
# - the waits for the chip (send done, TX space, socket command) have no limit: a loose wire hangs the firmware.
# Patched as the ESP-IDF W5500 driver works: the INT pin is set while running (dalhal_w5500_irq_pin, -1 polled), the
# ISR only sets "the chip has something" (no SPI, no masking), INT signals only RECV and proc_input reads the chip
# only then (or while frames are buffered, or every 100 ms for a missed edge); the send is always polled; every wait
# is bounded (20 ms, then the frame is dropped and "W5500: ERROR: no answer" is logged once).
QN_W5500_HELPERS = r"""// DALHAL patch: bounded waits (a chip that stopped answering: loose wire, no power), logged once until it answers
static constexpr uint32_t kDalhalTimeoutUs = 20000;
static bool s_dalhalTimedOut = false;
static void dalhal_w5500_timeout(const char* const what) {
  LINK_STATS_INC(link.err);
  if (!s_dalhalTimedOut) {
    printf("W5500: ERROR: no answer (%s timeout)\r\n", what);
  }
  s_dalhalTimedOut = true;
}

"""
QN_PATCHES[os.path.join("qnethernet", "drivers", "driver_w5500_config.h")] = [(
    "static constexpr int kInterruptPin = digitalPinToInterrupt(-1);\n",
    "// " + QN_MARK + ": the INT pin is set while running (DalhalQnDriver::SetW5500Irq, before Ethernet.begin), -1: polled\n"
    "extern int dalhal_w5500_irq_pin;\n"
    "#define kInterruptPin dalhal_w5500_irq_pin\n",
)]
QN_PATCHES[os.path.join("qnethernet", "drivers", "driver_w5500.cpp")] = [(
    # the ISR: no SPI
    r"""static void recv_isr() {
  // Read and clear the interrupts
  const uint8_t ir = []() {
    SPITransaction spiTransaction;
    const uint8_t ir = *kSn_IR;
    kSn_IR = ir;
    return ir;
  }();

  if ((ir & socketinterrupts::kRecv) != 0) {
    s_rxNotAvail.clear();
  }
  if ((ir & socketinterrupts::kSendOk) != 0) {
    s_sendNotDone.clear();
  }
}
""",
    QN_W5500_HELPERS + r"""static void recv_isr() {
  // DALHAL patch: no SPI in the ISR, only "the chip has something" (proc_input reads it)
  s_rxNotAvail.clear();
}
""",
), (
    r"""  kSn_CR = v;
  while (*kSn_CR != 0) {
    // Wait for Sn_CR to be zero
  }
""",
    r"""  kSn_CR = v;
  const uint32_t t0 = micros();  // DALHAL patch: bounded
  while (*kSn_CR != 0) {
    if (micros() - t0 > kDalhalTimeoutUs) {
      dalhal_w5500_timeout("command");
      return;
    }
  }
""",
), (
    r"""  IF_CONSTEXPR (kInterruptPin < 0) {
    kSn_IMR = uint8_t{0};
  } else {
    kSn_IMR = static_cast<uint8_t>(socketinterrupts::kSendOk |
                                   socketinterrupts::kRecv);
    spi.usingInterrupt(kInterruptPin);
    attachInterrupt(kInterruptPin, &recv_isr, FALLING);
  }
""",
    r"""  // DALHAL patch: INT only for "received" (SIMR socket 0 + Sn_IMR RECV: the pin is low while Sn_IR.RECV is set,
  // proc_input acknowledges it), the send is polled; no spi.usingInterrupt as the ISR does no SPI
  if (kInterruptPin < 0) {
    kSn_IMR = uint8_t{0};
    Reg<uint8_t>{0x0018, blocks::kCommon} = uint8_t{0};     // SIMR
  } else {
    kSn_IMR = static_cast<uint8_t>(socketinterrupts::kRecv);
    Reg<uint8_t>{0x0018, blocks::kCommon} = uint8_t{0x01};  // SIMR: socket 0
    pinMode(kInterruptPin, INPUT_PULLUP);
    attachInterrupt(kInterruptPin, &recv_isr, FALLING);
  }
""",
), (
    r"""static void waitForSendDoneNoInterrupts() {
  if (s_lastSendTxWr < 0) {
    return;
  }

  // TODO: See if there's a way to make this non-blocking
  while (*kSn_TX_RD != static_cast<uint16_t>(s_lastSendTxWr)) {
    // Wait for SEND complete
  }
}
""",
    r"""static bool waitForSendDoneNoInterrupts() {  // DALHAL patch: bounded, false: timeout
  if (s_lastSendTxWr < 0) {
    return true;
  }

  const uint32_t t0 = micros();
  while (*kSn_TX_RD != static_cast<uint16_t>(s_lastSendTxWr)) {
    if (micros() - t0 > kDalhalTimeoutUs) {
      s_lastSendTxWr = -1;  // not waited for again
      return false;
    }
  }
  return true;
}
""",
), (
    r"""  IF_CONSTEXPR (kInterruptPin < 0) {
    waitForSendDoneNoInterrupts();
  } else {
    while (s_sendNotDone.test_and_set()) {
      // Wait for SEND complete
    }
  }

  // Wait for space in the transmit buffer
  while (true) {
    // TODO: Limit count?
    uint16_t txSize;
    while (!read_reg_word(kSn_TX_FSR, txSize)) {
      // Wait for valid read
      // TODO: Limit count?
    }

    if (len <= txSize) {
      break;
    }
  }
""",
    r"""  // DALHAL patch: always polled (INT is only for receiving), bounded: the frame is dropped instead of a hang
  if (!waitForSendDoneNoInterrupts()) {
    dalhal_w5500_timeout("send");
    return ERR_TIMEOUT;
  }

  // Wait for space in the transmit buffer
  const uint32_t dalhalT0 = micros();
  while (true) {
    uint16_t txSize;
    if (read_reg_word(kSn_TX_FSR, txSize) && (len <= txSize)) {
      break;
    }
    if (micros() - dalhalT0 > kDalhalTimeoutUs) {
      dalhal_w5500_timeout("TX buffer");
      return ERR_TIMEOUT;
    }
  }
  s_dalhalTimedOut = false;
""",
), (
    r"""  // Detach the interrupt
  IF_CONSTEXPR (kInterruptPin >= 0) {
""",
    r"""  // Detach the interrupt
  if (kInterruptPin >= 0) {  // DALHAL patch: set while running
""",
), (
    r"""  // Make a block for the SPITransaction RAII
  {
    SPITransaction spiTransaction;
    while (readAndScan()) {
      // Loop until no more data to read
    }
  }
""",
    r"""  // DALHAL patch: with INT the chip is read only when it signalled RECV, while frames are buffered, or every
  // 100 ms (a missed edge); the flag is taken and Sn_IR.RECV acknowledged first, so data that comes meanwhile
  // gives a new edge
  static uint32_t s_dalhalLastRead = 0;
  bool dalhalRead = true;
  if (kInterruptPin >= 0) {
    dalhalRead = !s_rxNotAvail.test_and_set() || !s_inputBuf.buf.empty() ||
                 (millis() - s_dalhalLastRead) >= 100;
  }

  // Make a block for the SPITransaction RAII
  if (dalhalRead) {
    s_dalhalLastRead = millis();
    SPITransaction spiTransaction;
    if (kInterruptPin >= 0) {
      kSn_IR = socketinterrupts::kRecv;
    }
    while (readAndScan()) {
      // Loop until no more data to read
    }
  }
""",
)]


def qn_patch_file(path, patches):
    try:
        with open(path, "r", newline="") as f:
            text = f.read()
    except OSError:
        return
    if QN_MARK in text:
        return
    crlf = "\r\n" in text
    t = text.replace("\r\n", "\n")
    for old, new in patches:
        if t.count(old) != 1:
            print("pio_teensy.py: WARNING QNEthernet changed, DALHAL patch not applied to %s" % path)
            return
        t = t.replace(old, new)
    if crlf:
        t = t.replace("\n", "\r\n")
    with open(path, "w", newline="") as f:
        f.write(t)
    print("pio_teensy.py: QNEthernet patched (%s)" % os.path.basename(path))


def qn_patch_all():
    src = os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"), "QNEthernet", "src")
    for rel, patches in QN_PATCHES.items():
        qn_patch_file(os.path.join(src, rel), patches)


def qn_middleware(node):
    path = node.srcnode().get_abspath()
    for rel, patches in QN_PATCHES.items():
        if path.endswith(rel) and "QNEthernet" in path:
            qn_patch_file(path, patches)
    if path.endswith("qn_driver_w5500.cpp"):  # includes the W5500 driver files of the library (fresh install)
        qn_patch_all()
    return node


if not env.GetOption("clean"):
    qn_patch_all()
    env.AddBuildMiddleware(qn_middleware, "*.cpp")

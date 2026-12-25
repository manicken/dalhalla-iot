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

# for the #include_next of ports/teensy/LittleFS/LittleFS.h in the ports sources (src/ gets it from the finder)
framework_dir = env.PioPlatform().get_package_dir("framework-arduinoteensy")
env.Append(CPPPATH=[os.path.join(framework_dir, "libraries", "LittleFS", "src"),
                    os.path.join(framework_dir, "libraries", "SPI"),    # LittleFS.h includes SPI.h
                    os.path.join(project_dir, "src"),                    # HTTPClient: System/Network/Network.h
                    os.path.join(env.subst("$PROJECT_LIBDEPS_DIR"), env.subst("$PIOENV"), "QNEthernet", "src")])

env.BuildSources(os.path.join("$BUILD_DIR", "ports_teensy"), ports)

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
# FASTRUN. The object files of src/ are matched by their path (<build>/src/...).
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
        ld = ld.replace(anchor, anchor + "\t\t*?src?*.o(.text* .rodata*)\n", 1)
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
            print("pio_teensy.py: WARNING QNEthernet changed, flow control patch not applied to %s" % path)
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
    return node


if not env.GetOption("clean"):
    qn_patch_all()
    env.AddBuildMiddleware(qn_middleware, "*.cpp")

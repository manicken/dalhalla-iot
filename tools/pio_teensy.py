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

# the repo root: these targets are their own projects in targets/<name> (src/ etc. two levels up)
project_dir = env.subst("$PROJECT_DIR")
if not os.path.isdir(os.path.join(project_dir, "src", "DALHAL")):
    project_dir = os.path.normpath(os.path.join(project_dir, "..", ".."))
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

# ---- QNEthernet patches (tools/qn_patches.py): TCP flow control, the W5500 driver ----
sys.path.insert(0, os.path.join(project_dir, "tools"))
import qn_patches  # noqa: E402
QN_PATCHES = qn_patches.QN_PATCHES
qn_patch_file = qn_patches.patch_file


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

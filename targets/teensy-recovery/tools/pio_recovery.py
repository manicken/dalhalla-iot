"""PlatformIO pre-script of the Teensy recovery updater (targets/teensy-recovery/README.md):
- builds shared/ (the HEX flash writer, shared with DALHAL) as an extra source folder
- links the updater for its area (TB_UPDATER_OFF of shared/teensy_boot_layout.h): a copy of the board's linker
  script with the FLASH origin and length changed
- builds the boot selector (tools/build_boot.py) into the build folder
"""
import os
import sys

Import("env")  # noqa: F821

project_dir = env.subst("$PROJECT_DIR")
sys.dont_write_bytecode = True  # no __pycache__ in the repo
sys.path.insert(0, os.path.join(project_dir, "tools"))
import teensy_layout  # noqa: E402
import build_boot  # noqa: E402

board = env.subst("$BOARD")
lay = teensy_layout.layout(board)
build_dir = env.subst("$BUILD_DIR")
framework_dir = env.PioPlatform().get_package_dir("framework-arduinoteensy")

env.BuildSources(os.path.join("$BUILD_DIR", "shared"), os.path.join(project_dir, "shared"))


def relink(env, off, size, name):
    """the board's linker script with FLASH at off (the area of this image)"""
    b = env.BoardConfig()
    ld_name = b.get("build.arduino.ldscript", "")
    ld_src = ld_name if os.path.isabs(ld_name) else os.path.join(framework_dir, "cores", "teensy4", ld_name)
    ld = open(ld_src).read()
    old = "FLASH (rx): ORIGIN = 0x60000000, LENGTH = 7936K"
    if old not in ld:
        raise RuntimeError("pio_recovery.py: '%s' not found in %s" % (old, ld_src))
    ld = ld.replace(old, "FLASH (rx): ORIGIN = 0x%08X, LENGTH = 0x%X" % (0x60000000 + off, size))
    os.makedirs(build_dir, exist_ok=True)
    out = os.path.join(build_dir, name + "_" + os.path.basename(ld_name))
    with open(out, "w") as f:
        f.write(ld)
    b.update("build.ldscript", out)
    env.Replace(LDSCRIPT_PATH=out)


if not env.GetOption("clean"):
    relink(env, lay["TB_UPDATER_OFF"], lay["TB_UPDATER_SIZE"], "updater")
    toolchain_bin = os.path.join(env.PioPlatform().get_package_dir("toolchain-gccarmnoneeabi-teensy"), "bin")
    build_boot.build(build_dir, board, framework_dir, toolchain_bin)

# upload with an IP or host name as port: the running DALHAL writes recovery.hex into the updater area
import re  # noqa: E402

upload_port = env.subst("$UPLOAD_PORT").strip()
if upload_port and re.match(r"^(https?://)?[A-Za-z0-9.-]+\.[A-Za-z0-9-]+(:\d+)?/?$", upload_port) \
        and not upload_port.upper().startswith("COM"):
    repo_dir = os.path.dirname(os.path.dirname(project_dir))
    env.Replace(
        UPLOAD_PROTOCOL="custom",
        UPLOADCMD='"$PYTHONEXE" "%s" --target recovery "%s" "%s"' % (
            os.path.join(repo_dir, "tools", "teensy_http_upload.py"), upload_port, os.path.join(build_dir, "recovery.hex")),
    )
    print("pio_recovery.py: upload over the network to DALHAL at %s (/update?target=recovery)" % upload_port)

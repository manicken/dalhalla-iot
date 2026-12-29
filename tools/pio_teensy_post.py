"""
PlatformIO post-script of the Teensy environments (after the platform's builder, targets/teensy-recovery/README.md):
- firmware_full.hex = boot selector + recovery updater (targets/teensy-recovery: .pio/build/<board>/recovery.hex,
  build env teensy41_recovery first) + DALHAL, made after every build of firmware.hex
- the USB upload sends firmware_full.hex: DALHAL alone (linked for the app area) does not start without the boot
  selector. The network upload (an IP as upload port, tools/pio_teensy.py) sends firmware.hex to the updater.
"""
import os
import shutil
import sys

Import("env")  # noqa: F821

# the repo root: these targets are their own projects in targets/<name> (src/ etc. two levels up)
project_dir = env.subst("$PROJECT_DIR")
if not os.path.isdir(os.path.join(project_dir, "src", "DALHAL")):
    project_dir = os.path.normpath(os.path.join(project_dir, "..", ".."))
recovery_dir = os.path.join(project_dir, "targets", "teensy-recovery")
sys.dont_write_bytecode = True  # no __pycache__ in the repo
sys.path.insert(0, os.path.join(recovery_dir, "tools"))
import teensy_layout  # noqa: E402

board = env.subst("$BOARD")
lay = teensy_layout.layout(board)
build_dir = env.subst("$BUILD_DIR")
recovery_hex = os.path.join(recovery_dir, ".pio", "build", board, "recovery.hex")
full_hex = os.path.join(build_dir, "firmware_full.hex")


def make_full_hex(target, source, env):
    if os.path.isfile(full_hex):
        os.remove(full_hex)
    if not os.path.isfile(recovery_hex):
        print("pio_teensy_post.py: %s missing (build env teensy41_recovery first): no firmware_full.hex, a USB upload"
              " is not possible (the network upload to a device with the updater is)" % recovery_hex)
        return
    n = teensy_layout.merge(full_hex, [
        (recovery_hex, 0, lay["TB_APP_OFF"], "boot selector + updater"),
        (os.path.join(build_dir, "firmware.hex"), lay["TB_APP_OFF"], lay["TB_APP_END"] - lay["TB_APP_OFF"], "DALHAL"),
    ])
    # teensy_post_compile (USB upload) wants the .elf next to the .hex
    shutil.copyfile(os.path.join(build_dir, "firmware.elf"), os.path.join(build_dir, "firmware_full.elf"))
    print("firmware_full.hex: boot selector + updater + DALHAL, %u bytes (for USB)" % n)


env.AddPostAction(os.path.join("$BUILD_DIR", "${PROGNAME}.hex"), make_full_hex)


def require_full_hex(target, source, env):
    if not os.path.isfile(full_hex):
        sys.stderr.write("USB upload refused: no firmware_full.hex (build env teensy41_recovery first, then this"
                         " env again). DALHAL alone does not start without the boot selector.\n")
        env.Exit(1)


proto = env.subst("$UPLOAD_PROTOCOL")
if proto in ("teensy-gui", "teensy-cli"):
    env.AddPreAction("upload", require_full_hex)
    if proto == "teensy-gui":
        env.Replace(UPLOADERFLAGS=[f.replace("-file=${PROGNAME}", "-file=firmware_full") for f in env["UPLOADERFLAGS"]])
    else:
        env.Replace(UPLOADCMD="$UPLOADER $UPLOADERFLAGS " + full_hex)

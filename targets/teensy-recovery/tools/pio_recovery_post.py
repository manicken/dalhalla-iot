"""PlatformIO post-script of the Teensy recovery updater: recovery.hex = boot selector + updater (after the
firmware.hex of the updater is made), and the USB upload sends recovery.hex (targets/teensy-recovery/README.md)."""
import os
import shutil
import sys

Import("env")  # noqa: F821

project_dir = env.subst("$PROJECT_DIR")
sys.dont_write_bytecode = True  # no __pycache__ in the repo
sys.path.insert(0, os.path.join(project_dir, "tools"))
import teensy_layout  # noqa: E402

board = env.subst("$BOARD")
lay = teensy_layout.layout(board)
build_dir = env.subst("$BUILD_DIR")


def make_recovery_hex(target, source, env):
    out = os.path.join(build_dir, "recovery.hex")
    n = teensy_layout.merge(out, [
        (os.path.join(build_dir, "boot.hex"), 0, lay["TB_BOOT_SIZE"], "boot selector"),
        (os.path.join(build_dir, "firmware.hex"), lay["TB_UPDATER_OFF"], lay["TB_UPDATER_SIZE"], "updater"),
    ])
    # teensy_post_compile (USB upload) wants the .elf next to the .hex
    shutil.copyfile(os.path.join(build_dir, "firmware.elf"), os.path.join(build_dir, "recovery.elf"))
    print("recovery.hex: boot selector + updater, %u bytes (%s)" % (n, out))


env.AddPostAction(os.path.join("$BUILD_DIR", "${PROGNAME}.hex"), make_recovery_hex)

# USB upload: recovery.hex instead of firmware.hex
proto = env.subst("$UPLOAD_PROTOCOL")
if proto == "teensy-gui":
    env.Replace(UPLOADERFLAGS=[f.replace("-file=${PROGNAME}", "-file=recovery") for f in env["UPLOADERFLAGS"]])
elif proto == "teensy-cli":
    env.Replace(UPLOADCMD="$UPLOADER $UPLOADERFLAGS " + os.path.join(build_dir, "recovery.hex"))

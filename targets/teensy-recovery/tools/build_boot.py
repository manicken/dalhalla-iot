"""Builds the boot selector (boot/boot.c + Teensyduino's cores/teensy4/bootdata.c, boot/boot.ld) with the Teensy
toolchain of PlatformIO into <out_dir>/boot.hex. No Teensyduino core: the selector runs from flash with nothing
initialized (targets/teensy-recovery/README.md). Used by tools/pio_recovery.py; alone:

    python targets/teensy-recovery/tools/build_boot.py <out_dir> [teensy41]
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RECOVERY_DIR = os.path.dirname(HERE)
PIO_PACKAGES = os.path.join(os.path.expanduser("~"), ".platformio", "packages")


def build(out_dir, board="teensy41", framework_dir=None, toolchain_bin=None):
    framework_dir = framework_dir or os.path.join(PIO_PACKAGES, "framework-arduinoteensy")
    toolchain_bin = toolchain_bin or os.path.join(PIO_PACKAGES, "toolchain-gccarmnoneeabi-teensy", "bin")
    exe = ".exe" if os.name == "nt" else ""
    gcc = os.path.join(toolchain_bin, "arm-none-eabi-gcc" + exe)
    objcopy = os.path.join(toolchain_bin, "arm-none-eabi-objcopy" + exe)
    size = os.path.join(toolchain_bin, "arm-none-eabi-size" + exe)
    os.makedirs(out_dir, exist_ok=True)
    elf = os.path.join(out_dir, "boot.elf")
    hexf = os.path.join(out_dir, "boot.hex")
    flags = ["-mcpu=cortex-m7", "-mthumb", "-mfloat-abi=hard", "-mfpu=fpv5-d16", "-Os", "-ffreestanding",
             "-nostdlib", "-nostartfiles", "-fno-builtin", "-Wall", "-DARDUINO_TEENSY%s" % board.upper().replace("TEENSY", ""),
             "-I" + os.path.join(RECOVERY_DIR, "shared"),
             "-T" + os.path.join(RECOVERY_DIR, "boot", "boot.ld"),
             "-Wl,--gc-sections", "-Wl,--no-warn-rwx-segments", "-Wl,-Map=" + os.path.join(out_dir, "boot.map")]
    srcs = [os.path.join(RECOVERY_DIR, "boot", "boot.c"), os.path.join(framework_dir, "cores", "teensy4", "bootdata.c")]
    subprocess.run([gcc] + flags + srcs + ["-o", elf], check=True)
    subprocess.run([objcopy, "-O", "ihex", "-R", ".bss", "-R", ".data", elf, hexf], check=True)
    subprocess.run([size, elf], check=True)
    return hexf


if __name__ == "__main__":
    print(build(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else "teensy41"))

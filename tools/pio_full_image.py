# One image for the first flash of a device: bootloader + partition table + empty otadata + the recovery updater
# (factory) + DALHAL (app), written at 0x0 over serial. Pre-script of the full_<board> envs of the root
# platformio.ini (custom_full_env = the env name in targets/esp-idf and targets/recovery).
#
#   Build:   builds targets/recovery and targets/esp-idf (env custom_full_env), then dist/dalhal-full-<env>.bin
#            (+ .txt: what is in it and how to flash it without PlatformIO)
#   Upload:  the same, then esptool writes the parts (not the merged file) over serial: NVS (WiFi, between the
#            partition table and otadata) and LittleFS (cfg) stay. The merged file covers the gaps with 0xFF, so
#            it also erases NVS: fine for a new device, the .txt says so. The otadata written is empty, so the device
#            starts the recovery, which starts DALHAL at once (an empty otadata = serial flashing,
#            targets/recovery/main/rc_main.cpp). A clean device: esptool erase_flash first.
#   Clean:   both sub projects.
#
# The offsets come from the builds (flasher_args.json, the partition table), not from this file: bootloader 0x1000
# on the ESP32, 0x0 on the C3/C6; the app at the ota_0 partition (the IDF build itself says factory, see
# pio_app_offset.py). Both builds must have the same partition table, chip and flash settings.
Import("env")

import json
import os
import shutil
import struct
import subprocess
import sys
import datetime
from SCons.Script import COMMAND_LINE_TARGETS

root = env.subst("$PROJECT_DIR")
sys.path.insert(0, os.path.join(root, "tools"))
import dalhal_target_check
import dalhal_save_elf

board_env = env.GetProjectOption("custom_full_env")
pioenv = env.subst("$PIOENV")
py = env.subst("$PYTHONEXE")
projects = {
    "recovery": os.path.join(root, "targets", "recovery"),
    "dalhal": os.path.join(root, "targets", "esp-idf"),
}
dist = os.path.join(root, "dist")


def fail(msg):
    sys.stderr.write("full image: %s\n" % msg)
    env.Exit(1)


def pio(project, *args):
    cmd = [py, "-m", "platformio", "run", "-d", project, "-e", board_env] + list(args)
    print("full image: " + " ".join(cmd[2:]))
    # a build with an IP as upload_port asks the device for its env (pio_target_check.py): not wanted here
    e = dict(os.environ)
    e[dalhal_target_check.SKIP_VAR] = "1"
    return subprocess.call(cmd, env=e)


# IDE metadata (asked by VS Code on every env switch): the idedata of the DALHAL build, as pio_subproject.py
if set(["__idedata", "idedata"]) & set(COMMAND_LINE_TARGETS):
    cmd = [py, "-m", "platformio", "run", "-d", projects["dalhal"], "-e", board_env, "-t", "__idedata"]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    src = os.path.join(projects["dalhal"], ".pio", "build", board_env, "idedata.json")
    if res.returncode != 0 or not os.path.isfile(src):
        sys.stdout.write(res.stdout.decode("utf-8", "replace"))
        env.Exit(res.returncode or 1)
    os.makedirs(env.subst("$BUILD_DIR"), exist_ok=True)
    shutil.copyfile(src, os.path.join(env.subst("$BUILD_DIR"), "idedata.json"))
    with open(src, "r", encoding="utf-8") as f:
        sys.stdout.write(f.read() + "\n")
    env.Exit(0)

# Clean / Full Clean: PlatformIO does not pass "clean" as a target, it runs SCons with --clean (+ FULLCLEAN=1),
# so COMMAND_LINE_TARGETS is empty then; env.GetOption("clean") is the only reliable test.
if env.GetOption("clean"):
    from SCons.Script import ARGUMENTS
    clean_t = "fullclean" if ARGUMENTS.get("FULLCLEAN", "0") == "1" else "clean"
    rc = 0
    for p in projects.values():
        rc = pio(p, "-t", clean_t) or rc
    env.Exit(rc)


def own_option(name):
    """an option of this root env, "" when not set (the default is None: PlatformIO type checks a default, and ""
    is no valid integer for e.g. upload_speed)"""
    v = env.GetProjectOption(name, None)
    return str(v) if v not in (None, "") else ""


def project_option(project, name):
    """an option of the env board_env in a sub project's platformio.ini (extends resolved), "" when not set"""
    from platformio.project.config import ProjectConfig
    try:
        cfg = ProjectConfig(os.path.join(project, "platformio.ini"), parse_extra=False)
        v = cfg.get("env:" + board_env, name, None)
        return str(v) if v not in (None, "") else ""
    except Exception:
        return ""


# the upload port first: a full upload is serial only, refused before anything is built
upload = "upload" in COMMAND_LINE_TARGETS
port = ""
if upload:
    port = env.subst("$UPLOAD_PORT") or own_option("upload_port") or \
           project_option(projects["dalhal"], "upload_port") or project_option(projects["recovery"], "upload_port")
    if not port:
        fail("no upload port (choose one in the status bar or set upload_port), upload refused")
    if port.count(".") == 3 and all(c.isdigit() or c == "." for c in port):
        fail("upload port %s is an IP: a full image is written over serial (a COM port); "
             "for OTA use idf_%s / recovery_%s" % (port, board_env, board_env))

for name in ("recovery", "dalhal"):
    if pio(projects[name]) != 0:
        fail("the %s build failed" % name)


def build_info(name):
    bdir = os.path.join(projects[name], ".pio", "build", board_env)
    path = os.path.join(bdir, "flasher_args.json")
    if not os.path.isfile(path):
        fail("%s: no flasher_args.json in %s" % (name, bdir))
    with open(path, "r", encoding="utf-8") as f:
        return bdir, json.load(f)


def build_file(bdir, args, key, pio_name):
    """a file of the build: PlatformIO's copy (bootloader.bin, partitions.bin, firmware.bin), else the ESP-IDF one
    that flasher_args.json names (an idf.py build)"""
    path = os.path.join(bdir, pio_name)
    return path if os.path.isfile(path) else os.path.join(bdir, args[key]["file"])


def read_table(path):
    """the partition table binary: {(type, subtype): (offset, size, label)}"""
    with open(path, "rb") as f:
        data = f.read()
    parts = {}
    for i in range(0, len(data) - 31, 32):
        entry = data[i:i + 32]
        if entry[0:2] != b"\xaa\x50":
            break
        ptype, subtype, offset, size = struct.unpack_from("<BBII", entry, 2)
        label = entry[12:28].split(b"\0", 1)[0].decode("ascii", "replace")
        parts[(ptype, subtype)] = (offset, size, label)
    return parts, data


rbdir, rargs = build_info("recovery")
dbdir, dargs = build_info("dalhal")
chip = rargs["extra_esptool_args"]["chip"]
flash = rargs["flash_settings"]
if dargs["extra_esptool_args"]["chip"] != chip:
    fail("the recovery is built for %s, DALHAL for %s" % (chip, dargs["extra_esptool_args"]["chip"]))
if dargs["flash_settings"] != flash:
    fail("flash settings differ: recovery %s, DALHAL %s" % (flash, dargs["flash_settings"]))

rtable_path = build_file(rbdir, rargs, "partition-table", "partitions.bin")
dtable_path = build_file(dbdir, dargs, "partition-table", "partitions.bin")
for path in (rtable_path, dtable_path):
    if not os.path.isfile(path):
        fail("no partition table: %s" % path)
parts, rtable = read_table(rtable_path)
_, dtable = read_table(dtable_path)
if rtable != dtable:
    fail("the partition tables of the recovery and DALHAL builds differ (board_build.partitions of the two envs)")

APP, DATA = 0x00, 0x01
FACTORY, OTA_0, OTA_DATA = 0x00, 0x10, 0x00
for key, what in (((APP, FACTORY), "factory (recovery)"), ((APP, OTA_0), "ota_0 (DALHAL)"), ((DATA, OTA_DATA), "otadata")):
    if key not in parts:
        fail("the partition table has no %s partition" % what)
factory, app, otadata = parts[(APP, FACTORY)], parts[(APP, OTA_0)], parts[(DATA, OTA_DATA)]

boot_off = int(rargs["bootloader"]["offset"], 16)
table_off = int(rargs["partition-table"]["offset"], 16)
boot_bin = build_file(rbdir, rargs, "bootloader", "bootloader.bin")
rec_bin = build_file(rbdir, rargs, "app", "firmware.bin")
app_bin = build_file(dbdir, dargs, "app", "firmware.bin")
if not os.path.isfile(boot_bin):
    fail("no bootloader: %s" % boot_bin)
for path, limit, what in ((rec_bin, factory[1], "the recovery"), (app_bin, app[1], "DALHAL")):
    if not os.path.isfile(path):
        fail("%s: %s is missing" % (what, path))
    if os.path.getsize(path) > limit:
        fail("%s (%d bytes) is larger than its partition (%d bytes)" % (what, os.path.getsize(path), limit))

os.makedirs(dist, exist_ok=True)
blank = os.path.join(env.subst("$BUILD_DIR"), "otadata_blank.bin")
os.makedirs(os.path.dirname(blank), exist_ok=True)
with open(blank, "wb") as f:
    f.write(b"\xff" * otadata[1])

out = os.path.join(dist, "dalhal-full-%s.bin" % board_env)
esptool = os.path.join(env.subst("$PROJECT_CORE_DIR"), "packages", "tool-esptoolpy", "esptool.py")
if not os.path.isfile(esptool):
    fail("esptool.py not found (%s), build an idf_ env once so PlatformIO installs it" % esptool)
images = [
    (boot_off, boot_bin),
    (table_off, rtable_path),
    (otadata[0], blank),
    (factory[0], rec_bin),
    (app[0], app_bin),
]
cmd = [py, esptool, "--chip", chip, "merge_bin", "-o", out,
       "--flash_mode", flash["flash_mode"], "--flash_freq", flash["flash_freq"], "--flash_size", flash["flash_size"]]
for off, path in images:
    cmd += ["0x%x" % off, path]
if subprocess.call(cmd) != 0:
    fail("esptool merge_bin failed")


def git_commit():
    try:
        rev = subprocess.check_output(["git", "-C", root, "rev-parse", "--short", "HEAD"], stderr=subprocess.DEVNULL).decode().strip()
        dirty = subprocess.call(["git", "-C", root, "diff", "--quiet", "HEAD"], stderr=subprocess.DEVNULL) != 0
        return rev + ("-dirty" if dirty else "")
    except Exception:
        return "?"


size = os.path.getsize(out)
with open(os.path.splitext(out)[0] + ".txt", "w", encoding="utf-8", newline="\n") as f:
    f.write("DALHAL full image (first flash): %s\n" % os.path.basename(out))
    f.write("env %s, chip %s, flash %s %s %s, %d bytes\n" % (board_env, chip, flash["flash_size"], flash["flash_mode"],
                                                            flash["flash_freq"], size))
    f.write("built %s, git %s\n\n" % (datetime.datetime.now().strftime("%Y-%m-%d %H:%M"), git_commit()))
    f.write("contents (address, part):\n")
    for (off, path), what in zip(images, ("bootloader", "partition table", "otadata (empty: starts the recovery,"
                                          " which starts DALHAL)", "recovery updater (factory, %s)" % factory[2],
                                          "DALHAL (%s)" % app[2])):
        f.write("  0x%06x  %s\n" % (off, what))
    f.write("\nflash (serial, the board in download mode if it does not reset into it by itself):\n")
    f.write("  esptool.py --chip %s --port <COM port> write_flash 0x0 %s\n" % (chip, os.path.basename(out)))
    f.write("  or a web flasher (ESP Web Tools, https://espressif.github.io/esptool-js/) at address 0x0\n")
    f.write("\nthen the WiFi settings: InitialCfgGui/index.html of the repo in Edge/Chrome (Web Serial), the same USB\n")
    f.write("cable, Connect, Scan, choose the network, password, Send (no access point needed). Without a cable:\n")
    f.write("the access point DALHAL-App-Failsafe-<last 6 hex digits of the MAC>, http://192.168.4.1\n\n")
    nvs = parts.get((DATA, 0x02))  # subtype 0x02 = nvs
    f.write("This file is one block from 0x0 to the end of DALHAL: it also overwrites NVS (%sthe WiFi settings)\n"
            % ("0x%06x, " % nvs[0] if nvs else ""))
    f.write("between the partition table and otadata. LittleFS (the cfg) is kept. For a device that already runs\n")
    f.write("DALHAL use OTA (idf_<board>), or the full_<board> upload of PlatformIO (writes the parts, NVS stays).\n")
    f.write("A completely clean device: esptool.py --chip %s --port <COM port> erase_flash first.\n" % chip)
    if flash["flash_size"] != "keep":
        f.write("\nThis image is for %s of flash: an app built for more flash than the chip has does not start.\n"
                % flash["flash_size"])
print("full image: %s (%d bytes, %s, %s)" % (os.path.relpath(out, root), size, chip, flash["flash_size"]))

if not upload:
    env.Exit(0)

speed = own_option("upload_speed") or project_option(projects["dalhal"], "upload_speed") or "460800"
# the parts one by one, not the merged file: that one covers the gaps between the parts too (0xFF), and NVS (the
# WiFi settings, 0x9000) lies between the partition table and otadata. Written this way NVS is not touched.
cmd = [py, esptool, "--chip", chip, "--port", port, "--baud", str(speed),
       "--before", "default_reset", "--after", "hard_reset", "write_flash",
       "--flash_mode", flash["flash_mode"], "--flash_freq", flash["flash_freq"], "--flash_size", flash["flash_size"]]
for off, path in images:
    cmd += ["0x%x" % off, path]
print("full image: " + " ".join(cmd[1:]))
if subprocess.call(cmd) != 0:
    fail("esptool write_flash failed")
# the ELFs of what is on the device now (coredump decoding), as a normal upload of each does
for name, bdir, args in (("recovery", rbdir, rargs), ("dalhal", dbdir, dargs)):
    elf = os.path.join(bdir, "firmware.elf")  # PlatformIO's copy, as pio_save_elf.py saves it
    if not os.path.isfile(elf):
        elf = os.path.join(bdir, os.path.splitext(args["app"]["file"])[0] + ".elf")
    dalhal_save_elf.save(elf, port, projects[name], board_env)
env.Exit(0)

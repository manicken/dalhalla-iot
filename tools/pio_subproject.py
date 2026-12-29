# Builds an env of another PlatformIO project of this repo (every target is one in targets/) from an env of the
# root platformio.ini, so they all show up in the env list of the IDE. The root env itself builds nothing: this
# pre-script runs "pio run -d <custom_subproject> -e <custom_subproject_env>" (with -t upload / clean / size /
# buildfs / uploadfs and --upload-port when asked) and exits with its result.
Import("env")

import os
import subprocess
import sys
from SCons.Script import ARGUMENTS, COMMAND_LINE_TARGETS

project = os.path.join(env.subst("$PROJECT_DIR"), env.GetProjectOption("custom_subproject"))
target_env = env.GetProjectOption("custom_subproject_env")

# Clean / Full Clean: PlatformIO does not pass "clean" as a target, it runs SCons with --clean (+ FULLCLEAN=1),
# so COMMAND_LINE_TARGETS is empty then; env.GetOption("clean") is the only reliable test.
is_clean = bool(env.GetOption("clean"))
full_clean = is_clean and ARGUMENTS.get("FULLCLEAN", "0") == "1"

cmd = [env.subst("$PYTHONEXE"), "-m", "platformio", "run", "-d", project, "-e", target_env]

# IDE metadata (IntelliSense, asked by VS Code on every env switch): the sub project's own idedata, not a build.
# Before, this ran a full build of the sub project (~2 min per env switch). PlatformIO reads
# <build_dir>/<env>/idedata.json and wants '"includes":' in the output (platformio/project/helpers.py).
if set(["__idedata", "idedata"]) & set(COMMAND_LINE_TARGETS):
    import shutil
    res = subprocess.run(cmd + ["-t", "__idedata"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    src = os.path.join(project, ".pio", "build", target_env, "idedata.json")
    if res.returncode != 0 or not os.path.isfile(src):
        sys.stdout.write(res.stdout.decode("utf-8", "replace"))
        env.Exit(res.returncode or 1)
    dst_dir = os.path.join(env.subst("$BUILD_DIR"))
    os.makedirs(dst_dir, exist_ok=True)
    shutil.copyfile(src, os.path.join(dst_dir, "idedata.json"))
    with open(src, "r", encoding="utf-8") as f:
        sys.stdout.write(f.read() + "\n")
    env.Exit(0)

if is_clean:
    cmd += ["-t", "fullclean" if full_clean else "clean"]
for t in COMMAND_LINE_TARGETS:
    if t in ("upload", "size", "buildfs", "uploadfs"):  # buildfs/uploadfs: the filesystem image (ESP8266 LittleFS)
        cmd += ["-t", t]
# UPLOAD_PORT: --upload-port (the port chosen in the VS Code status bar) or upload_port of the env
upload_port = env.subst("$UPLOAD_PORT") or env.GetProjectOption("upload_port", "")
uploading = bool(set(["upload", "uploadfs"]) & set(COMMAND_LINE_TARGETS))
if uploading and not is_clean:
    if not upload_port:
        # without a port PlatformIO autodetects a serial port and flashes whatever board is plugged in there
        sys.stderr.write("subproject: no upload port for [env:%s] (choose one in the status bar or set upload_port,"
                         " a COM port or an IP for espota), upload refused\n" % env.subst("$PIOENV"))
        env.Exit(1)
    cmd += ["--upload-port", upload_port]
# OTA (an IP as port): is it the right device (its build env = this env)? Asked before anything is built, for an
# upload and for a plain build with an IP in upload_port (dalhal_target_check.py; offline = a warning only)
if upload_port and not is_clean:
    sys.path.insert(0, os.path.join(env.subst("$PROJECT_DIR"), "tools"))
    import dalhal_target_check
    ok, msg = dalhal_target_check.check(upload_port, target_env,
                                        "recovery updater" if "recovery" in project.replace("\\", "/") else "firmware")
    if msg:
        (sys.stdout if ok else sys.stderr).write(msg + "\n")
    if not ok:
        env.Exit(1)
    os.environ[dalhal_target_check.SKIP_VAR] = "1"  # checked: the sub project does not ask again

print("subproject: " + " ".join(cmd[2:]))
env.Exit(subprocess.call(cmd))

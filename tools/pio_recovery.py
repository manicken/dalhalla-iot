# Builds the recovery updater (targets/recovery, its own ESP-IDF project) from an env of the root platformio.ini,
# so it shows up in the PlatformIO env list of the IDE. The env itself builds nothing: this pre-script runs
# "pio run -d targets/recovery -e <custom_recovery_env>" (with -t upload / --upload-port when asked) and exits
# with its result.
Import("env")

import os
import subprocess
from SCons.Script import COMMAND_LINE_TARGETS

project = os.path.join(env.subst("$PROJECT_DIR"), "targets", "recovery")
target_env = env.GetProjectOption("custom_recovery_env", "esp32dev")

cmd = [env.subst("$PYTHONEXE"), "-m", "platformio", "run", "-d", project, "-e", target_env]
for t in COMMAND_LINE_TARGETS:
    if t in ("upload", "clean", "size"):
        cmd += ["-t", t]
upload_port = env.GetProjectOption("upload_port", "")
if upload_port and "upload" in COMMAND_LINE_TARGETS:
    cmd += ["--upload-port", upload_port]

print("recovery updater: " + " ".join(cmd[2:]))
env.Exit(subprocess.call(cmd))

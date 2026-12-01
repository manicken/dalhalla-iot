# Builds an env of another PlatformIO project of this repo (targets/esp-idf, targets/recovery) from an env of the
# root platformio.ini, so they all show up in the env list of the IDE. The root env itself builds nothing: this
# pre-script runs "pio run -d <custom_subproject> -e <custom_subproject_env>" (with -t upload / clean / size and
# --upload-port when asked) and exits with its result.
Import("env")

import os
import subprocess
from SCons.Script import COMMAND_LINE_TARGETS

project = os.path.join(env.subst("$PROJECT_DIR"), env.GetProjectOption("custom_subproject"))
target_env = env.GetProjectOption("custom_subproject_env")

cmd = [env.subst("$PYTHONEXE"), "-m", "platformio", "run", "-d", project, "-e", target_env]
for t in COMMAND_LINE_TARGETS:
    if t in ("upload", "clean", "size"):
        cmd += ["-t", t]
upload_port = env.GetProjectOption("upload_port", "")
if upload_port and "upload" in COMMAND_LINE_TARGETS:
    cmd += ["--upload-port", upload_port]

print("subproject: " + " ".join(cmd[2:]))
env.Exit(subprocess.call(cmd))

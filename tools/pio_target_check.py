# pre: script of targets/esp-idf and targets/recovery: the upload guard of dalhal_target_check.py when these
# projects are run directly ("pio run -d targets/esp-idf -e esp32dev -t upload --upload-port 192.168.50.29").
# Runs before the build, also for a plain build when the env has an IP as upload_port; through the root envs
# (idf_*, recovery_*) pio_subproject.py already checked and sets DALHAL_SKIP_TARGET_CHECK for this run.
Import("env")

import os
import sys
from SCons.Script import COMMAND_LINE_TARGETS

# an upload, and a plain build when the env has an IP as upload_port (not clean / IDE metadata)
port = env.subst("$UPLOAD_PORT") or env.GetProjectOption("upload_port", "")
# (clean: PlatformIO runs SCons with --clean, "clean" is never in COMMAND_LINE_TARGETS)
if port and not env.GetOption("clean") and not (set(["__idedata", "idedata", "envdump", "compiledb"]) & set(COMMAND_LINE_TARGETS)):
    sys.path.insert(0, os.path.normpath(os.path.join(env.subst("$PROJECT_DIR"), "..", "..", "tools")))
    import dalhal_target_check
    what = "recovery updater" if "recovery" in env.subst("$PROJECT_DIR").replace("\\", "/") else "firmware"
    ok, msg = dalhal_target_check.check(port, env.subst("$PIOENV"), what)
    if msg:
        (sys.stdout if ok else sys.stderr).write(msg + "\n")
    if not ok:
        env.Exit(1)

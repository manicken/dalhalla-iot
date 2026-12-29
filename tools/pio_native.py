"""
PlatformIO extra script for the native (PC) environment.

build_src_filter only works inside src_dir, so the PC target and the ports that live
outside src/ are added here as extra source folders. The include paths are set with
build_flags in platformio.ini, so they also apply when the libraries are compiled.

Optional option in the env:
  custom_toolchain_bin = C:/msys64/mingw64/bin
    prepended to PATH, for when the host gcc/g++ is not on PATH (MinGW on Windows)
"""
import os

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)

toolchain_bin = env.GetProjectOption("custom_toolchain_bin", "").strip()
if toolchain_bin:
    if os.path.isdir(toolchain_bin):
        env.PrependENVPath("PATH", toolchain_bin)
    else:
        print("pio_native.py: custom_toolchain_bin does not exist: " + toolchain_bin)

if os.name == "nt":
    # winsock + the Windows networking used by the PC ports
    env.Append(LIBS=["ws2_32", "winhttp", "iphlpapi", "bcrypt"])

# the repo root: these targets are their own projects in targets/<name> (src/ etc. two levels up)
project_dir = env.subst("$PROJECT_DIR")
if not os.path.isdir(os.path.join(project_dir, "src", "DALHAL")):
    project_dir = os.path.normpath(os.path.join(project_dir, "..", ".."))

# BuildSources compiles with the env as it is now, before the library dependency finder
# has added the library include paths, so the libraries used by the PC target are added here
libdeps_dir = env.subst("$PROJECT_LIBDEPS_DIR/$PIOENV")
env.Append(CPPPATH=[
    os.path.join(libdeps_dir, "ArduinoJson", "src"),
    os.path.join(libdeps_dir, "Time"),
    os.path.join(libdeps_dir, "TimeAlarms"),
    os.path.join(project_dir, "lib", "PubSubClient", "src"),
])

def add_sources(name, folder, src_filter="+<*>"):
    env.BuildSources(os.path.join("$BUILD_DIR", name), os.path.join(project_dir, folder), src_filter)

add_sources("ports_common", "ports/common")
add_sources("ports_pc", "ports/pc")
# the simulated LittleFS (hal/cfg.json, scripts/, api/) of main_pc.cpp: start argument --fs=<dir>, default this one
fs_dir = os.path.join(project_dir, "targets", "pc", "fs").replace("\\", "/")
env.Append(CPPDEFINES=[("DALHAL_PC_FS_DIR", env.StringifyMacro(fs_dir))])
add_sources("targets_pc", "targets/pc", "-<*> +<main_pc.cpp> +<commandLoop.cpp>")

# A running simulator locks its exe (Windows) and runs the old code: a build stops it first, every build (not only
# when the exe is linked again), only the process whose path is the exe of this env (not other program.exe).
# Not for the IDE's IntelliSense query (idedata) or clean. Start it again with the VS Code task "pc_sim: run (live)".
def stop_running_sim():
    if os.name != "nt":
        return
    import subprocess
    exe = os.path.abspath(env.subst("$BUILD_DIR/${PROGNAME}${PROGSUFFIX}"))
    ps = ("$p = @(Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path -ieq '%s' }); "
          "$p | Stop-Process -Force; if ($p.Count) { Start-Sleep -Milliseconds 300; 'stopped ' + $p.Count }" % exe.replace("'", "''"))
    try:
        out = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", ps],
                             capture_output=True, text=True, timeout=20).stdout.strip()
        if out:
            print("pio_native.py: the running simulator was stopped (" + out + ")")
    except Exception as e:
        print("pio_native.py: could not stop the running simulator: %s" % e)

_targets = set(COMMAND_LINE_TARGETS)  # noqa: F821  (provided by SCons)
# clean: PlatformIO runs SCons with --clean, the target list is empty then
if not env.GetOption("clean") and not (_targets & {"idedata", "_idedata", "__idedata", "envdump", "compiledb"}):
    stop_running_sim()

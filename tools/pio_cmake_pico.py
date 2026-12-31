# Builds the Raspberry Pi Pico target (targets/pico, plain pico-sdk + CMake, not a PlatformIO project) from an env of
# the root platformio.ini, so it shows up in the env list of the IDE like the other targets (tools/pio_subproject.py).
# The root env builds nothing itself, this pre-script runs the CMake build and exits with its result:
#   Build        CMake configure (~2 s, it collects the source files again: new files in src/ are built too), then
#                ninja; output <custom_cmake_project>/build/<custom_cmake_target>.uf2 / .elf / .map
#   Upload       build, then picotool load -f -x: a running DALHAL is reset into the boot ROM over USB (-f), or a
#                Pico held in BOOTSEL is used; then it starts the new firmware (-x). LittleFS is kept. No port needed.
#   Size         arm-none-eabi-size of the .elf
#   Clean        ninja clean (the configure stays); Full Clean deletes the build folder
#   IntelliSense the IDE asks for idedata on every env switch: it is made from build/compile_commands.json (CMake
#                writes it at configure, CMAKE_EXPORT_COMPILE_COMMANDS in targets/pico/CMakeLists.txt): the flags of
#                one src/ file (all of src/ has the same), so the Pico branches (#if DALHAL_BACKEND_PICOSDK) are live.
# The tools come from the Raspberry Pi Pico VS Code extension (~/.pico-sdk); other versions: custom_pico_cmake /
# custom_pico_ninja / custom_pico_picotool in the env (~ is the home folder). The SDK and the toolchain are chosen by
# the CMakeLists.txt of the target.
Import("env")

import json
import os
import shutil
import subprocess
import sys
from SCons.Script import ARGUMENTS, COMMAND_LINE_TARGETS

EXE = ".exe" if os.name == "nt" else ""


def option(name, default):
    return env.GetProjectOption(name, default)


def tool(name, default):
    return os.path.normpath(os.path.expanduser(option(name, default)))


project = os.path.normpath(os.path.join(env.subst("$PROJECT_DIR"), option("custom_cmake_project", "targets/pico")))
build_dir = os.path.join(project, "build")
target = option("custom_cmake_target", "dalhal_pico")
cmake = tool("custom_pico_cmake", "~/.pico-sdk/cmake/v3.31.5/bin/cmake" + EXE)
ninja = tool("custom_pico_ninja", "~/.pico-sdk/ninja/v1.12.1/ninja" + EXE)
picotool = tool("custom_pico_picotool", "~/.pico-sdk/picotool/2.2.0-a4/picotool/picotool" + EXE)
compile_commands = os.path.join(build_dir, "compile_commands.json")

# Clean / Full Clean: PlatformIO runs SCons with --clean (+ FULLCLEAN=1), COMMAND_LINE_TARGETS is empty then;
# env.GetOption("clean") is the only reliable test
is_clean = bool(env.GetOption("clean"))
full_clean = is_clean and ARGUMENTS.get("FULLCLEAN", "0") == "1"


def run(cmd, quiet=False):
    """runs cmd, its output goes to the PlatformIO output (quiet: collected, shown only when it fails)"""
    print("pico: " + " ".join('"%s"' % c if " " in c else c for c in cmd))
    if not quiet:
        return subprocess.call(cmd)
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if res.returncode != 0:
        sys.stdout.write(res.stdout.decode("utf-8", "replace"))
    return res.returncode


def configure(quiet=False):
    for t in (cmake, ninja):
        if not os.path.isfile(t):
            sys.stderr.write("pico: %s not found (install the Raspberry Pi Pico VS Code extension, or set "
                             "custom_pico_cmake / custom_pico_ninja in the env)\n" % t)
            return 1
    return run([cmake, "-S", project, "-B", build_dir, "-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + ninja], quiet)


def split_command(cmd):
    """the arguments of a compile command; Windows paths keep their backslashes (shlex posix mode would eat them)"""
    args, cur, quote = [], "", False
    for ch in cmd:
        if ch == '"':
            quote = not quote
        elif ch.isspace() and not quote:
            if cur:
                args.append(cur)
            cur = ""
        else:
            cur += ch
    if cur:
        args.append(cur)
    return args


def idedata():
    """the idedata of PlatformIO (platformio/project/helpers.py wants '"includes":' in the output) from
    compile_commands.json: includes, defines, the compiler and its other flags of one src/ C++ file"""
    with open(compile_commands, "r", encoding="utf-8") as f:
        entries = json.load(f)
    norm = lambda p: os.path.normpath(p).replace("\\", "/")
    src_dir = norm(os.path.join(env.subst("$PROJECT_DIR"), "src")) + "/"
    cpp = [e for e in entries if e["file"].endswith(".cpp")]
    entry = next((e for e in cpp if norm(e["file"]).startswith(src_dir)), cpp[0] if cpp else entries[0])
    args = entry.get("arguments") or split_command(entry["command"])
    directory = entry.get("directory", build_dir)
    cxx = os.path.normpath(args[0])
    includes, defines, flags = [], [], []
    i = 1
    while i < len(args):
        a = args[i]
        if a in ("-o", "-c", "-MF", "-MT", "-MQ"):  # the output / input / dependency files of this one object
            i += 2
            continue
        if a in ("-I", "-isystem", "-iquote", "-D") and i + 1 < len(args):
            a, i = a + args[i + 1], i + 1
        if a.startswith("-I") or a.startswith("-isystem") or a.startswith("-iquote"):
            p = a[2:] if a.startswith("-I") else a[len("-isystem"):] if a.startswith("-isystem") else a[len("-iquote"):]
            includes.append(os.path.normpath(os.path.join(directory, p)))
        elif a.startswith("-D"):
            defines.append(a[2:])
        elif a in ("-MD", "-MMD", "-MP") or a == entry["file"] or a.endswith(".cpp") or a.endswith(".obj") or a.endswith(".o"):
            pass
        else:
            flags.append(a)
        i += 1
    tool_dir = os.path.dirname(cxx)
    prefix = os.path.basename(cxx)[:-len("g++" + EXE)] if os.path.basename(cxx).endswith("g++" + EXE) else "arm-none-eabi-"
    return {
        "build_type": "release",
        "env_name": env.subst("$PIOENV"),
        "libsource_dirs": [],
        "defines": defines,
        "includes": {"build": includes, "compatlib": [], "toolchain": []},
        "cc_flags": [f for f in flags if not f.startswith("-std=gnu++") and not f.startswith("-std=c++")],
        "cxx_flags": flags,
        "cc_path": os.path.join(tool_dir, prefix + "gcc" + EXE),
        "cxx_path": cxx,
        "gdb_path": os.path.join(tool_dir, prefix + "gdb" + EXE),
        "prog_path": os.path.join(build_dir, target + ".elf"),
        "svd_path": None,
        "compiler_type": "gcc",
        "targets": [{"name": "upload", "group": "Platform", "title": "Upload"}],
        "extra": {"flash_images": []},
    }


# ---- IntelliSense (asked by VS Code on every env switch): no build, only a configure when there is nothing yet ----
if set(["__idedata", "idedata"]) & set(COMMAND_LINE_TARGETS):
    if not os.path.isfile(compile_commands) and configure(quiet=True) != 0:
        env.Exit(1)
    data = idedata()
    os.makedirs(env.subst("$BUILD_DIR"), exist_ok=True)
    with open(os.path.join(env.subst("$BUILD_DIR"), "idedata.json"), "w", encoding="utf-8") as f:
        json.dump(data, f)
    sys.stdout.write(json.dumps(data) + "\n")
    env.Exit(0)

# ---- Clean / Full Clean ----
if is_clean:
    if full_clean:
        if os.path.isdir(build_dir):
            shutil.rmtree(build_dir)
            print("pico: %s deleted" % build_dir)
        env.Exit(0)
    if not os.path.isfile(os.path.join(build_dir, "build.ninja")):
        print("pico: nothing to clean")
        env.Exit(0)
    env.Exit(run([ninja, "-C", build_dir, "clean"]))

# ---- Build (also before Upload / Size) ----
rc = configure()
if rc == 0:
    rc = run([ninja, "-C", build_dir])
if rc != 0:
    env.Exit(rc)

elf = os.path.join(build_dir, target + ".elf")
if "size" in COMMAND_LINE_TARGETS:
    size = idedata()["cc_path"].replace("gcc" + EXE, "size" + EXE)
    rc = run([size, elf])
    if rc != 0:
        env.Exit(rc)

if "upload" in COMMAND_LINE_TARGETS:
    if not os.path.isfile(picotool):
        sys.stderr.write("pico: %s not found (set custom_pico_picotool in the env)\n" % picotool)
        env.Exit(1)
    env.Exit(run([picotool, "load", "-f", "-x", os.path.join(build_dir, target + ".uf2")]))

env.Exit(0)

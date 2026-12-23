# Pre-script for targets/esp-idf: a new or removed source file is built without a clean / full rebuild.
#
# The dalhal component globs its sources (targets/esp-idf/components/dalhal/CMakeLists.txt) when CMake configures,
# but PlatformIO runs CMake again only when the project CMakeLists.txt, main/CMakeLists.txt, sdkconfig(.defaults),
# dependencies.lock or the framework changed (espidf.py is_cmake_reconfigure_required): a new .cpp is not compiled
# and the link fails with "undefined reference". This keeps the list of the source files under src/ and ports/ in
# the build folder and removes CMakeCache.txt when the list (or a components/*/CMakeLists.txt) changed; PlatformIO
# then configures again (seconds) and compiles only what is new, the other objects stay.
Import("env")

import hashlib
import os

project_dir = env.subst("$PROJECT_DIR")
repo = os.path.normpath(os.path.join(project_dir, "..", ".."))
build_dir = env.subst("$BUILD_DIR")
stamp = os.path.join(build_dir, "dalhal_srclist.sha1")
cache = os.path.join(build_dir, "CMakeCache.txt")

files = []
for top in ("src", "ports"):
    for root, dirs, names in os.walk(os.path.join(repo, top)):
        dirs[:] = [d for d in dirs if not d.startswith(".")]
        for n in names:
            if n.endswith((".cpp", ".c", ".S")):
                files.append(os.path.relpath(os.path.join(root, n), repo).replace("\\", "/"))
h = hashlib.sha1("\n".join(sorted(files)).encode("utf-8"))
# the component CMakeLists.txt files too: PlatformIO does not watch them either, so a changed source rule (e.g. *.c
# added to the glob) was never configured and the link failed although the file was there
comp_dir = os.path.join(project_dir, "components")
if os.path.isdir(comp_dir):
    for comp in sorted(os.listdir(comp_dir)):
        cm = os.path.join(comp_dir, comp, "CMakeLists.txt")
        if os.path.isfile(cm):
            with open(cm, "rb") as f:
                h.update(b"\0" + comp.encode("utf-8") + b"\0" + f.read())
digest = h.hexdigest()

old = None
if os.path.isfile(stamp):
    with open(stamp, "r", encoding="utf-8") as f:
        old = f.read().strip()

if old != digest:
    # also the first time (no list yet): the configured list may be old, one extra configure is cheap
    if os.path.isfile(cache):
        os.remove(cache)  # PlatformIO configures again and picks up the new/removed files
        print("srcwatch: source files added/removed or a component CMakeLists.txt changed, CMake configures again")
    os.makedirs(build_dir, exist_ok=True)
    with open(stamp, "w", encoding="utf-8") as f:
        f.write(digest)

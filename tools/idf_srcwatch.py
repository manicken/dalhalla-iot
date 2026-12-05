# Pre-script for targets/esp-idf: a new or removed source file is built without a clean / full rebuild.
#
# The dalhal component globs its sources (targets/esp-idf/components/dalhal/CMakeLists.txt) when CMake configures,
# but PlatformIO runs CMake again only when the project CMakeLists.txt, main/CMakeLists.txt, sdkconfig(.defaults),
# dependencies.lock or the framework changed (espidf.py is_cmake_reconfigure_required): a new .cpp is not compiled
# and the link fails with "undefined reference". This keeps the list of the source files under src/ and ports/ in
# the build folder and removes CMakeCache.txt when the list changed; PlatformIO then configures again (seconds) and
# compiles only what is new, the other objects stay.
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
digest = hashlib.sha1("\n".join(sorted(files)).encode("utf-8")).hexdigest()

old = None
if os.path.isfile(stamp):
    with open(stamp, "r", encoding="utf-8") as f:
        old = f.read().strip()

if old != digest:
    # also the first time (no list yet): the configured list may be old, one extra configure is cheap
    if os.path.isfile(cache):
        os.remove(cache)  # PlatformIO configures again and picks up the new/removed files
        print("srcwatch: source files added/removed, CMake configures again")
    os.makedirs(build_dir, exist_ok=True)
    with open(stamp, "w", encoding="utf-8") as f:
        f.write(digest)

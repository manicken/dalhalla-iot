#!/usr/bin/env python3
"""
Builds the zips of the repo:

  APIFrontendFiles/ext/<name>/... -> APIextensions/<name>.zip  entries <name>/...  the folder as it is (the one source),
                                installed with the Extensions tab of the GUI (docs/EXTENSIONS.md)
  fxExamples/*.fxb           -> fxExamples/fx-examples.zip  entries fx/<file>.fxb  the full path on the file system,
                                unpacked in the root of LittleFS with the Files tab (docs/FX_RP2040.md)

The zips are reproducible: sorted entries, a fixed time stamp, so a zip only changes in git when its files do.
A zip in APIextensions/ without its source folder is removed; other files there (README.md) are never touched.

  python tools/pack_fs_zips.py
"""
import os
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STAMP = (2026, 1, 1, 0, 0, 0)


def add_dir(z, arc):
    info = zipfile.ZipInfo(arc.rstrip("/") + "/", STAMP)
    info.external_attr = 0o40755 << 16 | 0x10
    z.writestr(info, b"")


def add_file(z, path, arc):
    info = zipfile.ZipInfo(arc, STAMP)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = 0o644 << 16
    with open(path, "rb") as f:
        z.writestr(info, f.read())


def pack(zip_path, files, prefix):
    """files: (path on disk, path relative to prefix); prefix: the folder on the device file system"""
    dirs = set()
    for _, rel in files:
        parts = (prefix + "/" + rel).split("/")
        for k in range(1, len(parts)):
            dirs.add("/".join(parts[:k]))
    tmp = zip_path + ".tmp"
    with zipfile.ZipFile(tmp, "w") as z:
        for d in sorted(dirs, key=lambda d: (d.count("/"), d)):
            add_dir(z, d)
        for path, rel in sorted(files, key=lambda f: f[1]):
            add_file(z, path, prefix + "/" + rel)
    os.replace(tmp, zip_path)
    print(f"{os.path.relpath(zip_path, ROOT)}: {len(files)} files under /{prefix}/")


def walk(folder):
    out = []
    for base, subdirs, names in os.walk(folder):
        subdirs.sort()
        for n in sorted(names):
            p = os.path.join(base, n)
            out.append((p, os.path.relpath(p, folder).replace(os.sep, "/")))
    return out


def main():
    src = os.path.join(ROOT, "APIFrontendFiles", "ext")  # the sources, served by pc_sim (live) and the bridge
    ext = os.path.join(ROOT, "APIextensions")             # the zips to install
    os.makedirs(ext, exist_ok=True)
    for name in sorted(os.listdir(src)):
        folder = os.path.join(src, name)
        if os.path.isdir(folder):
            pack(os.path.join(ext, name + ".zip"), walk(folder), name)
    # a zip whose source folder is gone (removed or renamed extension); only *.zip, the rest (README.md) stays
    for n in sorted(os.listdir(ext)):
        if n.endswith(".zip") and not os.path.isdir(os.path.join(src, n[:-4])):
            os.remove(os.path.join(ext, n))
            print(f"APIextensions/{n}: removed (no APIFrontendFiles/ext/{n[:-4]}/)")

    fx = os.path.join(ROOT, "fxExamples")
    if os.path.isdir(fx):
        files = [(os.path.join(fx, n), n) for n in sorted(os.listdir(fx)) if n.endswith(".fxb")]
        if files:
            pack(os.path.join(fx, "fx-examples.zip"), files, "fx")
    return 0


if __name__ == "__main__":
    sys.exit(main())

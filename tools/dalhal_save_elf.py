# The ELF store of tools/pio_save_elf.py (one ELF per upload and device, to decode a coredump later), as a plain
# module so tools/pio_full_image.py can save both ELFs of a full image upload. See pio_save_elf.py.
import datetime
import hashlib
import os
import re
import shutil
import subprocess

KEEP = 5


def _sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def _git_commit(repo):
    try:
        rev = subprocess.check_output(["git", "-C", repo, "rev-parse", "--short", "HEAD"], stderr=subprocess.DEVNULL).decode().strip()
        dirty = subprocess.call(["git", "-C", repo, "diff", "--quiet", "HEAD"], stderr=subprocess.DEVNULL) != 0
        return rev + ("-dirty" if dirty else "")
    except Exception:
        return "?"


def save(elf, port, project_dir, pioenv):
    """saves the ELF of an upload to port (project_dir: targets/esp-idf or targets/recovery)"""
    if not port or not os.path.isfile(elf):
        print("save_elf: no upload port or no ELF, not saved")
        return
    repo = os.path.normpath(os.path.join(project_dir, "..", ".."))
    project = os.path.basename(os.path.normpath(project_dir))  # esp-idf / recovery
    base = os.path.join(repo, "secrets", "flashed")
    device_dir = os.path.join(base, re.sub(r"[^A-Za-z0-9._-]", "_", port))
    store_dir = os.path.join(base, "_elf")
    os.makedirs(device_dir, exist_ok=True)
    os.makedirs(store_dir, exist_ok=True)

    sha = _sha256(elf)
    stored = os.path.join(store_dir, sha[:16] + ".elf")
    if not os.path.isfile(stored):
        shutil.copyfile(elf, stored)

    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    prefix = "%s_%s_" % (project, pioenv)
    dest = os.path.join(device_dir, "%s%s_%s.elf" % (prefix, stamp, sha[:8]))
    try:
        os.link(stored, dest)  # NTFS and others: no second copy
    except OSError:
        shutil.copyfile(stored, dest)

    with open(os.path.join(device_dir, "flashed.log"), "a", encoding="utf-8") as f:
        f.write("%s  %s  %s  sha256 %s  git %s\n" % (stamp, project, pioenv, sha, _git_commit(repo)))

    # the newest KEEP of this project/env on this device
    old = sorted(n for n in os.listdir(device_dir) if n.startswith(prefix) and n.endswith(".elf"))
    for name in old[:-KEEP]:
        os.remove(os.path.join(device_dir, name))
    # builds that no device file uses anymore
    used = set()
    for d in os.listdir(base):
        if d != "_elf" and os.path.isdir(os.path.join(base, d)):
            used.update(n.rsplit("_", 1)[-1][:8] for n in os.listdir(os.path.join(base, d)) if n.endswith(".elf"))
    for name in os.listdir(store_dir):
        if name[:8] not in used:
            try:
                os.remove(os.path.join(store_dir, name))
            except OSError:
                pass
    print("save_elf: %s (sha256 %s)" % (os.path.relpath(dest, repo), sha[:16]))

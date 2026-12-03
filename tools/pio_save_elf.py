# Saves the ELF of every successful upload, per device, to decode its coredump later (a coredump can only be decoded
# with exactly the ELF that ran: esp_app_desc_t app_elf_sha256 = the SHA256 of this file).
#
#   secrets/flashed/<upload port>/<project>_<env>_<YYYYMMDD-HHMMSS>_<sha8>.elf   e.g. secrets/flashed/192.168.50.28/
#   secrets/flashed/<upload port>/flashed.log    one line per upload: time, project, env, ELF sha256, git commit
#   secrets/flashed/_elf/<sha16>.elf              each build once (~30 MB), the device files are hard links to it
#
# The port is the IP for espota/HTTP uploads (one folder per device), for a serial upload the COM port (then the
# folder says which port, not which board). KEEP ELF files per project/env and device, the older ones are removed,
# and a build no device file uses anymore is removed from _elf. secrets/ is in .gitignore.
# post: script of targets/esp-idf and targets/recovery; runs only when the upload succeeded.
Import("env")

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


def _save_elf(source, target, env):
    port = env.subst("$UPLOAD_PORT")
    elf = os.path.join(env.subst("$BUILD_DIR"), env.subst("$PROGNAME") + ".elf")
    if not port or not os.path.isfile(elf):
        print("save_elf: no upload port or no ELF, not saved")
        return
    project_dir = env.subst("$PROJECT_DIR")
    repo = os.path.normpath(os.path.join(project_dir, "..", ".."))
    project = os.path.basename(os.path.normpath(project_dir))  # esp-idf / recovery
    pioenv = env.subst("$PIOENV")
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


env.AddPostAction("upload", _save_elf)

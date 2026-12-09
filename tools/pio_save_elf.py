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

import os
import sys

sys.path.insert(0, os.path.join(env.subst("$PROJECT_DIR"), "..", "..", "tools"))
import dalhal_save_elf


def _save_elf(source, target, env):
    elf = os.path.join(env.subst("$BUILD_DIR"), env.subst("$PROGNAME") + ".elf")
    dalhal_save_elf.save(elf, env.subst("$UPLOAD_PORT"), env.subst("$PROJECT_DIR"), env.subst("$PIOENV"))


env.AddPostAction("upload", _save_elf)

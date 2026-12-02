# espota uploads: a shorter wait for the answer to the invitation (espota.py --timeout, default 10 s, 10 tries).
# DALHAL with the recovery layout does not answer the invitation: it restarts into the recovery updater, which
# answers the next one. With 10 s every upload waited 10 s for nothing; with 3 s the recovery still has 30 s to
# come up. The transfer itself has its own fixed timeouts in espota.py, this changes only the invitation.
# post: script, the platform sets UPLOADERFLAGS in its main script (and switches to espota for an IP port).
Import("env")

if "espota" in env.subst("$UPLOADER"):
    env.Append(UPLOADERFLAGS=["--timeout", "3"])

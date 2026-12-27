"""
Uploads a Teensy firmware (the Intel HEX that the build makes) over the network, with the recovery updater
(targets/teensy-recovery/README.md):

  python tools/teensy_http_upload.py <host[:port]> <firmware.hex>                     DALHAL
  python tools/teensy_http_upload.py --target recovery <host[:port]> <recovery.hex>   the updater itself

DALHAL: the updater receives it. When DALHAL runs, an empty POST /update makes it restart into the updater
(GET /info answers {"recovery": ...} there), then the file goes to the updater's POST /update; it writes the app
area and starts the new firmware, this script waits until DALHAL (not the updater) answers again.
The updater: the running DALHAL writes it (POST /update?target=recovery) and stays running.

Used by tools/pio_teensy.py (and the updater build) when upload_port is an IP or host name, USB otherwise.
Standard library only.
"""
import http.client
import json
import os
import socket
import sys
import time


def split_host(target):
    target = target.strip()
    for prefix in ("http://", "https://"):
        if target.startswith(prefix):
            target = target[len(prefix):]
    target = target.rstrip("/")
    if ":" in target:
        host, port = target.rsplit(":", 1)
        return host, int(port)
    return target, 80


def recovery_info(host, port, timeout=3):
    """the /info JSON of the updater, None for DALHAL (or no answer: raises OSError)"""
    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        conn.request("GET", "/info")
        r = conn.getresponse()
        body = r.read()
        if r.status != 200:
            return None
        try:
            obj = json.loads(body.decode("utf-8", "replace"))
        except ValueError:
            return None
        return obj if isinstance(obj, dict) and "recovery" in obj else None
    finally:
        conn.close()


def wait_for(host, port, seconds, want_updater):
    """waits until the updater (want_updater) or DALHAL answers; the info JSON / True, or None"""
    end = time.time() + seconds
    while time.time() < end:
        try:
            info = recovery_info(host, port, timeout=2)
            if want_updater and info is not None:
                return info
            if not want_updater and info is None:
                return True
        except (OSError, http.client.HTTPException):
            pass
        time.sleep(1)
    return None


def post(host, port, path, file_path=None):
    """POST with the file as the body (or empty); (status, text)"""
    size = os.path.getsize(file_path) if file_path else 0
    conn = http.client.HTTPConnection(host, port, timeout=180)  # the device writes flash while receiving
    try:
        conn.connect()
        # no Nagle: the device's lwIP ACKs every second segment, a held back partial segment waited for its timer
        conn.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        conn.putrequest("POST", path)
        conn.putheader("Content-Type", "application/octet-stream")
        conn.putheader("Content-Length", str(size))
        conn.endheaders()
        if file_path:
            sent, last = 0, -1
            with open(file_path, "rb") as f:
                while True:
                    chunk = f.read(64 * 1024)
                    if not chunk:
                        break
                    conn.send(chunk)
                    sent += len(chunk)
                    pct = sent * 100 // size
                    if pct // 10 != last // 10:
                        last = pct
                        print("  %3u %%" % pct, flush=True)
        resp = conn.getresponse()
        return resp.status, resp.read().decode("utf-8", "replace").strip()
    finally:
        conn.close()


def upload_app(host, port, path):
    t_start = time.time()
    try:
        info = recovery_info(host, port)
    except (OSError, http.client.HTTPException) as e:
        print("The device does not answer: %s" % e)
        return 1
    if info is None:
        print("DALHAL runs: restarting it into the recovery updater ...", flush=True)
        try:
            status, text = post(host, port, "/update")
        except (OSError, http.client.HTTPException) as e:
            print("Failed: %s" % e)
            return 1
        print("Device: %u %s" % (status, text))
        if status != 503:
            print("No recovery updater on this device (an old firmware?): upload firmware_full.hex once (USB, or the"
                  " network upload of the old firmware), see targets/teensy-recovery/README.md")
            return 1
        info = wait_for(host, port, 30, want_updater=True)
        if info is None:
            print("The updater does not answer after 30 s (check it on USB serial; the program button + USB always works).")
            return 1
    print("Recovery updater: %s %s, app: %s" % (info.get("recovery"), info.get("recoveryVersion", ""), info.get("app", "?")))

    size = os.path.getsize(path)
    print("Uploading %s (%u bytes) to http://%s:%u/update" % (path, size, host, port))
    t_up = time.time()
    try:
        status, text = post(host, port, "/update", path)
    except (OSError, http.client.HTTPException) as e:
        print("Upload failed: %s (the updater stays, send it again)" % e)
        return 1
    t_sent = time.time()
    print("Device: %u %s" % (status, text))
    print("Upload + check: %.1f s" % (t_sent - t_up))
    if status != 200:
        return 1
    print("Waiting for the new firmware ...", flush=True)
    time.sleep(2)
    if wait_for(host, port, 60, want_updater=False):
        print("DALHAL answers again, %.1f s after the upload, %.1f s in all." % (time.time() - t_sent, time.time() - t_start))
        return 0
    print("DALHAL does not answer after 60 s: if it does not confirm itself (network up) within 3 starts, the updater"
          " comes back (http://%s/)." % host)
    return 1


def upload_recovery(host, port, path):
    try:
        if recovery_info(host, port) is not None:
            print("The device runs the recovery updater: it can not rewrite itself, start DALHAL first (POST /boot)")
            return 1
    except (OSError, http.client.HTTPException) as e:
        print("The device does not answer: %s" % e)
        return 1
    size = os.path.getsize(path)
    print("Uploading %s (%u bytes) to DALHAL http://%s:%u/update?target=recovery" % (path, size, host, port))
    try:
        status, text = post(host, port, "/update?target=recovery", path)
    except (OSError, http.client.HTTPException) as e:
        print("Upload failed: %s" % e)
        return 1
    print("Device: %u %s" % (status, text))
    return 0 if status == 200 else 1


def main():
    args = sys.argv[1:]
    target = "app"
    if len(args) >= 2 and args[0] == "--target":
        target = args[1]
        args = args[2:]
    if len(args) != 2 or target not in ("app", "recovery"):
        print(__doc__)
        return 2
    host, port = split_host(args[0])
    return (upload_recovery if target == "recovery" else upload_app)(host, port, args[1])


if __name__ == "__main__":
    sys.exit(main())

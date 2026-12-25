"""
Uploads a Teensy firmware (the Intel HEX that the build makes) over the network to a running DALHAL:
POST http://<host>/update (ports/teensy/ArduinoOTA). The device checks the file before it replaces its firmware,
then restarts; this script waits until the device answers again.

  python tools/teensy_http_upload.py <host[:port]> <firmware.hex>

Used by tools/pio_teensy.py when upload_port is an IP or host name (pio run -e teensy41 -t upload
--upload-port 192.168.1.50), USB otherwise. Standard library only.
"""
import http.client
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


def wait_for_device(host, port, seconds):
    end = time.time() + seconds
    while time.time() < end:
        try:
            conn = http.client.HTTPConnection(host, port, timeout=2)
            conn.request("GET", "/")
            conn.getresponse().read()
            conn.close()
            return True
        except OSError:
            time.sleep(1)
        except http.client.HTTPException:
            time.sleep(1)
    return False


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    host, port = split_host(sys.argv[1])
    path = sys.argv[2]
    size = os.path.getsize(path)
    print("Uploading %s (%u bytes) to http://%s:%u/update" % (path, size, host, port))

    t_start = time.time()
    conn = http.client.HTTPConnection(host, port, timeout=180)  # the device writes flash while receiving
    try:
        conn.connect()
        # no Nagle: the device's lwIP ACKs every second segment, a held back partial segment waited for its timer
        conn.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        conn.putrequest("POST", "/update")
        conn.putheader("Content-Type", "application/octet-stream")
        conn.putheader("Content-Length", str(size))
        conn.endheaders()
        sent = 0
        last = -1
        with open(path, "rb") as f:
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
        body = resp.read().decode("utf-8", "replace").strip()
    except (OSError, http.client.HTTPException) as e:
        print("Upload failed: %s" % e)
        return 1
    finally:
        conn.close()

    t_sent = time.time()
    print("Device: %u %s" % (resp.status, body))
    print("Upload + check: %.1f s" % (t_sent - t_start))
    if resp.status != 200:
        return 1

    print("Waiting for the device to restart ...", flush=True)
    time.sleep(3)  # the copy of the new image takes a few seconds, the old firmware still answers before it
    if wait_for_device(host, port, 60):
        print("The device answers again, %.1f s after the upload (copy + restart + network), %.1f s in all."
              % (time.time() - t_sent, time.time() - t_start))
        return 0
    print("The device does not answer after 60 s (check it on USB serial; the program button + USB always works).")
    return 1


if __name__ == "__main__":
    sys.exit(main())

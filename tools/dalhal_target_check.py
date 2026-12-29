# Upload guard: before an OTA upload (an IP as upload port) the device is asked what it runs ("system/info" over the
# WebSocket API, ws://<ip>/ws) and the upload is refused when its build env is not the env being uploaded. The
# firmware is per env (the cfg is on the device), so a matching env is the right firmware; another env is another
# board (flash size, PSRAM, GPIO list) or another chip: the wrong device was chosen.
#   matching env                  -> ok
#   another env                   -> refused, the message names the device (env, chip, MAC, version)
#   recovery updater answering    -> ok with a warning (it can not tell its board)
#   no answer at all              -> ok with a warning (offline: the build goes on, an upload fails by itself)
#   answers without a build env   -> refused (an old firmware)
# Runs before the build: for an upload, and for a plain build when the env has an IP as upload_port (the port
# chosen in the VS Code status bar is only given to the upload).
# Skip it (e.g. moving a board to another env on purpose, an old firmware without "system/info"):
#   set the environment variable DALHAL_SKIP_TARGET_CHECK=1 (Windows: set DALHAL_SKIP_TARGET_CHECK=1 in the
#   terminal that runs pio, or in the VS Code task env).
# Serial ports (COMx) are not checked: the board is on the desk.
# Plain Python, no websocket package needed (PlatformIO's Python has none): a minimal RFC 6455 client.

import base64
import json
import os
import re
import socket
import struct

SKIP_VAR = "DALHAL_SKIP_TARGET_CHECK"
TIMEOUT_S = 3.0  # also the extra wait of a build when the device is offline


def is_ip(port):
    return bool(re.match(r"^\d{1,3}(\.\d{1,3}){3}$", port or ""))


def _recv_exact(sock, n):
    data = b""
    while len(data) < n:
        chunk = sock.recv(n - len(data))
        if not chunk:
            raise ConnectionError("connection closed")
        data += chunk
    return data


def _read_frame(sock):
    b0, b1 = _recv_exact(sock, 2)
    opcode = b0 & 0x0F
    length = b1 & 0x7F
    if length == 126:
        length = struct.unpack(">H", _recv_exact(sock, 2))[0]
    elif length == 127:
        length = struct.unpack(">Q", _recv_exact(sock, 8))[0]
    if b1 & 0x80:  # masked (a server does not mask, but be safe)
        mask = _recv_exact(sock, 4)
        payload = bytearray(_recv_exact(sock, length))
        for i in range(length):
            payload[i] ^= mask[i % 4]
        return opcode, bytes(payload)
    return opcode, _recv_exact(sock, length)


def _send_text(sock, text):
    payload = text.encode("utf-8")
    mask = os.urandom(4)
    header = bytes([0x81])
    if len(payload) < 126:
        header += bytes([0x80 | len(payload)])
    else:
        header += bytes([0x80 | 126]) + struct.pack(">H", len(payload))
    masked = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
    sock.sendall(header + mask + masked)


def _ws_system_info(ip):
    """the "system/info" JSON of a DALHAL device, None when it does not answer it"""
    sock = socket.create_connection((ip, 80), timeout=TIMEOUT_S)
    try:
        key = base64.b64encode(os.urandom(16)).decode()
        req = ("GET /ws HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n") % (ip, key)
        sock.sendall(req.encode())
        head = b""
        while b"\r\n\r\n" not in head:
            chunk = sock.recv(1024)
            if not chunk:
                return None
            head += chunk
        if b" 101 " not in head.split(b"\r\n", 1)[0]:
            return None
        _send_text(sock, "system/info")
        chunks = None  # a chunked answer: {"type":"start_chunked"} binary frames {"type":"end_chunked"}
        with_id = False  # request ids (docs/API.md): text frames have "id", binary frames start with the id byte
        while True:
            opcode, data = _read_frame(sock)
            if opcode == 0x8:  # close
                return None
            if opcode == 0x2 and chunks is not None:
                chunks.append(data[1:] if with_id else data)
                continue
            if opcode != 0x1:
                continue
            try:
                obj = json.loads(data.decode("utf-8", "replace"))
            except ValueError:
                continue  # e.g. "normal mode"
            if isinstance(obj, dict) and obj.get("type") == "start_chunked":
                chunks = []
                with_id = "id" in obj
                continue
            if isinstance(obj, dict) and obj.get("type") == "end_chunked":
                try:
                    obj = json.loads(b"".join(chunks or []).decode("utf-8", "replace"))
                except ValueError:
                    chunks = None
                    continue
            if isinstance(obj, dict) and isinstance(obj.get("build"), dict):
                return obj
            chunks = None
    finally:
        try:
            sock.close()
        except OSError:
            pass


def _recovery_info(ip):
    """the /info JSON of the recovery updater, None when it is not the updater"""
    try:
        from urllib.request import urlopen
        with urlopen("http://%s/info" % ip, timeout=TIMEOUT_S) as r:
            obj = json.loads(r.read().decode("utf-8", "replace"))
        return obj if isinstance(obj, dict) and "recovery" in obj else None
    except Exception:
        return None


def check(upload_port, expected_env, what="firmware"):
    """(ok, message): may this env be uploaded to the device at upload_port"""
    if os.environ.get(SKIP_VAR, "") not in ("", "0"):
        return True, "target check: skipped (%s set)" % SKIP_VAR
    if not is_ip(upload_port):
        return True, ""  # serial: not checked
    offline = False
    try:
        socket.create_connection((upload_port, 80), timeout=TIMEOUT_S).close()
    except OSError as e:
        offline, info, err = True, None, str(e)  # no TCP at all: the recovery probe would only wait again
    if not offline:
        try:
            info = _ws_system_info(upload_port)
        except (OSError, ConnectionError) as e:
            info = None
            err = str(e)
        else:
            err = "no system/info answer"
    if info is None:
        rec = None if offline else _recovery_info(upload_port)
        if rec is not None:
            return True, ("target check: %s runs the recovery updater (version %s), it can not tell its board: "
                          "make sure [%s] is the right env" % (upload_port, rec.get("recovery", "?"), expected_env))
        return True, ("target check: WARNING, %s did not answer system/info (%s): offline or not a DALHAL device, "
                      "the env could not be checked" % (upload_port, err))
    build = info.get("build") or {}
    dev_env = build.get("env", "")
    who = "%s: env %s, %s, MAC %s, version %s (%s %s)" % (
        upload_port, dev_env or "?", info.get("mcu", "?"), info.get("mac", "?"),
        build.get("version", "?"), build.get("date", ""), build.get("time", ""))
    if not dev_env:
        return False, ("target check: %s does not report its build env (old firmware). Upload refused; set %s=1 "
                       "to upload anyway.\n  device %s" % (upload_port, SKIP_VAR, who))
    if dev_env != expected_env:
        return False, ("target check: WRONG DEVICE? %s [%s] is for env '%s', the device runs env '%s'. Upload "
                       "refused (no build started).\n  device %s\n  Choose the right upload port, or set %s=1 when "
                       "the board really moves to this env." % (what, expected_env, expected_env, dev_env, who, SKIP_VAR))
    return True, "target check: OK, %s" % who

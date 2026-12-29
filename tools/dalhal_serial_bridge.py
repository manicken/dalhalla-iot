#!/usr/bin/env python3
"""
DALHAL serial bridge: the web GUI of DALHAL in the browser, talking to a device over its serial port.

    browser  <-- HTTP + WebSocket (127.0.0.1:8080) -->  this bridge  <-- serial port, framed mode -->  device

The bridge looks like a DALHAL device to the browser:
  - it serves the GUI files (APIFrontendFiles/ of the repo, so a GUI change needs no firmware build: edit + F5),
  - /ws is a WebSocket with the same messages as the WebSocket of a device,
  - /ext/<name>/... are the GUI extensions: the local source folder APIFrontendFiles/ext/<name>/ when it exists
    (develop an extension against a real device without a zip), else the files installed on the device
    (/api/ext/<name>/..., read over the serial port with fs/get).
Every WebSocket message goes 1:1 into one frame of the framed serial mode of the device and back
(docs/API.md, "Framed serial mode"). The bridge does not understand the commands, it only routes the answers back
to the browser tab that asked (several tabs work at the same time).

Start (the Python of PlatformIO has everything that is needed, pyserial included):

    ~/.platformio/penv/Scripts/python.exe tools/dalhal_serial_bridge.py COM21
    ~/.platformio/penv/Scripts/python.exe tools/dalhal_serial_bridge.py COM5 --baud 921600

then open http://127.0.0.1:8080/ in the browser. Options:
    --baud N     the speed of a UART (ESP32 with a USB-UART chip) while the framed mode is on (921600: ~90 KB/s
                 instead of ~11 KB/s at 115200). USB ports (Teensy, the USB-Serial/JTAG of C3/C6) ignore it.
    --http N     the port of the browser side (default 8080)
    --host A     the address to listen on (default 127.0.0.1 = only this PC; 0.0.0.0 = the LAN too)
    --device-ext only the extensions installed on the device, as when the GUI is opened on the device itself
                 (default: the repo sources APIFrontendFiles/ext/<name>/ are used before the device copy).
                 The Extensions tab shows for every extension where it was found and which copy is used.
Close a serial monitor on the same port first (a COM port can only be opened once).

What it does by itself:
  - switches the device into the framed mode (system/serial/framed) and pings it every few seconds,
  - notices a device that restarts or is unplugged, and switches it into the framed mode again when it is back;
    the browser tabs are disconnected then and reconnect by themselves (as when a device restarts),
  - adds &chunk=4096 to fs/put commands, so every upload part fits the receive buffer of the device,
  - shows text that the firmware prints between frames (debug output) in this window, prefixed "device:".
Ctrl+C ends it: the device is switched back to text lines first.
"""

import argparse
import base64
import collections
import hashlib
import json
import mimetypes
import os
import queue
import socket
import sys
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

try:
    import serial  # pyserial
except ImportError:
    sys.exit("pyserial is missing: start the bridge with the Python of PlatformIO "
             "(~/.platformio/penv/Scripts/python.exe) or run: pip install pyserial")

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WWW_DIR = os.path.join(REPO, "APIFrontendFiles")       # the GUI files
EXT_DIR = os.path.join(WWW_DIR, "ext")                  # the sources of the extensions

PING_EVERY_S = 3        # a ping to the device this often (the device leaves the framed mode after 60 s without one)
OFFLINE_AFTER_S = 30    # no frame at all for this long: the device is gone (restarted, unplugged); long commands
                        # (a config reload, fs/format erasing a big partition) block the device loop for seconds,
                        # so this is not shorter (a restart or an unplug is seen at once as a lost port anyway)
UPLOAD_CHUNK = 4096     # fs/put parts: must fit the receive buffer of the device ("max" of its answer line, 4200)


# ======================================================================================================
# Frames: SLIP + CRC-16 (the same as src/DALHAL/API/DALHAL_SerialFramed.cpp)
#   on the wire:  END  SLIP( type payload crc_hi crc_lo )  END
#   type 'T' text message, 'B' binary message, 'P' ping/pong, 'X' leave the framed mode
# ======================================================================================================

SLIP_END, SLIP_ESC, SLIP_ESC_END, SLIP_ESC_ESC = 0xC0, 0xDB, 0xDC, 0xDD


def crc16(data, crc=0xFFFF):
    """CRC-16/CCITT-FALSE (poly 0x1021, start value 0xFFFF), the same as the firmware"""
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def encode_frame(frame_type, payload):
    """one frame as bytes for the serial port: frame_type is 'T', 'B', 'P' or 'X', payload bytes"""
    body = bytes([ord(frame_type)]) + payload
    crc = crc16(body)
    body += bytes([crc >> 8, crc & 0xFF])
    # SLIP: the two special bytes inside the frame are replaced by two-byte sequences
    body = body.replace(bytes([SLIP_ESC]), bytes([SLIP_ESC, SLIP_ESC_ESC]))
    body = body.replace(bytes([SLIP_END]), bytes([SLIP_ESC, SLIP_ESC_END]))
    return bytes([SLIP_END]) + body + bytes([SLIP_END])


class FrameDecoder:
    """Collects the received bytes and cuts them into frames at every END byte.
    feed(bytes) returns a list of ('frame', type, payload) for every valid frame and ('text', bytes) for the bytes
    between frames that are not a valid frame (text the firmware printed, or a frame broken on the wire)."""

    def __init__(self):
        self.buf = bytearray()

    def feed(self, data):
        out = []
        for byte in data:
            if byte != SLIP_END:
                self.buf.append(byte)
                continue
            if self.buf:  # END: what was collected since the last END is one frame (or text)
                out.append(self._finish(bytes(self.buf)))
                self.buf.clear()
        return out

    @staticmethod
    def _finish(raw):
        # undo the SLIP escapes (ESC ESC_END -> END, ESC ESC_ESC -> ESC)
        frame = raw.replace(bytes([SLIP_ESC, SLIP_ESC_END]), bytes([SLIP_END]))
        frame = frame.replace(bytes([SLIP_ESC, SLIP_ESC_ESC]), bytes([SLIP_ESC]))
        if len(frame) >= 3 and crc16(frame[:-2]) == (frame[-2] << 8 | frame[-1]):
            return ("frame", chr(frame[0]), frame[1:-2])
        return ("text", raw)


# ======================================================================================================
# Routing: which browser tab gets which answer
#
# The device numbers the commands of its one serial client itself (request ids 1..255, docs/API.md): for every
# message it receives it first answers {"type":"cmd","id":n}, in the order they came in. So the bridge keeps a queue
# of "who sent the next message" and, when a "cmd" comes, knows that id n belongs to the tab at the front of that
# queue. All later messages with "id":n (text) or the first byte n (binary) go to that tab, until {"type":"done"}.
# Id 0 and messages without an id (log messages) go to every tab.
# ======================================================================================================

class Router:
    def __init__(self):
        self.lock = threading.Lock()
        self.clients = set()                    # the open WebSocket connections (and internal requests)
        self.waiting = collections.deque()      # the senders of the messages that have no "cmd" answer yet
        self.by_id = {}                         # request id -> the client that sent that command
        self.current = None                     # the id of the command the device runs now (for plain text answers)
        self.link = None                        # the DeviceLink, set in main()

    def add(self, client):
        with self.lock:
            self.clients.add(client)

    def remove(self, client):
        with self.lock:
            self.clients.discard(client)        # answers that still come for it are dropped

    def from_client(self, client, is_binary, payload):
        """a message of a browser tab (or of the bridge itself) to the device"""
        if not is_binary:
            text = payload.decode("utf-8", "replace")
            # an upload over the serial port: smaller parts than over the network (the receive buffer of the device)
            if text.startswith("fs/put/") and "chunk=" not in text:
                payload = (text + "&chunk=%d" % UPLOAD_CHUNK).encode("utf-8")
        with self.lock:
            # first noted, then sent: the "cmd" answer can not come before the sender is in the queue
            sent = self.link.send_frame("B" if is_binary else "T", payload)
            if sent:
                self.waiting.append(client)
        if not sent:
            # the device is not connected: the sender gets a refusal (the same form as "all ids busy")
            msg = json.dumps({"type": "cmd", "id": 0, "error": "the serial link is down (bridge)"})
            client.send(False, msg.encode())

    def from_device(self, is_binary, payload):
        """a message of the device: to the tab it belongs to, or to all"""
        with self.lock:
            if is_binary:
                req_id = payload[0] if payload else 0
                targets = self._for_id(req_id)
            else:
                targets = self._route_text(payload)
            targets = [c for c in targets if c in self.clients]
        for client in targets:                  # sent outside the lock: a slow tab does not hold up the others
            client.send(is_binary, payload)

    def _for_id(self, req_id):
        if req_id == 0:
            return list(self.clients)
        client = self.by_id.get(req_id)
        return [client] if client else []

    def _route_text(self, payload):
        try:
            msg = json.loads(payload)
        except ValueError:
            msg = None
        if not isinstance(msg, dict):
            # plain text (e.g. "wifi/set_b64/OK"): the answer of the command that runs now
            client = self.by_id.get(self.current) if self.current else None
            return [client] if client else list(self.clients)
        req_id = msg.get("id")
        if msg.get("type") == "cmd":
            sender = self.waiting.popleft() if self.waiting else None
            if req_id:                          # id 0 = refused (all ids busy): only the sender gets it
                self.by_id[req_id] = sender
                self.current = req_id
            return [sender] if sender else []
        if req_id is None:                      # pushed to everyone (log messages)
            return list(self.clients)
        targets = self._for_id(req_id)
        if msg.get("type") == "done" and req_id:
            self.by_id.pop(req_id, None)
            if self.current == req_id:
                self.current = None
        return targets

    def reset(self):
        """the device restarted or is gone: nothing that was open comes back. The tabs are closed, so they
        reconnect and load their state again (the same as when a device restarts)."""
        with self.lock:
            clients = list(self.clients)
            self.waiting.clear()
            self.by_id.clear()
            self.current = None
        for client in clients:
            client.close()


# ======================================================================================================
# The serial link to the device
# ======================================================================================================

def open_port(name):
    """Opens the serial port at 115200 WITHOUT restarting the device.
    pyserial turns DTR and RTS on when it opens a port. On ESP32 / ESP8266 boards with a USB-UART chip those two lines
    drive EN (reset) and IO0 (boot mode) for the automatic flashing, so a plain open restarts the board. Set to off
    before the open, the lines never move. (Teensy and the USB-Serial/JTAG of C3/C6 have no such wiring.)"""
    ser = serial.Serial()
    ser.port = name
    ser.baudrate = 115200
    ser.timeout = 0.05
    ser.dtr = False
    ser.rts = False
    ser.open()
    return ser


class DeviceLink:
    """Opens the serial port, switches the device into the framed mode, reads its frames (in a thread of its
    own), pings it, and starts over when the device restarts or the port disappears."""

    def __init__(self, port, baud, router):
        self.port_name = port
        self.baud = baud                        # the framed mode speed (0 = stay at 115200)
        self.router = router
        self.ser = None
        self.write_lock = threading.Lock()      # one frame at a time on the wire
        self.online = False
        self.last_frame = 0.0                   # time of the last valid frame of the device
        self.stopping = False

    # ---- sending ----

    def send_frame(self, frame_type, payload=b""):
        """False when the device is not connected (the message is not sent)"""
        if not self.online and frame_type in ("T", "B"):
            return False
        try:
            with self.write_lock:
                self.ser.write(encode_frame(frame_type, payload))
            return True
        except (serial.SerialException, OSError, AttributeError):
            return False

    # ---- starting the framed mode ----

    def _open(self):
        """opens the port at 115200 (the speed of the text lines), retries until the port is there"""
        while not self.stopping:
            try:
                self.ser = open_port(self.port_name)
                return True
            except serial.SerialException as e:
                print("bridge: %s can not be opened (%s), retrying ..." % (self.port_name, e))
                time.sleep(2)
        return False

    def _leave_framed(self):
        """the device may still be in the framed mode (the bridge was restarted): an 'X' frame ends it, at the
        framed speed and at 115200 (whichever the device uses now)"""
        for speed in ([self.baud] if self.baud else []) + [115200]:
            self.ser.baudrate = speed
            self.ser.write(encode_frame("X", b""))
            time.sleep(0.3)
        self.ser.reset_input_buffer()

    def _handshake(self):
        """system/serial/framed as a text line, wait for its answer line, then a ping in the framed mode"""
        self._leave_framed()
        cmd = "system/serial/framed" + ("/%d" % self.baud if self.baud else "")
        self.ser.write(("\r\n" + cmd + "\n").encode())
        answer, lines, t0 = None, b"", time.time()
        while answer is None and time.time() - t0 < 3:
            lines += self.ser.read(512)
            for line in lines.split(b"\n"):
                if b'"framed":1' in line:
                    answer = json.loads(line[line.index(b"{"):].strip().decode())
        if answer is None:
            return False
        if answer.get("baud"):
            self.ser.baudrate = answer["baud"]   # the device has switched after its answer line
        self.ser.write(encode_frame("P", b"bridge"))
        decoder, t0 = FrameDecoder(), time.time()
        while time.time() - t0 < 2:
            for item in decoder.feed(self.ser.read(256)):
                if item[0] == "frame" and item[1] == "P":
                    print("bridge: device on %s in the framed mode (%s)"
                          % (self.port_name, "%d baud" % answer["baud"] if answer.get("baud") else "speed unchanged"))
                    return True
        return False

    # ---- the thread ----

    def start(self):
        threading.Thread(target=self._run, daemon=True).start()
        threading.Thread(target=self._pinger, daemon=True).start()

    def _run(self):
        while not self.stopping:
            if self.ser is None and not self._open():
                return
            try:
                if not self._handshake():
                    print("bridge: no answer from the device on %s yet (still starting? DALHAL not running? "
                          "wrong port?), retrying ..." % self.port_name)
                    time.sleep(2)
                    continue
                self.online = True
                self.last_frame = time.time()
                self._read_frames()             # returns when the device is gone
            except (serial.SerialException, OSError) as e:
                print("bridge: the serial port is gone (%s)" % e)
                try:
                    self.ser.close()
                except Exception:
                    pass
                self.ser = None
                time.sleep(1)
            if self.online and not self.stopping:   # (ending: the 'X' answer of the device ends _read_frames)
                self.online = False
                print("bridge: the device is gone, the browser tabs are disconnected, connecting again ...")
                self.router.reset()

    def _read_frames(self):
        decoder = FrameDecoder()
        while not self.stopping:
            data = self.ser.read(4096)
            for item in decoder.feed(data):
                if item[0] == "text":
                    show_device_text(item[1])
                    continue
                _, frame_type, payload = item
                self.last_frame = time.time()
                if frame_type in ("T", "B"):
                    self.router.from_device(frame_type == "B", payload)
                elif frame_type == "X":         # the device left the framed mode (it should not by itself)
                    return
                # 'P': a pong, last_frame is enough
            if time.time() - self.last_frame > OFFLINE_AFTER_S:
                return

    def _pinger(self):
        while not self.stopping:
            time.sleep(PING_EVERY_S)
            if self.online:
                self.send_frame("P", b"")

    def stop(self):
        """Ctrl+C: the device back to text lines (and its normal speed)"""
        self.stopping = True
        if self.ser is not None and self.online:
            try:
                self.ser.write(encode_frame("X", b""))
                self.ser.flush()
                time.sleep(0.3)
            except Exception:
                pass


def show_device_text(raw):
    """text the firmware printed between frames, shown in this window"""
    text = raw.decode("utf-8", "replace")
    for line in text.replace("\r", "").split("\n"):
        if line.strip():
            print("device: " + line)


# ======================================================================================================
# The bridge as its own client: reads files of the device (the extensions installed on it)
# ======================================================================================================

class InternalRequest:
    """One command of the bridge itself, routed like the commands of a browser tab: send(), then wait() for the
    binary block of the answer until "done"."""

    def __init__(self, router):
        self.router = router
        self.messages = queue.Queue()

    # the Router calls these as for a WebSocket client
    def send(self, is_binary, payload):
        self.messages.put((is_binary, payload))

    def close(self):
        self.messages.put(None)                 # the device is gone

    def run(self, command, timeout=10):
        """(the dataType of the answer block or None, the bytes of the block). A block is sent as binary frames
        whatever it holds; its end_chunked message says what it was: "binary" (file data) or "json" (an answer
        such as {"status":404,"error":"file not found"})."""
        self.router.add(self)
        try:
            self.router.from_client(self, False, command.encode())
            block, answer, end = bytearray(), None, time.time() + timeout
            while time.time() < end:
                try:
                    item = self.messages.get(timeout=0.2)
                except queue.Empty:
                    continue
                if item is None:
                    break
                is_binary, payload = item
                if is_binary:
                    block += payload[1:]        # [id][data]
                    continue
                try:
                    msg = json.loads(payload)
                except ValueError:
                    continue
                if msg.get("type") == "log":    # pushed to everyone, not part of the answer
                    continue
                if msg.get("type") == "cmd" and msg.get("error"):
                    break
                if msg.get("type") == "end_chunked":
                    answer = msg.get("dataType")
                if msg.get("type") == "done":
                    return answer, bytes(block)
            return None, b""
        finally:
            self.router.remove(self)


def read_device_file(router, path):
    """the content of a file on the LittleFS of the device (fs/get, in parts of 8192), None when it is not there"""
    data, q = bytearray(), urllib.parse.quote(path, safe="")
    while True:
        kind, block = InternalRequest(router).run("fs/get/fs=littlefs&path=%s&offset=%d&len=8192" % (q, len(data)))
        if kind != "binary":                    # an error answer (404: not there) or no answer at all
            return None
        data += block
        if len(block) < 8192:
            return bytes(data)


# ======================================================================================================
# The browser side: HTTP (the GUI files) and the WebSocket /ws
# ======================================================================================================

WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"   # fixed by the WebSocket standard (RFC 6455)


class WsClient:
    """One WebSocket connection of a browser tab (RFC 6455, only what the GUI uses: text, binary, ping, close)."""

    def __init__(self, sock, rfile):
        self.sock = sock
        self.rfile = rfile                      # the reader of the HTTP request (it may already hold bytes)
        self.send_lock = threading.Lock()
        self.open = True

    def send(self, is_binary, payload):
        """a message to the browser (the server does not mask)"""
        header = bytearray([0x80 | (0x2 if is_binary else 0x1)])   # FIN + opcode
        n = len(payload)
        if n < 126:
            header.append(n)
        elif n < 65536:
            header += bytes([126]) + n.to_bytes(2, "big")
        else:
            header += bytes([127]) + n.to_bytes(8, "big")
        try:
            with self.send_lock:
                self.sock.sendall(bytes(header) + payload)
        except OSError:
            self.open = False

    def close(self):
        if self.open:
            self.open = False
            try:
                with self.send_lock:
                    self.sock.sendall(bytes([0x88, 0]))   # a close frame
                self.sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def _read_exact(self, n):
        data = self.rfile.read(n)
        if data is None or len(data) < n:
            raise ConnectionError("closed")
        return data

    def read_message(self):
        """(is_binary, payload) of the next message, None when the connection ends; ping is answered here"""
        parts, msg_binary = [], False
        while True:
            b0, b1 = self._read_exact(2)
            opcode, fin = b0 & 0x0F, b0 & 0x80
            n = b1 & 0x7F
            if n == 126:
                n = int.from_bytes(self._read_exact(2), "big")
            elif n == 127:
                n = int.from_bytes(self._read_exact(8), "big")
            mask = self._read_exact(4) if b1 & 0x80 else None
            data = self._read_exact(n)
            if mask:                            # the browser masks every frame: XOR with the 4 byte key
                key = (mask * (n // 4 + 1))[:n]
                data = (int.from_bytes(data, "big") ^ int.from_bytes(key, "big")).to_bytes(n, "big") if n else b""
            if opcode == 0x8:                   # close
                return None
            if opcode == 0x9:                   # ping -> pong
                with self.send_lock:
                    self.sock.sendall(bytes([0x8A, len(data)]) + data)
                continue
            if opcode == 0xA:                   # pong
                continue
            if opcode in (0x1, 0x2):
                msg_binary = opcode == 0x2
            parts.append(data)                  # opcode 0 = continuation of a split message
            if fin:
                return msg_binary, b"".join(parts)


class Handler(BaseHTTPRequestHandler):
    router = None                               # set in main()
    device_ext = False                          # --device-ext: only the extensions installed on the device
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):          # no line per request in the window
        pass

    def do_GET(self):
        path = urllib.parse.urlparse(self.path).path
        if path == "/ws":
            return self._websocket()
        if path == "/ext/index.json":
            return self._local_extensions()
        if path.startswith("/ext/"):
            return self._extension_file(path[len("/ext/"):])
        if path.startswith("/fs"):
            # the HTTP file access of a device: the GUI uses fs/... over the WebSocket instead (raw/format of
            # ESP-IDF only exist over HTTP of the device itself)
            return self._send(501, b"not over the serial bridge (the GUI uses fs/... over the WebSocket)", "text/plain")
        if path in ("", "/"):
            path = "/index.html"
        return self._file(WWW_DIR, path.lstrip("/"))

    def do_PUT(self):
        self._send(501, b"not over the serial bridge", "text/plain")

    do_POST = do_DELETE = do_PUT

    # ---- files ----

    def _send(self, status, body, content_type):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")   # the files change while developing (F5 = the new one)
        self.end_headers()
        self.wfile.write(body)

    def _file(self, root, rel):
        full = os.path.normpath(os.path.join(root, rel))
        if not full.startswith(os.path.normpath(root) + os.sep) or not os.path.isfile(full):
            return self._send(404, b"file not found", "text/plain")
        with open(full, "rb") as f:
            body = f.read()
        self._send(200, body, mimetypes.guess_type(full)[0] or "application/octet-stream")

    def _local_extensions(self):
        """where the extensions come from, for the ext-loader and the Extensions tab of the GUI:
        {"source": "repo", "folders": [the extension folders of the repo]}  the repo copy is used first
        {"source": "device", "folders": []}                                 --device-ext: only the device"""
        names = []
        if not self.device_ext and os.path.isdir(EXT_DIR):
            names = sorted(n for n in os.listdir(EXT_DIR)
                           if os.path.isdir(os.path.join(EXT_DIR, n)) and not n.startswith(("_", ".")))
        answer = {"source": "device" if self.device_ext else "repo", "folders": names}
        self._send(200, json.dumps(answer).encode(), "application/json")

    def _extension_file(self, rel):
        """the local source of an extension when it exists (not with --device-ext), else the file installed on the
        device"""
        rel = urllib.parse.unquote(rel)
        if ".." in rel:
            return self._send(404, b"file not found", "text/plain")
        folder = rel.split("/", 1)[0]
        if not self.device_ext and os.path.isdir(os.path.join(EXT_DIR, folder)):
            return self._file(EXT_DIR, rel)
        data = read_device_file(self.router, "/api/ext/" + rel)
        if data is None:
            return self._send(404, b"file not found (neither local nor on the device)", "text/plain")
        self._send(200, data, mimetypes.guess_type(rel)[0] or "application/octet-stream")

    # ---- the WebSocket ----

    def _websocket(self):
        key = self.headers.get("Sec-WebSocket-Key")
        if not key or "websocket" not in self.headers.get("Upgrade", "").lower():
            return self._send(400, b"WebSocket only", "text/plain")
        accept = base64.b64encode(hashlib.sha1((key + WS_GUID).encode()).digest()).decode()
        self.send_response(101, "Switching Protocols")
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", accept)
        self.end_headers()
        self.wfile.flush()
        client = WsClient(self.connection, self.rfile)
        self.router.add(client)
        try:
            while True:
                msg = client.read_message()
                if msg is None:
                    break
                self.router.from_client(client, msg[0], msg[1])
        except (ConnectionError, OSError, ValueError):
            pass
        finally:
            self.router.remove(client)
            client.close()
            self.close_connection = True


# ======================================================================================================

def main():
    ap = argparse.ArgumentParser(description="DALHAL serial bridge: the web GUI over the serial port of a device")
    ap.add_argument("port", help="the serial port of the device, e.g. COM21 or /dev/ttyACM0")
    ap.add_argument("--baud", type=int, default=0, help="UART speed in the framed mode, e.g. 921600 (0 = 115200)")
    ap.add_argument("--http", type=int, default=8080, help="the port of the browser side (default 8080)")
    ap.add_argument("--host", default="127.0.0.1", help="the address to listen on (default 127.0.0.1)")
    ap.add_argument("--device-ext", action="store_true",
                    help="only the extensions installed on the device (not the sources in APIFrontendFiles/ext/)")
    args = ap.parse_args()

    mimetypes.add_type("text/javascript", ".js")   # Windows may map .js to something else from the registry

    router = Router()
    link = DeviceLink(args.port, args.baud, router)
    router.link = link
    Handler.router = router
    Handler.device_ext = args.device_ext

    # the HTTP server of Python allows the address to be used again (SO_REUSEADDR); on Windows that lets a second
    # bridge listen on the same port without an error (and the browser reaches the old one): turned off
    ThreadingHTTPServer.allow_reuse_address = False
    try:
        server = ThreadingHTTPServer((args.host, args.http), Handler)
    except OSError as e:   # checked before the serial port is opened: a second bridge never touches the device
        sys.exit("bridge: port %d can not be used (%s); is another bridge running? (--http <port>)" % (args.http, e))
    link.start()
    server.daemon_threads = True
    print("bridge: the GUI is at http://%s:%d/  (Ctrl+C ends)" % ("127.0.0.1" if args.host == "0.0.0.0" else args.host,
                                                                    args.http))
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        print("bridge: the device goes back to text lines ...")
        link.stop()
        server.server_close()


if __name__ == "__main__":
    main()

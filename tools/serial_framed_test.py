"""
Test of the framed serial mode (docs/API.md, "Framed serial mode") on a device at a serial port:
start, ping, system/info, fs/put + fs/get + fs/delete of a test file /framed_test.bin, exit, text lines again.

  python tools/serial_framed_test.py <port> [size=20000] [baud=0]

baud: system/serial/framed/<baud> (a UART switches to it while the mode is on, USB ports ignore it).
Needs pyserial. Writes and deletes /framed_test.bin on LittleFS of the device.
"""
import sys, time, json, os, serial

END, ESC, ESC_END, ESC_ESC = 0xC0, 0xDB, 0xDC, 0xDD

def crc16(data, crc=0xFFFF):
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc

def enc(t, payload):
    body = bytes([t]) + payload
    c = crc16(body)
    body += bytes([c >> 8, c & 0xFF])
    out = bytearray([END])
    for b in body:
        if b == END: out += bytes([ESC, ESC_END])
        elif b == ESC: out += bytes([ESC, ESC_ESC])
        else: out.append(b)
    out.append(END)
    return bytes(out)

class Link:
    def __init__(self, port):
        # DTR/RTS off before the open: on ESP32/ESP8266 boards they drive EN/IO0, a plain open restarts the board
        self.s = serial.Serial()
        self.s.port, self.s.baudrate, self.s.timeout = port, 115200, 0.05
        self.s.dtr = self.s.rts = False
        self.s.open()
        self.buf = bytearray(); self.esc = False
        self.frames = []; self.noise = []
    def pump(self, secs):
        t = time.time()
        while time.time() - t < secs:
            d = self.s.read(4096)
            if not d: continue
            for b in d:
                if b == END:
                    if self.buf:
                        f = bytes(self.buf)
                        if len(f) >= 3 and crc16(f[:-2]) == (f[-2] << 8 | f[-1]):
                            self.frames.append((chr(f[0]), f[1:-2]))
                        else:
                            self.noise.append(f)
                    self.buf.clear(); self.esc = False
                    continue
                if self.esc:
                    b = END if b == ESC_END else ESC if b == ESC_ESC else b; self.esc = False
                elif b == ESC:
                    self.esc = True; continue
                self.buf.append(b)
    def send(self, t, payload):
        self.s.write(enc(ord(t), payload))
    def take(self):
        f = self.frames; self.frames = []; return f

def request(L, cmd, binary=False, timeout=5):
    """sends one message, returns (texts, bytes of the block) until done"""
    L.send('B' if binary else 'T', cmd if binary else cmd.encode())
    texts, blk, t0 = [], bytearray(), time.time()
    while time.time() - t0 < timeout:
        L.pump(0.05)
        for t, p in L.take():
            if t == 'B':
                blk += p[1:]  # [id][data]
                continue
            if t != 'T': continue
            try: o = json.loads(p)
            except ValueError: texts.append(p); continue
            if o.get('type') == 'log': continue
            texts.append(o)
            if o.get('type') == 'done': return texts, bytes(blk)
    raise RuntimeError('timeout: ' + str(texts))

def check(name, ok, info=''):
    print(('OK  ' if ok else 'FAIL') + ' ' + name + ('  ' + str(info) if info else ''))
    return ok

port = sys.argv[1]; size = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
baud = int(sys.argv[3]) if len(sys.argv) > 3 else 0
L = Link(port)
fails = 0
L.s.write(('system/serial/framed' + ('/%d' % baud if baud else '') + '\n').encode())
t0 = time.time(); line = b''; started = None
while time.time() - t0 < 3 and started is None:
    line += L.s.read(256)
    for l in line.split(b'\n'):
        if b'"framed":1' in l: started = json.loads(l.strip().decode())
fails += not check('start', started is not None and started.get('baud') == baud, started)
if baud: L.s.baudrate = baud
L.send('P', b'hello'); L.pump(0.5)
fr = L.take()
fails += not check('ping', ('P', b'hello') in fr, fr)

texts, blk = request(L, 'system/info')
info = json.loads(blk) if blk else {}
fails += not check('system/info over frames', bool(info.get('build', {}).get('env')), info.get('build', {}).get('env'))
fails += not check('cmd/done with id', texts[0].get('type') == 'cmd' and texts[0].get('id', 0) > 0 and texts[-1].get('type') == 'done')

data = os.urandom(size)
q = 'fs=littlefs&path=%2Fframed_test.bin'
texts, blk = request(L, 'fs/put/' + q + '&size=%d&chunk=4096' % len(data))
ready = json.loads(blk) if blk else {}
fails += not check('fs/put ready, chunk 4096', ready.get("chunk") == 4096, ready)
t1 = time.time()
for off in range(0, len(data), 4096):
    texts, blk = request(L, bytes([1]) + data[off:off + 4096], binary=True)
    last = json.loads(blk)
dt = time.time() - t1
fails += not check('fs/put %d bytes' % size, last.get('status') == 200 and last.get('info') == 'OK', '%s, %.2f s, %.1f KB/s' % (last, dt, size / 1024 / dt))
got = bytearray(); t1 = time.time()
while True:
    texts, blk = request(L, 'fs/get/' + q + '&offset=%d&len=8192' % len(got))
    got += blk
    if len(blk) < 8192: break
dt = time.time() - t1
fails += not check('fs/get equals put', bytes(got) == data, '%d bytes, %.2f s, %.1f KB/s' % (len(got), dt, len(got) / 1024 / dt))
texts, blk = request(L, 'fs/delete/' + q)
fails += not check('fs/delete', json.loads(blk).get('status') == 200)
L.send('X', b''); L.pump(0.5)
if baud: L.s.baudrate = 115200
fr = L.take()
fails += not check('exit', any(t == 'X' for t, _ in fr), fr)
L.s.write(b'system/ver\n'); time.sleep(0.6)
back = L.s.read(4096)
fails += not check('text lines again', b'build_version' in back, back[:120])
print('noise frames (text printed between frames):', len(L.noise))
print('FAILS:', fails)

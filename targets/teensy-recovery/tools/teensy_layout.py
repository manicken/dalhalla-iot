"""Helpers for the Teensy recovery builds (targets/teensy-recovery/README.md), standard library only:
- the flash layout from shared/teensy_boot_layout.h (one source for C and the build scripts)
- Intel HEX read / merge / write (the full image for a USB upload = boot selector + updater + DALHAL)
"""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
RECOVERY_DIR = os.path.dirname(HERE)
LAYOUT_H = os.path.join(RECOVERY_DIR, "shared", "teensy_boot_layout.h")
FLASH_BASE = 0x60000000


def layout(board="teensy41"):
    """{'TB_UPDATER_OFF': 0x10000, ...} for the board (the #if block of ARDUINO_<BOARD>)"""
    text = open(LAYOUT_H, encoding="utf-8").read()
    m = re.search(r"#if defined\(ARDUINO_%s\)(.*?)#(?:else|elif|endif)" % board.upper(), text, re.S)
    if not m:
        raise RuntimeError("%s: no layout for %s" % (LAYOUT_H, board))
    return {k: int(v, 16) for k, v in re.findall(r"#define (TB_\w+)\s+(0x[0-9A-Fa-f]+)", m.group(1))}


def read_hex(path):
    """{absolute address: byte}"""
    data = {}
    base = 0
    with open(path, "r") as f:
        for ln, line in enumerate(f, 1):
            line = line.strip()
            if not line:
                continue
            if not line.startswith(":"):
                raise ValueError("%s:%d: not a HEX line" % (path, ln))
            b = bytes.fromhex(line[1:])
            if sum(b) & 0xFF:
                raise ValueError("%s:%d: HEX checksum" % (path, ln))
            n, addr, typ = b[0], (b[1] << 8) | b[2], b[3]
            payload = b[4:4 + n]
            if typ == 0:
                for i, v in enumerate(payload):
                    data[base + addr + i] = v
            elif typ == 1:
                break
            elif typ == 2:
                base = ((payload[0] << 8) | payload[1]) << 4
            elif typ == 4:
                base = ((payload[0] << 8) | payload[1]) << 16
    return data


def write_hex(path, data):
    """writes {address: byte} as Intel HEX (16 byte records, type 04 for the upper address)"""
    out = []
    upper = None
    addrs = sorted(data)
    i = 0
    while i < len(addrs):
        start = addrs[i]
        chunk = [data[start]]
        j = i + 1
        while j < len(addrs) and addrs[j] == start + len(chunk) and len(chunk) < 16 and \
                (start + len(chunk)) & 0xFFFF != 0:
            chunk.append(data[addrs[j]])
            j += 1
        if start >> 16 != upper:
            upper = start >> 16
            rec = bytes([2, 0, 0, 4, upper >> 8, upper & 0xFF])
            out.append(":" + (rec + bytes([(-sum(rec)) & 0xFF])).hex().upper())
        rec = bytes([len(chunk), (start >> 8) & 0xFF, start & 0xFF, 0]) + bytes(chunk)
        out.append(":" + (rec + bytes([(-sum(rec)) & 0xFF])).hex().upper())
        i = j
    out.append(":00000001FF")
    with open(path, "w", newline="\n") as f:
        f.write("\n".join(out) + "\n")


def merge(out_path, parts):
    """parts: [(hex path, area offset, area size, name)]; each image must stay inside its area"""
    data = {}
    for path, off, size, name in parts:
        d = read_hex(path)
        lo, hi = FLASH_BASE + off, FLASH_BASE + off + size
        bad = [a for a in d if a < lo or a >= hi]
        if bad:
            raise ValueError("%s (%s) has data outside its area 0x%08X-0x%08X (at 0x%08X)" % (path, name, lo, hi, bad[0]))
        data.update(d)
    write_hex(out_path, data)
    return len(data)

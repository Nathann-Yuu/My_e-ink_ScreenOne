#!/usr/bin/env python3
"""Send images and text to the My_e-ink_ScreenOne panel over USB CDC.

The firmware exposes a small line console on its virtual COM port:

    img <x> <y> <w> <h> [fg] [bg] [clear]   start a 1-bpp upload
    data <hex bytes>                append payload (max 64 bytes per line)
    end                             finish and refresh
    text <x> <y> <size> <string>    draw ASCII text
    flush                           push the framebuffer
    clear [b|w] | demo | status

Every command is acknowledged; image data lines are acknowledged one by one,
which also provides the flow control the 1 KB receive FIFO needs.

Requirements: pyserial.  Pillow is optional but needed for PNG/JPG/BMP input;
plain 1-bit PBM (P4) files work without it.

Examples:
    python epd_send.py -p COM7 status
    python epd_send.py -p COM7 demo
    python epd_send.py -p COM7 clear w
    python epd_send.py -p COM7 text "HELLO WORLD" --x 8 --y 8 --size 2
    python epd_send.py -p COM7 image photo.png
    python epd_send.py -p COM7 image logo.pbm --x 20 --y 20 --no-fit
"""

from __future__ import annotations

import argparse
import re
import sys
import time
from pathlib import Path

try:
    import serial  # type: ignore
except ImportError:  # pragma: no cover - report, do not crash
    serial = None

CHUNK = 64   # firmware accepts up to 64 bytes per 'data' line
WINDOW = 6   # lines in flight before waiting for their acks (6 * 133 B < 1 KB RX FIFO)
PANEL_W = 250  # logical size at rot=90
PANEL_H = 122
PROMPT = b"EPD> "  # must not appear in any response text


class Console:
    def __init__(self, port: str, baud: int = 115200, timeout: float = 3.0) -> None:
        if serial is None:
            raise SystemExit("pyserial is missing: pip install pyserial")
        self.timeout = timeout
        self.ser = serial.Serial(port, baud, timeout=0.05)
        self.buf = b""

    def close(self) -> None:
        self.ser.close()

    def read_until_prompt(self, timeout: float | None = None) -> str:
        limit = self.timeout if timeout is None else timeout
        deadline = time.monotonic() + limit
        while True:
            idx = self.buf.find(PROMPT)
            if idx >= 0:
                text = self.buf[:idx]
                self.buf = self.buf[idx + len(PROMPT):]
                return text.decode("ascii", "replace").replace("\r", "")
            if time.monotonic() >= deadline:
                raise TimeoutError(f"no prompt within {limit}s; got {self.buf[-200:]!r}")
            chunk = self.ser.read(4096)
            if chunk:
                self.buf += chunk

    def command(self, line: str, timeout: float | None = None) -> str:
        self.ser.write((line + "\r\n").encode("ascii"))
        self.ser.flush()
        return self.read_until_prompt(timeout)

    def drain(self) -> str:
        """Consume a stale prompt left by boot or a previous command."""
        try:
            return self.read_until_prompt(0.5)
        except TimeoutError:
            return ""


# --------------------------------------------------------------------------- #
# Image conversion
# --------------------------------------------------------------------------- #

def load_pbm(path: Path) -> tuple[int, int, list[list[int]]]:
    data = path.read_bytes()
    if not data.startswith(b"P4"):
        raise SystemExit("only binary PBM (P4) is supported without Pillow")
    fields: list[bytes] = []
    i = 2
    while len(fields) < 2:
        while i < len(data) and data[i:i + 1].isspace():
            i += 1
        if data[i:i + 1] == b"#":
            while i < len(data) and data[i] != 0x0A:
                i += 1
            continue
        start = i
        while i < len(data) and not data[i:i + 1].isspace():
            i += 1
        fields.append(data[start:i])
    i += 1
    w, h = int(fields[0]), int(fields[1])
    stride = (w + 7) // 8
    rows = []
    for y in range(h):
        row = data[i + y * stride: i + (y + 1) * stride]
        rows.append([(row[x >> 3] >> (7 - (x & 7))) & 1 for x in range(w)])
    return w, h, rows  # 1 = black


def load_with_pillow(path: Path, width: int, height: int, fit: bool,
                     dither: bool, threshold: int, invert: bool) -> tuple[int, int, list[list[int]]]:
    try:
        from PIL import Image  # type: ignore
    except ImportError:
        raise SystemExit("Pillow is missing for this format: pip install pillow")

    img = Image.open(path)
    if img.mode in ("RGBA", "LA", "P"):
        img = img.convert("RGBA")
        canvas = Image.new("RGBA", img.size, (255, 255, 255, 255))
        img = Image.alpha_composite(canvas, img)
    img = img.convert("L")
    if fit:
        scale = min(width / img.width, height / img.height)
        size = (max(1, int(img.width * scale)), max(1, int(img.height * scale)))
        img = img.resize(size, Image.LANCZOS)
    else:
        img = img.resize((width, height), Image.LANCZOS)

    # PIL: convert('1') uses Floyd-Steinberg when dither=True.
    if dither:
        bw = img.convert("1", dither=Image.FLOYDSTEINBERG)
    else:
        bw = img.point(lambda p: 255 if p >= threshold else 0).convert("1")

    # PIL 0 = black, 1-bit image: pixel 0 means black. We want 1 = ink.
    rows = []
    for y in range(bw.height):
        row = []
        for x in range(bw.width):
            dark = 1 if bw.getpixel((x, y)) == 0 else 0
            row.append(dark ^ (1 if invert else 0))
        rows.append(row)
    return bw.width, bw.height, rows


def pack_rows(rows: list[list[int]], width: int) -> bytes:
    stride = (width + 7) // 8
    out = bytearray()
    for row in rows:
        buf = bytearray(stride)
        for x, bit in enumerate(row):
            if bit:
                buf[x >> 3] |= 0x80 >> (x & 7)
        out += buf
    return bytes(out)


def center(image_w: int, image_h: int, canvas_w: int, canvas_h: int) -> tuple[int, int]:
    return max(0, (canvas_w - image_w) // 2), max(0, (canvas_h - image_h) // 2)


# --------------------------------------------------------------------------- #
# Commands
# --------------------------------------------------------------------------- #

def cmd_status(con: Console) -> int:
    print(con.command("status").strip())
    return 0


def cmd_demo(con: Console) -> int:
    print(con.command("demo", timeout=20).strip())
    return 0


def cmd_clear(con: Console, color: str) -> int:
    print(con.command(f"clear {color}", timeout=20).strip())
    return 0


def cmd_flush(con: Console) -> int:
    print(con.command("flush", timeout=20).strip())
    return 0


def cmd_text(con: Console, text: str, x: int, y: int, size: int, flush: bool) -> int:
    if size < 1 or size > 8:
        raise SystemExit("size must be 1..8")
    print(con.command(f"text {x} {y} {size} {text}").strip())
    if flush:
        print(con.command("flush", timeout=20).strip())
    return 0


def cmd_image(con: Console, path: Path, x: int, y: int, w: int, h: int,
              fit: bool, dither: bool, threshold: int, invert: bool,
              fg: int, bg: int, clear: bool) -> int:
    if path.suffix.lower() == ".pbm":
        iw, ih, rows = load_pbm(path)
        if (iw, ih) != (w, h):
            raise SystemExit(f"PBM is {iw}x{ih}, expected {w}x{h} (PBM is not rescaled)")
    else:
        iw, ih, rows = load_with_pillow(path, w, h, fit, dither, threshold, invert)

    if fit:
        x, y = center(iw, ih, PANEL_W, PANEL_H)

    payload = pack_rows(rows, iw)
    if len(payload) > 8000:
        raise SystemExit("image payload too large")

    resp = con.command(f"img {x} {y} {iw} {ih} {fg} {bg} {1 if clear else 0}").strip()
    print(resp)
    m = re.search(r"READY (\d+) bytes", resp)
    if not m:
        raise SystemExit("firmware rejected the image header")
    total = int(m.group(1))
    if total != len(payload):
        raise SystemExit(f"size mismatch: panel expects {total}, host has {len(payload)}")

    sent = 0
    started = time.monotonic()
    chunks = [payload[i: i + CHUNK] for i in range(0, total, CHUNK)]
    for base in range(0, len(chunks), WINDOW):
        batch = chunks[base: base + WINDOW]
        # Pipeline a few lines, then collect their ACKs.  Waiting after every
        # single line costs ~62 ms of COM latency on Windows and dominates the
        # upload time; WINDOW lines still fit the firmware's 1 KB RX FIFO.
        con.ser.write(b"".join(("data " + c.hex() + "\r\n").encode("ascii")
                               for c in batch))
        con.ser.flush()
        for _ in batch:
            resp = con.read_until_prompt().strip()
            m = re.search(r"OK (\d+)/(\d+)", resp)
            if not m:
                raise SystemExit(f"upload rejected: {resp}")
            sent = int(m.group(1))
        if sent % (CHUNK * 10) < CHUNK or sent == total:
            print(f"  {sent}/{total} bytes")

    resp = con.command("end", timeout=30).strip()
    print(resp)
    m = re.search(r"crc=([0-9A-Fa-f]{8})", resp)
    if m:
        import zlib
        expect = zlib.crc32(payload) & 0xFFFFFFFF
        got = int(m.group(1), 16)
        if got != expect:
            print(f"CRC MISMATCH: panel {got:08X}, host {expect:08X}", file=sys.stderr)
            return 2
        print(f"CRC ok ({expect:08X})")
    print(f"upload took {time.monotonic() - started:.1f}s")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Send images and text to the e-ink panel")
    ap.add_argument("-p", "--port", required=True, help="serial port, e.g. COM7")
    ap.add_argument("-b", "--baud", type=int, default=115200)
    sub = ap.add_subparsers(dest="action", required=True)

    sub.add_parser("status")
    sub.add_parser("demo")
    sub.add_parser("flush")
    p_clear = sub.add_parser("clear")
    p_clear.add_argument("color", choices=["b", "w"])

    p_text = sub.add_parser("text")
    p_text.add_argument("string")
    p_text.add_argument("--x", type=int, default=8)
    p_text.add_argument("--y", type=int, default=8)
    p_text.add_argument("--size", type=int, default=2)
    p_text.add_argument("--flush", action="store_true")

    p_img = sub.add_parser("image")
    p_img.add_argument("path", type=Path)
    p_img.add_argument("--x", type=int, default=0)
    p_img.add_argument("--y", type=int, default=0)
    p_img.add_argument("--width", type=int, default=PANEL_W)
    p_img.add_argument("--height", type=int, default=PANEL_H)
    p_img.add_argument("--no-fit", action="store_true",
                       help="stretch to --width/--height instead of scaling to fit")
    p_img.add_argument("--dither", action="store_true", help="Floyd-Steinberg instead of threshold")
    p_img.add_argument("--threshold", type=int, default=128)
    p_img.add_argument("--invert", action="store_true")
    p_img.add_argument("--fg", type=int, choices=[0, 1], default=0,
                       help="bit 1 colour: 0 black (default), 1 white")
    p_img.add_argument("--bg", type=int, choices=[0, 1], default=1)
    p_img.add_argument("--no-clear", action="store_true",
                       help="keep the existing framebuffer around the image "
                            "(default: clear the page to the image background)")

    args = ap.parse_args()

    con = Console(args.port, args.baud)
    try:
        con.drain()
        if args.action == "status":
            return cmd_status(con)
        if args.action == "demo":
            return cmd_demo(con)
        if args.action == "flush":
            return cmd_flush(con)
        if args.action == "clear":
            return cmd_clear(con, args.color)
        if args.action == "text":
            return cmd_text(con, args.string, args.x, args.y, args.size, args.flush)
        if args.action == "image":
            return cmd_image(con, args.path, args.x, args.y, args.width, args.height,
                             not args.no_fit, args.dither, args.threshold, args.invert,
                             args.fg, args.bg, not args.no_clear)
    finally:
        con.close()
    return 1


if __name__ == "__main__":
    sys.exit(main())
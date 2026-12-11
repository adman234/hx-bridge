"""List, import and delete the impulse responses stored on the HX Stomp, through the bridge.

    .venv\\Scripts\\python.exe tools\\irs.py                          list them
    .venv\\Scripts\\python.exe tools\\irs.py import cab.wav [--slot N] [--name X] [--replace] [--force]
    .venv\\Scripts\\python.exe tools\\irs.py delete N --expect "name" [--force]

The Stomp stores IRs as 2048 float32 samples at 48 kHz. A .wav (16/24/32-bit PCM or 32/64-bit
float, any rate) is resampled to 48 kHz and cut or padded to 2048 samples; only its first channel
is used. Import picks the first empty slot unless --slot is given; replacing an IR needs --replace.
The bridge refuses to replace or delete an IR that a stored preset uses unless --force is given,
and an IR can't be read back, so keep the .wav files.
"""
from __future__ import annotations

import argparse
import json
import math
import struct
import sys
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

RATE = 48000
SAMPLES = 2048


def read_wav(path: Path) -> tuple[list[float], int]:
    """First channel of a .wav as floats in -1..1, and its sample rate."""
    b = path.read_bytes()
    if b[:4] != b"RIFF" or b[8:12] != b"WAVE":
        sys.exit(f"{path}: not a .wav file")
    fmt = data = None
    i = 12
    while i + 8 <= len(b):
        cid, size = b[i:i + 4], struct.unpack_from("<I", b, i + 4)[0]
        body = b[i + 8:i + 8 + size]
        if cid == b"fmt ":
            fmt = body
        elif cid == b"data":
            data = body
        i += 8 + size + (size & 1)
    if not fmt or data is None:
        sys.exit(f"{path}: no fmt or data chunk")
    tag, ch, rate = struct.unpack_from("<HHI", fmt, 0)
    bits = struct.unpack_from("<H", fmt, 14)[0]
    if tag == 0xFFFE and len(fmt) >= 26:  # WAVE_FORMAT_EXTENSIBLE: the real tag starts the subformat GUID
        tag = struct.unpack_from("<H", fmt, 24)[0]
    width = bits // 8
    frame = width * ch
    n = len(data) // frame
    out = []
    for k in range(n):
        o = k * frame
        if tag == 3 and width == 4:
            v = struct.unpack_from("<f", data, o)[0]
        elif tag == 3 and width == 8:
            v = struct.unpack_from("<d", data, o)[0]
        elif tag == 1 and width == 2:
            v = struct.unpack_from("<h", data, o)[0] / 32768
        elif tag == 1 and width == 3:
            v = int.from_bytes(data[o:o + 3], "little", signed=True) / 8388608
        elif tag == 1 and width == 4:
            v = struct.unpack_from("<i", data, o)[0] / 2147483648
        elif tag == 1 and width == 1:
            v = (data[o] - 128) / 128
        else:
            sys.exit(f"{path}: unsupported format (tag {tag}, {bits} bits)")
        out.append(v)
    return out, rate


def resample(x: list[float], src: int, dst: int, count: int) -> list[float]:
    """The first count samples of x at rate dst (windowed-sinc, low-passed when going down)."""
    if src == dst:
        return (x + [0.0] * count)[:count]
    ratio = src / dst
    cut = min(1.0, dst / src)  # cutoff as a fraction of the source Nyquist
    half = 32
    out = []
    for k in range(count):
        t = k * ratio
        c = int(math.floor(t))
        acc = 0.0
        for j in range(c - half + 1, c + half + 1):
            if 0 <= j < len(x):
                d = t - j
                w = 0.5 + 0.5 * math.cos(math.pi * d / half) if abs(d) < half else 0.0  # Hann window
                s = cut * (math.sin(math.pi * cut * d) / (math.pi * cut * d) if d else 1.0)
                acc += x[j] * s * w
        out.append(acc)
    return out


def get(host: str, path: str):
    with urllib.request.urlopen(f"http://{host}{path}", timeout=30) as r:
        return json.load(r)


def post(host: str, path: str, body: bytes = b"") -> tuple[bool, str]:
    req = urllib.request.Request(f"http://{host}{path}", data=body, method="POST",
                                 headers={"Content-Type": "application/octet-stream"})
    try:
        with urllib.request.urlopen(req, timeout=90) as r:
            return True, r.read().decode().strip()
    except urllib.error.HTTPError as e:
        return False, e.read().decode().strip()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="hx-bridge.local")
    sub = ap.add_subparsers(dest="cmd")
    im = sub.add_parser("import")
    im.add_argument("wav", type=Path)
    im.add_argument("--slot", type=int, help="1-128 (default: the first empty one)")
    im.add_argument("--name", help="default: the file name")
    im.add_argument("--replace", action="store_true", help="allow replacing the IR in --slot")
    im.add_argument("--force", action="store_true", help="even if stored presets use the IR being replaced")
    de = sub.add_parser("delete")
    de.add_argument("slot", type=int)
    de.add_argument("--expect", required=True, help="the IR's name now (from the list)")
    de.add_argument("--force", action="store_true", help="even if stored presets use it")
    a = ap.parse_args()

    irs = get(a.host, "/api/irs?refresh=1")["irs"]
    if a.cmd is None:
        for r in irs:
            print(f"{r['slot']:3}  {r['md5']}  {r['name']}")
        print(f"{len(irs)} of 128 slots used")
        return
    if a.cmd == "delete":
        ok, msg = post(a.host, f"/api/irs/delete?slot={a.slot}&expect={urllib.parse.quote(a.expect)}"
                       + ("&force=1" if a.force else ""))
        print(msg)
        sys.exit(0 if ok else 1)

    used = {r["slot"]: r["name"] for r in irs}
    slot = a.slot or next((i for i in range(1, 129) if i not in used), None)
    if not slot:
        sys.exit("no empty IR slot; give --slot and --replace")
    if slot in used and not a.replace:
        sys.exit(f"slot {slot} holds {used[slot]!r}; add --replace to replace it")
    name = a.name or a.wav.stem
    name = "".join(c for c in name if 32 <= ord(c) < 127).strip()[:63]
    x, rate = read_wav(a.wav)
    samples = resample(x, rate, RATE, SAMPLES)
    peak = max(abs(v) for v in samples) or 1.0
    body = struct.pack(f"<{SAMPLES}f", *samples)
    print(f"{a.wav.name}: {len(x)} samples at {rate} Hz -> {SAMPLES} at {RATE} Hz (peak {peak:.3f})")
    q = f"/api/irs?slot={slot}&name={urllib.parse.quote(name)}&expect={urllib.parse.quote(used.get(slot, ''))}"
    ok, msg = post(a.host, q + ("&force=1" if a.force else ""), body)
    print(msg)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()

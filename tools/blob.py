"""Parse an "l6-helix" preset blob (op 22 result) into its MessagePack sections, and build one.

    .venv\\Scripts\\python.exe tools\\blob.py captures\\<folder>\\blobs\\<file>.bin [--json out.json]
    .venv\\Scripts\\python.exe tools\\blob.py --roundtrip backups\\<folder>   (encode(decode(b)) == b for every .blob)

Layout seen so far (HX Stomp XL fw 3.71): msgpack fixstr "l6-helix\\0", then a
msgpack str16 of N*4 bytes holding u32 LE offsets (absolute, into the blob). Each
section runs from its offset to the next larger offset and is MessagePack.
"""
import argparse
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from decode import mp_decode, jsonable  # noqa: E402

import msgpack  # noqa: E402


def parse(blob: bytes):
    up = msgpack.Unpacker(raw=True)
    up.feed(blob)
    magic = up.unpack()
    table = up.unpack()
    hdr_end = up.tell()
    offs = list(struct.unpack_from(f"<{len(table) // 4}I", table))
    ends = sorted(set(offs + [len(blob)]))
    sections = []
    for i, o in enumerate(offs):
        nxt = min((e for e in ends if e > o), default=len(blob))
        raw = blob[o:nxt]
        val, rest = None, raw
        if raw:
            u = msgpack.Unpacker(raw=True, strict_map_key=False)
            u.feed(raw)
            vals = []
            try:
                while True:
                    vals.append(u.unpack())
            except msgpack.OutOfData:
                pass
            except Exception as e:  # noqa: BLE001
                vals.append(f"<decode error after {u.tell()}B: {e}>")
            from decode import _unraw
            val = _unraw(vals[0] if len(vals) == 1 else vals)
        sections.append(dict(index=i, offset=o, length=len(raw), value=jsonable(val)))
    # The offsets index the entries of one MessagePack map that starts at hdr_end.
    from decode import _unraw
    whole = _unraw(msgpack.unpackb(blob[hdr_end:], raw=True, strict_map_key=False))
    return dict(magic=magic.rstrip(b"\0").decode(errors="replace"), header_end=hdr_end, offsets=offs,
                preset=jsonable(whole), sections=sections)


# ---------------------------------------------------------------- encoder
# The Stomp's own encoding (checked byte for byte against 128 stored presets, fw 3.71): floats are
# always float32, strings over 31 bytes are str16 (never str8), the controller tables 2.0[] are
# int16 and 2.1[][] uint8 whatever their value; everything else takes MessagePack's shortest form.
# The header is fixstr "l6-helix\0" + str16 of 12 u32 LE offsets: the map's start, then where keys
# 0, 1, 3, 4, 2, 5, 6, 7, 10, 12 begin (a missing key points at the end of the blob).
INDEX_KEYS = [None, 0, 1, 3, 4, 2, 5, 6, 7, 10, 12, 12]


def _pack(o, out: bytearray, path=()):
    if o is None:
        out.append(0xC0)
    elif o is True or o is False:
        out.append(0xC3 if o else 0xC2)
    elif isinstance(o, int):
        if path[:2] == (2, 0) and len(path) == 3:
            out += b"\xd1" + struct.pack(">h", o)
        elif path[:2] == (2, 1) and len(path) == 4:
            out += b"\xcc" + struct.pack(">B", o)
        elif 0 <= o < 128:
            out.append(o)
        elif -32 <= o < 0:
            out += struct.pack(">b", o)
        elif o >= 0:
            out += (b"\xcc" + struct.pack(">B", o) if o < 256 else b"\xcd" + struct.pack(">H", o) if o < 65536
                    else b"\xce" + struct.pack(">I", o) if o < 2**32 else b"\xcf" + struct.pack(">Q", o))
        else:
            out += (b"\xd0" + struct.pack(">b", o) if o >= -128 else b"\xd1" + struct.pack(">h", o) if o >= -32768
                    else b"\xd2" + struct.pack(">i", o) if o >= -2**31 else b"\xd3" + struct.pack(">q", o))
    elif isinstance(o, float):
        out += b"\xca" + struct.pack(">f", o)
    elif isinstance(o, (bytes, str)):
        b = o.encode() if isinstance(o, str) else o
        out += bytes([0xA0 | len(b)]) if len(b) < 32 else b"\xda" + struct.pack(">H", len(b))
        out += b
    elif isinstance(o, (list, tuple)):
        out += bytes([0x90 | len(o)]) if len(o) < 16 else b"\xdc" + struct.pack(">H", len(o))
        for i, v in enumerate(o):
            _pack(v, out, path + (i,))
    elif isinstance(o, dict):
        out += bytes([0x80 | len(o)]) if len(o) < 16 else b"\xde" + struct.pack(">H", len(o))
        for k, v in o.items():
            _pack(k, out, ())
            _pack(v, out, path + (k,))
    else:
        raise TypeError(f"can't encode {type(o).__name__} at {path}")


def decode_raw(blob: bytes) -> dict:
    """The preset map with MessagePack types kept (strings as bytes, int keys), for encode()."""
    n = struct.unpack(">H", blob[11:13])[0]
    return msgpack.unpackb(blob[13 + n:], raw=True, strict_map_key=False)


def encode(preset: dict) -> bytes:
    """Build a whole blob from the preset map (key order kept; the Stomp writes 7, 0, 1, 3, 4, 2, 5, 6, 10)."""
    body = bytearray()
    starts = {}
    body += bytes([0x80 | len(preset)]) if len(preset) < 16 else b"\xde" + struct.pack(">H", len(preset))
    for k, v in preset.items():
        starts[k] = len(body)
        _pack(k, body)
        _pack(v, body, (k,))
    hdr = 10 + 3 + 4 * len(INDEX_KEYS)
    offs = [hdr if k is None else hdr + starts[k] if k in starts else hdr + len(body) for k in INDEX_KEYS]
    return b"\xa9l6-helix\0" + b"\xda" + struct.pack(">H", 4 * len(offs)) + struct.pack(f"<{len(offs)}I", *offs) + bytes(body)


def roundtrip(folder: Path) -> int:
    bad = 0
    files = sorted(folder.glob("*.blob"))
    for f in files:
        b = f.read_bytes()
        if encode(decode_raw(b)) != b:
            bad += 1
            print(f"differs: {f.name}")
    print(f"{len(files) - bad}/{len(files)} blobs re-encode byte for byte")
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("blob", type=Path, nargs="?")
    ap.add_argument("--json", type=Path)
    ap.add_argument("--roundtrip", type=Path, metavar="FOLDER")
    a = ap.parse_args()
    if a.roundtrip:
        sys.exit(1 if roundtrip(a.roundtrip) else 0)
    r = parse(a.blob.read_bytes())
    out = a.json or a.blob.with_suffix(".json")
    out.write_text(json.dumps(r, indent=1, ensure_ascii=False), encoding="utf-8")
    print(f"magic {r['magic']}, header ends at {r['header_end']}, {len(r['offsets'])} offsets")
    for k, v in r["preset"].items():
        print(f"  key {k:>3}: {json.dumps(v, ensure_ascii=False)[:150]}")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()

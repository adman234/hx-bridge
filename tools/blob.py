"""Parse an "l6-helix" preset blob (op 22 result) into its MessagePack sections.

    .venv\\Scripts\\python.exe tools\\blob.py captures\\<folder>\\blobs\\<file>.bin [--json out.json]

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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("blob", type=Path)
    ap.add_argument("--json", type=Path)
    a = ap.parse_args()
    r = parse(a.blob.read_bytes())
    out = a.json or a.blob.with_suffix(".json")
    out.write_text(json.dumps(r, indent=1, ensure_ascii=False), encoding="utf-8")
    print(f"magic {r['magic']}, header ends at {r['header_end']}, {len(r['offsets'])} offsets")
    for k, v in r["preset"].items():
        print(f"  key {k:>3}: {json.dumps(v, ensure_ascii=False)[:150]}")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()

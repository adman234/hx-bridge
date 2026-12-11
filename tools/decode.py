"""Decode a capture folder made by capture.ps1 (or a single USBPcap .pcap).

    .venv\\Scripts\\python.exe tools\\decode.py captures\\<folder> [--full] [--all-hubs]

Reads the USBPcap .pcap files directly (no tshark needed), finds the HX device by
its USB device descriptor (VID 0x0E41), and writes next to the capture:
  decoded.txt     human-readable, grouped under the labels typed during capture
  packets.jsonl   one JSON object per transfer, for scripted analysis
  device.txt      device/config descriptors: interfaces, endpoints, max packet sizes
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

try:
    import msgpack
except ImportError:  # decoding still works, just without MessagePack
    msgpack = None

LINE6_VID = 0x0E41
XFER = {0: "iso", 1: "intr", 2: "ctrl", 3: "bulk"}


# ---------------------------------------------------------------- pcap / USBPcap

@dataclass
class UsbPacket:
    ts: float
    bus: int
    dev: int
    ep: int           # endpoint address incl. direction bit
    xfer: int
    from_device: bool  # USBPcap info bit 0: completion travelling up from the device
    status: int
    function: int
    data: bytes
    stage: int | None = None  # control transfers only


def read_pcap(path: Path):
    raw = path.read_bytes()
    if len(raw) < 24:
        return
    magic = raw[:4]
    if magic == b"\xd4\xc3\xb2\xa1":
        e, nano = "<", False
    elif magic == b"\xa1\xb2\xc3\xd4":
        e, nano = ">", False
    elif magic == b"\x4d\x3c\xb2\xa1":
        e, nano = "<", True
    else:
        raise SystemExit(f"{path}: not a classic pcap file (magic {magic.hex()})")
    linktype = struct.unpack_from(e + "I", raw, 20)[0]
    if linktype != 249:
        raise SystemExit(f"{path}: linktype {linktype}, expected 249 (USBPcap)")
    off = 24
    while off + 16 <= len(raw):
        sec, frac, incl, _orig = struct.unpack_from(e + "IIII", raw, off)
        off += 16
        rec = raw[off:off + incl]
        off += incl
        if len(rec) < 27:
            continue  # truncated tail (capture killed mid-write)
        hlen, _irp, status, function, info, bus, dev, ep, xfer, dlen = struct.unpack_from("<HQIHBHHBBI", rec, 0)
        stage = rec[27] if xfer == 2 and hlen >= 28 else None
        data = rec[hlen:hlen + dlen]
        yield UsbPacket(sec + frac / (1e9 if nano else 1e6), bus, dev, ep, xfer, bool(info & 1),
                        status, function, data, stage)


# ---------------------------------------------------------------- USB descriptors

@dataclass
class Endpoint:
    addr: int
    attrs: int
    mps: int

    def __str__(self):
        kind = XFER.get({0: 2, 1: 0, 2: 3, 3: 1}[self.attrs & 3], "?")
        d = "IN " if self.addr & 0x80 else "OUT"
        return f"EP 0x{self.addr:02X} {d} {kind:4} maxpacket {self.mps & 0x7FF}" + (
            f" (x{((self.mps >> 11) & 3) + 1})" if self.mps >> 11 else "")


@dataclass
class Interface:
    num: int
    alt: int
    cls: int
    sub: int
    proto: int
    eps: list = field(default_factory=list)

    @property
    def kind(self):
        if self.cls == 0xFF:
            return "vendor-specific"
        if self.cls == 0x01:
            return {1: "audio control", 2: "audio streaming", 3: "MIDI streaming"}.get(self.sub, "audio")
        return f"class 0x{self.cls:02X}"


def find_device_descriptor(data: bytes):
    for i in range(0, max(0, len(data) - 17)):
        if data[i] == 0x12 and data[i + 1] == 0x01:
            bcd, _c, _s, _p, mps0, vid, pid = struct.unpack_from("<HBBBBHH", data, i + 2)
            return dict(bcdUSB=bcd, mps0=mps0, vid=vid, pid=pid)
    return None


def parse_config(data: bytes):
    """Parse a configuration descriptor blob into interfaces/endpoints."""
    ifaces, cur, i = [], None, 0
    if len(data) < 9 or data[1] != 0x02:
        return None
    while i + 2 <= len(data):
        ln, typ = data[i], data[i + 1]
        if ln < 2:
            break
        if typ == 0x04 and ln >= 9:
            cur = Interface(data[i + 2], data[i + 3], data[i + 5], data[i + 6], data[i + 7])
            ifaces.append(cur)
        elif typ == 0x05 and ln >= 7 and cur is not None:
            cur.eps.append(Endpoint(data[i + 2], data[i + 3], struct.unpack_from("<H", data, i + 4)[0]))
        i += ln
    return ifaces


# ---------------------------------------------------------------- HX protocol

def mp_decode(buf: bytes):
    if msgpack is None:
        return None
    try:
        return msgpack.unpackb(buf, raw=False, strict_map_key=False)
    except Exception:
        pass
    # Some "str" values hold binary data (e.g. the preset blob): decode raw and
    # keep strings that aren't valid UTF-8 as bytes.
    try:
        return _unraw(msgpack.unpackb(buf, raw=True, strict_map_key=False))
    except Exception:
        return None


def _unraw(o):
    if isinstance(o, bytes):
        try:
            return o.decode("utf-8")
        except UnicodeDecodeError:
            return o
    if isinstance(o, dict):
        return {_unraw(k): _unraw(v) for k, v in o.items()}
    if isinstance(o, (list, tuple)):
        return [_unraw(v) for v in o]
    return o


def jsonable(o):
    if isinstance(o, dict):
        return {str(k): jsonable(v) for k, v in o.items()}
    if isinstance(o, (list, tuple)):
        return [jsonable(v) for v in o]
    if isinstance(o, bytes):
        return {"bin": o.hex()}
    return o


def find_msgpack(buf: bytes):
    """Find MessagePack maps in a packet. First the documented spot (length at 20,
    payload at 24), then any offset that decodes to a map with int keys 100-120."""
    found = []
    if len(buf) >= 24:
        plen = struct.unpack_from("<I", buf, 20)[0]
        if 0 < plen <= len(buf) - 24:
            obj = mp_decode(buf[24:24 + plen])
            if obj is not None:
                return [(24, obj)]
    if msgpack is None:
        return found
    for off in range(16, len(buf)):
        b = buf[off]
        if not (0x81 <= b <= 0x8F or b in (0xDE, 0xDF)):
            continue
        up = msgpack.Unpacker(raw=False, strict_map_key=False)
        up.feed(buf[off:])
        try:
            obj = next(up)
        except Exception:
            continue
        if isinstance(obj, dict) and obj and all(isinstance(k, int) and 100 <= k <= 120 for k in obj):
            found.append((off, obj))
            break
    return found


def hx_header(buf: bytes):
    if len(buf) < 12:
        return None
    ln = struct.unpack_from("<H", buf, 0)[0]
    return dict(len=ln, magic=buf[2:4].hex(), src=f"{struct.unpack_from('<H', buf, 4)[0]:04X}",
                dst=f"{struct.unpack_from('<H', buf, 6)[0]:04X}", seq=buf[9], cmd=buf[11],
                arg=struct.unpack_from("<I", buf, 12)[0] if len(buf) >= 16 else None)


MIDI_CIN = {0x8: "NoteOff", 0x9: "NoteOn", 0xB: "CC", 0xC: "PC", 0xE: "PitchBend", 0x4: "SysEx", 0x5: "SysExEnd1",
            0x6: "SysExEnd2", 0x7: "SysExEnd3", 0xF: "Byte"}


def usb_midi(buf: bytes):
    out = []
    for i in range(0, len(buf) - 3, 4):
        cin = buf[i] & 0x0F
        if buf[i:i + 4] == b"\0\0\0\0":
            continue
        out.append(f"{MIDI_CIN.get(cin, hex(cin))} {buf[i + 1:i + 4].hex(' ')}")
    return out


# ---------------------------------------------------------------- main

def hexdump(b: bytes, limit: int | None):
    shown = b if limit is None else b[:limit]
    lines = [f"      {o:04X}  {shown[o:o + 16].hex(' ')}" for o in range(0, len(shown), 16)]
    if limit is not None and len(b) > limit:
        lines.append(f"      ... {len(b) - limit} more bytes (--full to show)")
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("path", type=Path, help="capture folder or .pcap file")
    ap.add_argument("--full", action="store_true", help="full hex dumps instead of the first 64 bytes")
    ap.add_argument("--addr", help="bus:device to decode, if the descriptors weren't captured")
    args = ap.parse_args()

    folder = args.path if args.path.is_dir() else args.path.parent
    pcaps = sorted(args.path.glob("*.pcap")) if args.path.is_dir() else [args.path]
    if not pcaps:
        raise SystemExit(f"no .pcap files in {args.path}")

    markers = []
    mfile = folder / "markers.jsonl"
    if mfile.exists():
        markers = [json.loads(l) for l in mfile.read_text(encoding="utf-8-sig").splitlines() if l.strip()]
        for m in markers:  # guided captures can attach a note to a step
            if m.get("note"):
                m["label"] = f"{m['label']}: {m['note']}"

    # 1. find the HX device in every hub file
    target, packets, desc, configs = None, [], None, []
    for p in pcaps:
        pk = list(read_pcap(p))
        hit = None
        if args.addr:
            b, d = (int(x) for x in args.addr.split(":"))
            if any(x.bus == b and x.dev == d for x in pk):
                hit = (b, d)
        else:
            for x in pk:
                if x.xfer == 2 and x.data:
                    dd = find_device_descriptor(x.data)
                    if dd and dd["vid"] == LINE6_VID:
                        hit, desc = (x.bus, x.dev), dd
                        break
        if hit:
            # A hub restarted by capture-admin.ps1 writes more files (hub3-2.pcap ...): keep them all.
            if target and hit != target:
                print(f"{p.name}: HX device re-enumerated at bus {hit[0]} address {hit[1]}")
            target = hit
            mine = [x for x in pk if (x.bus, x.dev) == hit]
            packets += mine
            print(f"{p.name}: HX device at bus {hit[0]} address {hit[1]}, {len(mine)} USB packets")
        else:
            print(f"{p.name}: no HX device")
    if not target:
        raise SystemExit("HX device not found. Was the Stomp connected and on during the capture?")
    packets.sort(key=lambda x: x.ts)

    for x in packets:
        if x.xfer == 2 and x.data and x.data[1:2] == b"\x02":
            c = parse_config(x.data)
            if c:
                configs.append(c)

    # 2. device.txt
    dev_lines = []
    if desc:
        dev_lines.append(f"VID 0x{desc['vid']:04X}  PID 0x{desc['pid']:04X}  bcdUSB {desc['bcdUSB']:04X}  EP0 maxpacket {desc['mps0']}")
    for c in configs[:1]:
        for itf in c:
            dev_lines.append(f"Interface {itf.num} alt {itf.alt}: {itf.kind} (class {itf.cls:02X}/{itf.sub:02X}/{itf.proto:02X})")
            dev_lines += [f"    {ep}" for ep in itf.eps]
    if not configs:
        dev_lines.append("(no configuration descriptor captured)")
    (folder / "device.txt").write_text("\n".join(dev_lines) + "\n", encoding="utf-8")

    vendor_eps, midi_eps, hid_eps = set(), set(), set()
    for c in configs[:1]:
        for itf in c:
            for ep in itf.eps:
                if itf.cls == 0xFF:
                    vendor_eps.add(ep.addr)
                elif itf.cls == 0x01 and itf.sub == 0x03:
                    midi_eps.add(ep.addr)
                elif itf.cls == 0x03:
                    hid_eps.add(ep.addr)
    if not vendor_eps:
        vendor_eps = {0x01, 0x81}  # OpenHX's values for the Stomp XL

    # 3. transfers: bulk/interrupt payloads (OUT data is in the submit, IN data in the completion)
    # HID reports are polled every few ms; keep only the ones that differ from the last.
    rows, last_hid = [], {}
    for x in packets:
        if x.xfer not in (1, 3) or not x.data:
            continue
        if x.ep in hid_eps:
            if last_hid.get(x.ep) == x.data:
                continue
            last_hid[x.ep] = x.data
        rows.append(x)
    t0 = markers[0]["t"] if markers else (rows[0].ts if rows else 0)

    def section_of(ts):
        lab = "(before first label)"
        for m in markers:
            if m["t"] <= ts:
                lab = m["label"]
        return lab

    # Multi-packet messages: the first packet carries the total payload length at
    # bytes 20-23 and payload from 24; follow-up packets on the same channel and
    # direction carry payload from byte 16. Packet length = u16 at 0, plus 8.
    assembling = {}   # (dir, src, dst) -> dict(need, buf)
    messages = []     # complete MessagePack messages, in order

    def feed_message(x, h, d, kind):
        key = (d, h["src"], h["dst"])
        valid = x.data[:h["len"] + 8]
        st = assembling.get(key)
        if st is not None and len(valid) > 16 and h["cmd"] in (0x04, 0x0C):
            st["buf"] += valid[16:]
            if len(st["buf"]) >= st["need"]:
                del assembling[key]
                return st["buf"][:st["need"]], st["t"]
            return None
        if len(valid) >= 24 and h["cmd"] in (0x04, 0x0C):
            need = struct.unpack_from("<I", valid, 20)[0]
            body = valid[24:]
            if 0 < need and len(body) < need:
                assembling[key] = dict(need=need, buf=bytearray(body), t=x.ts)
                return None
            if 0 < need <= len(body):
                return bytes(body[:need]), x.ts
        return None

    out, jl = [], []
    out.append(f"Capture: {folder.name}\nDevice: bus {target[0]} addr {target[1]}\n" + "\n".join(dev_lines) + "\n")
    current = None
    stats = {}
    for x in rows:
        sec = section_of(x.ts)
        if sec != current:
            current = sec
            out.append(f"\n===== {sec} =====")
        d = "IN " if x.ep & 0x80 else "OUT"
        kind = ("midi" if x.ep in midi_eps else "hx" if x.ep in vendor_eps
                else "hid" if x.ep in hid_eps else "other")
        stats[kind] = stats.get(kind, 0) + 1
        rec = dict(t=round(x.ts - t0, 4), section=sec, dir=d.strip(), ep=f"0x{x.ep:02X}", kind=kind,
                   len=len(x.data), hex=x.data.hex())
        line = f"{x.ts - t0:9.3f}  {d} ep{x.ep:02X} {len(x.data):5}B  "
        if kind == "midi":
            ev = usb_midi(x.data)
            rec["midi"] = ev
            line += "MIDI " + "; ".join(ev)
            out.append(line)
        elif kind == "hid":
            out.append(line + "HID report " + x.data.hex(" "))
        else:
            h = hx_header(x.data)
            rec["hdr"] = h
            if h:
                line += f"seq {h['seq']:3} cmd 0x{h['cmd']:02X} magic {h['magic']} {h['src']}->{h['dst']} arg 0x{(h['arg'] or 0):08X}"
            mp = find_msgpack(x.data)
            if mp:
                rec["msgpack"] = [dict(offset=o, value=jsonable(v)) for o, v in mp]
            out.append(line)
            for o, v in mp:
                out.append(f"      msgpack@{o}: {json.dumps(jsonable(v), ensure_ascii=False)[:2000]}")
            out.append(hexdump(x.data, None if args.full else 64))
            if h and kind == "hx":
                done = feed_message(x, h, d.strip(), kind)
                if done:
                    body, tstart = done
                    val = mp_decode(body)
                    # Save large binary values (preset blobs etc.) as files for analysis.
                    if isinstance(val, dict):
                        for k, v in (val.get(104) if isinstance(val.get(104), dict) else {104: val.get(104)}).items():
                            if isinstance(v, bytes) and len(v) >= 256:
                                bdir = folder / "blobs"
                                bdir.mkdir(exist_ok=True)
                                bf = bdir / f"{tstart - t0:08.3f}-tx{val.get(102)}-{k}.bin"
                                bf.write_bytes(v)
                    m = dict(t=round(tstart - t0, 4), section=sec, dir=d.strip(), src=h["src"], dst=h["dst"],
                             len=len(body), value=jsonable(val) if val is not None else None,
                             hex=None if val is not None else body.hex())
                    messages.append(m)
                    if len(body) > len(x.data) - 24:
                        rec["reassembled"] = m
                        out.append(f"      >>> reassembled {len(body)}B message: "
                                   + (json.dumps(m['value'], ensure_ascii=False)[:3000] if val is not None
                                      else "(not MessagePack) " + body[:64].hex(" ")))
        jl.append(rec)

    # messages.txt: just the conversation, one line per complete message
    ml = []
    cur = None
    for m in messages:
        if m["section"] != cur:
            cur = m["section"]
            ml.append(f"\n===== {cur} =====")
        v = m["value"]
        if isinstance(v, dict) and "100" in v:
            desc = f"REQ tx {v.get('102')} op {v.get('100')} args {json.dumps(v.get('101'), ensure_ascii=False)}"
        elif isinstance(v, dict) and "103" in v:
            desc = f"RSP tx {v.get('102')} status {v.get('103')} result {json.dumps(v.get('104'), ensure_ascii=False)}"
        else:
            desc = json.dumps(v, ensure_ascii=False) if v is not None else f"raw {m['hex'][:120]}"
        if len(desc) > 600 and not args.full:
            desc = desc[:600] + f" ... ({m['len']}B, --full or messages.jsonl for all)"
        ml.append(f"{m['t']:9.3f} {m['dir']:3} {m['src']}->{m['dst']} {desc}")
    (folder / "messages.txt").write_text("\n".join(ml) + "\n", encoding="utf-8")
    with (folder / "messages.jsonl").open("w", encoding="utf-8") as f:
        for m in messages:
            f.write(json.dumps(m, ensure_ascii=False) + "\n")

    (folder / "decoded.txt").write_text("\n".join(out) + "\n", encoding="utf-8")
    with (folder / "packets.jsonl").open("w", encoding="utf-8") as f:
        for r in jl:
            f.write(json.dumps(r, ensure_ascii=False) + "\n")
    print(f"{len(rows)} transfers ({', '.join(f'{k} {v}' for k, v in sorted(stats.items()))})")
    print(f"wrote {folder / 'decoded.txt'}, packets.jsonl, device.txt")


if __name__ == "__main__":
    sys.exit(main())

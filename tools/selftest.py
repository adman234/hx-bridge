"""Self-test for decode.py: builds a fake USBPcap capture and checks the decoder's output.

    .venv\\Scripts\\python.exe tools\\selftest.py
"""
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent


def usbpcap(ts, bus, dev, ep, xfer, from_dev, data, stage=None):
    hlen = 28 if xfer == 2 else 27
    hdr = struct.pack("<HQIHBHHBBI", hlen, 1, 0, 9, 1 if from_dev else 0, bus, dev, ep, xfer, len(data))
    if xfer == 2:
        hdr += bytes([stage if stage is not None else 3])
    rec = hdr + data
    sec = int(ts)
    return struct.pack("<IIII", sec, int((ts - sec) * 1e6), len(rec), len(rec)) + rec


def main():
    dev_desc = bytes([0x12, 0x01, 0x00, 0x02, 0xEF, 0x02, 0x01, 0x40]) + struct.pack("<HH", 0x0E41, 0x4246) + bytes(6)
    cfg = bytes([9, 2, 0, 0, 3, 1, 0, 0xC0, 0])
    cfg += bytes([9, 4, 0, 0, 2, 0xFF, 0, 0, 0]) + bytes([7, 5, 0x01, 2, 0x40, 0, 0]) + bytes([7, 5, 0x81, 2, 0x40, 0, 0])
    cfg += bytes([9, 4, 3, 0, 2, 0x01, 0x03, 0, 0]) + bytes([7, 5, 0x02, 2, 0x40, 0, 0]) + bytes([7, 5, 0x82, 2, 0x40, 0, 0])
    open2 = bytes.fromhex("1A00001801 10EF03 0004000409100000 0100 0200 0A000000 8366CD03E864CCFE6580 0000".replace(" ", ""))
    reply = bytes(20) + struct.pack("<I", 9) + bytes.fromhex("8366CD03E8670068C0") + bytes(3)
    t = 1_800_000_000.0
    pk = [
        usbpcap(t, 1, 7, 0x80, 2, True, dev_desc),
        usbpcap(t + .01, 1, 7, 0x80, 2, True, cfg),
        usbpcap(t + .02, 1, 3, 0x81, 1, True, b"\x01\x02"),  # another device on the hub: must be ignored
        usbpcap(t + 1.0, 1, 7, 0x01, 3, False, open2),
        usbpcap(t + 1.01, 1, 7, 0x81, 3, True, reply),
        usbpcap(t + 2.0, 1, 7, 0x82, 3, True, bytes([0x0C, 0xC0, 0x05, 0x00])),
    ]
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        (d / "hub1.pcap").write_bytes(struct.pack("<IHHiIII", 0xA1B2C3D4, 2, 4, 0, 0, 65535, 249) + b"".join(pk))
        (d / "markers.jsonl").write_text("\n".join(json.dumps(m) for m in [
            {"t": t, "label": "capture start"}, {"t": t + 0.5, "label": "open session"},
            {"t": t + 1.5, "label": "press preset"}]) + "\n")
        r = subprocess.run([sys.executable, str(HERE / "decode.py"), str(d)], capture_output=True, text=True)
        print(r.stdout, r.stderr)
        assert r.returncode in (0, None), r.returncode
        txt = (d / "decoded.txt").read_text(encoding="utf-8")
        rows = [json.loads(l) for l in (d / "packets.jsonl").read_text(encoding="utf-8").splitlines()]
        dev = (d / "device.txt").read_text(encoding="utf-8")
        assert "PID 0x4246" in dev and "vendor-specific" in dev and "MIDI streaming" in dev, dev
        assert len(rows) == 3, rows
        assert rows[0]["section"] == "open session" and rows[0]["hdr"]["seq"] == 4 and rows[0]["hdr"]["cmd"] == 4
        assert rows[0]["msgpack"][0]["value"] == {"102": 1000, "100": 254, "101": {}}, rows[0]
        assert rows[1]["msgpack"][0]["value"]["102"] == 1000, rows[1]
        assert rows[2]["kind"] == "midi" and rows[2]["midi"] == ["PC c0 05 00"] and rows[2]["section"] == "press preset"
        assert "===== press preset =====" in txt
    print("selftest OK")


if __name__ == "__main__":
    main()

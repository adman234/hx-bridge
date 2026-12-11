"""Build the bridge's model catalog from the local HX Edit install and upload it to the device.

    .venv\\Scripts\\python.exe tools\\make_catalog.py [--upload hx-bridge.local] [--check]

The catalog gives the web page block and parameter names for the numeric model ids in
data/model-ids.json. Names, ranges and units come from HX Edit's res\\*.models, which belong
to Line 6: the catalog is built on this PC and sent to the device's flash, never committed or
published. Output: data/catalog.json.gz (data/ is local-only).

Parameter order: a block's value list (preset key 0.22[n].20.11.4) holds the model's ordinary
params in catalog order, then its "@" params (e.g. @mic) in catalog order; @enabled is the
block's on/off (key 10) and is left out. --check verifies this against every captured blob.
"""
import argparse
import glob
import gzip
import json
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RES = Path(r"C:\Program Files (x86)\Line6\HX Edit\res")
# "@" params that are block settings rather than entries in the block's value list.
BLOCK_LEVEL = {"@enabled", "@bypassvolume", "@stereo"}


def load_models():
    models = {}
    for f in sorted(RES.glob("*.models")):
        try:
            for m in json.loads(f.read_text(encoding="utf-8")):
                m["_file"] = f.stem
                models.setdefault(m["symbolicID"], m)
        except Exception as e:  # noqa: BLE001
            print(f"skip {f.name}: {e}", file=sys.stderr)
    return models


def ordered_params(m):
    plain = [p for p in m.get("params", []) if not p["symbolicID"].startswith("@")]
    at = [p for p in m.get("params", []) if p["symbolicID"].startswith("@") and p["symbolicID"] not in BLOCK_LEVEL]
    return plain, at


def build():
    ids = json.loads((ROOT / "data" / "model-ids.json").read_text(encoding="utf-8"))
    models = load_models()
    out, missing = {}, []
    for mid, info in ids.items():
        m = models.get(info["symbolicID"])
        if not m:
            missing.append(info["symbolicID"])
            continue
        plain, at = ordered_params(m)

        def row(p):
            r = [p["name"], p["valueType"], p["min"], p["max"], p.get("displayType") or ""]
            return r

        out[mid] = {"n": m["name"], "c": m["_file"], "np": len(plain), "p": [row(p) for p in plain + at]}
    return {"v": 1, "m": out}, missing


def check(cat):
    sys.path.insert(0, str(ROOT / "tools"))
    from blob import parse  # noqa: E402

    ok = bad = 0
    for f in glob.glob(str(ROOT / "captures" / "*" / "blobs" / "*.bin")):
        try:
            pre = parse(Path(f).read_bytes())["preset"]
        except Exception:  # noqa: BLE001
            continue
        chain = pre.get("0", {}).get("22") or []
        for slot in chain:
            if slot.get("19") != 6:
                continue
            d = slot["20"]
            mid = str(d["24"]["25"])
            e = cat["m"].get(mid)
            if not e:
                continue
            vals = d["11"]
            if e["np"] == vals["3"] and len(e["p"]) == vals["2"] == len(vals["4"]):
                ok += 1
            else:
                bad += 1
                print(f"mismatch {mid} {e['n']}: catalog {e['np']}/{len(e['p'])}, blob {vals['3']}/{vals['2']}")
    print(f"check: {ok} blocks match, {bad} mismatch")
    return bad == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--upload", metavar="HOST")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    cat, missing = build()
    if missing:
        print(f"{len(missing)} ids have no catalog entry: {missing[:5]}")
    raw = json.dumps(cat, separators=(",", ":"), ensure_ascii=False).encode()
    gz = gzip.compress(raw, 9)
    out = ROOT / "data" / "catalog.json.gz"
    out.write_bytes(gz)
    print(f"{len(cat['m'])} models, {len(raw)} B json, {len(gz)} B gzip -> {out}")
    if a.check and not check(cat):
        sys.exit(1)
    if a.upload:
        boundary = "----hxcatalog"
        body = (f"--{boundary}\r\nContent-Disposition: form-data; name=\"file\"; filename=\"catalog.json.gz\"\r\n"
                f"Content-Type: application/gzip\r\n\r\n").encode() + gz + f"\r\n--{boundary}--\r\n".encode()
        req = urllib.request.Request(f"http://{a.upload}/catalog", data=body, method="POST",
                                     headers={"Content-Type": f"multipart/form-data; boundary={boundary}"})
        with urllib.request.urlopen(req, timeout=20) as r:
            print("upload:", r.status, r.read().decode(errors="replace").strip())


if __name__ == "__main__":
    main()

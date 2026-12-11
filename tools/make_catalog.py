"""Build the bridge's model catalog from the local HX Edit install and upload it to the device.

    .venv\\Scripts\\python.exe tools\\make_catalog.py [--upload hx-bridge.local] [--check]

The catalog gives the web page block and parameter names, ranges and display formats for the
numeric model ids. Everything comes from HX Edit's res folder, which belongs to Line 6: the
catalog is built on this PC and sent to the device's flash, never committed or published.
Output: data/catalog.json.gz (ignored by git).

- Helix.sym: a list whose position is the numeric model id (checked against all 250 ids mapped
  from preset exports), with the variant's symbol (e.g. ...Stereo / ...Mono) and its params.
  Mono variants leave out stereo-only params, so the value list is shorter.
- *.models: model names, param names, ranges, defaults and display types, in value order.
- HelixControls.json: per display type, the format (units, choice names) and step sizes.

Parameter order: a block's value list (preset key 0.22[n].20.11.4) holds the variant's plain
params in Helix.sym order, then its "@" params (e.g. @mic) in *.models order, leaving out
@enabled (the block's on/off, key 10), @bypassvolume and @stereo. --check compares value counts
with every captured blob; --sweep compares counts and defaults with the Stomp's op 40 replies.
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
SWEEP = ROOT / "captures" / "model-sweep.json"  # tools/map_models.py sweep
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


def load_sym():
    return json.loads((RES / "Helix.sym").read_text(encoding="utf-8-sig"))


def variant_of(sym, models):
    """(base symbolicID, 'mono' | 'stereo') for a Helix.sym symbol, or (None, None)."""
    if sym in models:
        m = models[sym]
        return sym, ("mono" if m.get("mono", True) else "stereo")
    for suf, var in (("Stereo", "stereo"), ("Mono", "mono")):
        if sym.endswith(suf) and sym[: -len(suf)] in models:
            return sym[: -len(suf)], var
    return None, None


def variant_params(m, var, sym_params, want_np=None):
    """The params in value order for one variant: the plain params in Helix.sym's order (it
    leaves out stereo-only params for mono variants), then the "@" params in *.models order
    (Helix.sym leaves those out). Checked against the Stomp's own defaults (op 40 sweep).

    want_np: the plain-param count the Stomp reported (sweep). A few models have firmware params
    that this rule misses; then Helix.sym's names that *.models lacks and the *.models params
    that Helix.sym leaves out are added, and if the count still differs the list is padded
    with unnamed placeholders."""
    plain, at = ordered_params(m)
    byid = {p["symbolicID"]: p for p in plain}
    if var == "mono":
        at = [p for p in at if not p.get("stereo-only")]
    out = [byid[s] for s in sym_params if s in byid]
    if want_np is None or want_np == len(out):
        return out, at
    ext = [byid.get(s) or {"symbolicID": s, "name": s, "placeholder": True} for s in sym_params]
    listed = set(sym_params)
    for i, p in enumerate(plain):
        if p["symbolicID"] in listed or (var == "mono" and p.get("stereo-only")):
            continue
        prev = plain[i - 1]["symbolicID"] if i else None
        pos = next((j + 1 for j, q in enumerate(ext) if q["symbolicID"] == prev), len(ext))
        ext.insert(pos, p)
    if len(ext) == want_np:
        return ext, at
    out = out[:want_np] + [{"symbolicID": f"#{k + 1}", "name": f"#{k + 1}", "placeholder": True}
                           for k in range(len(out), want_np)]
    return out, at


def sweep_np():
    """Plain-param counts per model id from the op 40 sweep, if it has been run."""
    if not SWEEP.exists():
        return {}
    out = {}
    for mid, rec in json.loads(SWEEP.read_text()).items():
        try:
            out[int(mid)] = rec["result"]["24"]["20"]["11"]["3"]
        except (KeyError, TypeError):
            pass
    return out


def pick(p, key, var):
    return p.get(f"{key}_stereo", p.get(key)) if var == "stereo" else p.get(key)


def load_controls():
    ctl = json.loads((RES / "HelixControls.json").read_text(encoding="utf-8-sig"))

    def resolve(t, depth=0):
        spec = ctl.get(t)
        if spec and "alias" in spec and depth < 8:
            return resolve(spec["alias"], depth + 1)
        return spec

    return resolve


def build():
    models = load_models()
    resolve = load_controls()
    out, used, skipped = {}, set(), []
    nps = sweep_np()
    for mid, e in enumerate(load_sym()):
        base, var = variant_of(e["symbol"], models)
        if not base:
            skipped.append(e["symbol"])
            continue
        m = models[base]
        plain, at = variant_params(m, var, e["parameters"], nps.get(mid))

        def row(p):
            if p.get("placeholder"):  # firmware param HX Edit's models don't describe
                return [p["name"], None, None, None, ""]
            dt = pick(p, "displayType", var) or ""
            used.add(dt)
            return [p["name"], p["valueType"], p["min"], pick(p, "max", var), dt]

        name = (m.get("name_stereo") if var == "stereo" else None) or m["name"]
        out[str(mid)] = {"n": name, "c": m["_file"], "np": len(plain), "p": [row(p) for p in plain + at]}
    d = {t: resolve(t) for t in sorted(used) if t and resolve(t)}
    return {"v": 2, "m": out, "d": d}, skipped


def check_sweep(cat):
    """Compare value counts and defaults with what the Stomp itself reported for each id."""
    if not SWEEP.exists():
        print("no sweep file; run tools/map_models.py sweep first")
        return True
    models = load_models()
    sym = load_sym()
    sweep = json.loads(SWEEP.read_text())
    ok = bad = 0
    for mid, rec in sorted(sweep.items(), key=lambda x: int(x[0])):
        res = rec.get("result")
        if not isinstance(res, dict) or rec.get("reply_status") != 0 or int(mid) >= len(sym):
            continue
        blk = (res.get("24") or {}).get("20") or {}
        vals = (blk.get("11") or {}).get("4")
        if vals is None or mid not in cat["m"]:
            continue
        base, var = variant_of(sym[int(mid)]["symbol"], models)
        plain, at = variant_params(models[base], var, sym[int(mid)]["parameters"], blk["11"]["3"])
        defs = [None if p.get("placeholder") else pick(p, "default", var) for p in plain + at]
        e = cat["m"][mid]
        good = len(vals) == len(defs) == len(e["p"]) and e["np"] == blk["11"]["3"]
        if good:
            for dv, v in zip(defs, vals):
                if dv is None or isinstance(v, bool) or isinstance(dv, bool):
                    continue
                if abs(float(dv) - float(v)) > max(1e-3, 0.02 * abs(float(dv))):
                    good = False
        if good:
            ok += 1
        else:
            bad += 1
            if bad <= 25:
                print(f"sweep mismatch {mid} {sym[int(mid)]['symbol']}: np {e['np']}/{blk['11']['3']}, "
                      f"n {len(e['p'])}/{len(vals)}\n   ours  {defs}\n   stomp {vals}")
    print(f"sweep check: {ok} ids match, {bad} mismatch")
    return bad == 0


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
            # Blocks saved by older firmware can lack params added since (at the end of the
            # plain list); the page lines the "@" params up by the block's own count.
            extra = e["np"] - vals["3"]
            if extra >= 0 and len(e["p"]) - extra == vals["2"] == len(vals["4"]):
                ok += 1
            else:
                bad += 1
                print(f"mismatch {mid} {e['n']}: catalog {e['np']}/{len(e['p'])}, blob {vals['3']}/{vals['2']}")
    print(f"check: {ok} blocks match, {bad} mismatch")
    return bad == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--upload", metavar="HOST")
    ap.add_argument("--check", action="store_true", help="check value counts against captured blobs")
    ap.add_argument("--sweep", action="store_true", help="check counts and defaults against the op 40 sweep")
    a = ap.parse_args()
    cat, skipped = build()
    if skipped:
        print(f"{len(skipped)} Helix.sym entries have no model: {skipped}")
    raw = json.dumps(cat, separators=(",", ":"), ensure_ascii=False).encode()
    gz = gzip.compress(raw, 9)
    out = ROOT / "data" / "catalog.json.gz"
    out.write_bytes(gz)
    print(f"{len(cat['m'])} models, {len(raw)} B json, {len(gz)} B gzip -> {out}")
    if a.check and not check(cat):
        sys.exit(1)
    if a.sweep and not check_sweep(cat):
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

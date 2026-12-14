"""Map numeric model ids by asking the Stomp itself.

    .venv\\Scripts\\python.exe tools\\map_models.py sweep [--host hx-bridge.local] [--slot 2] [--from 0] [--to 1023]
    .venv\\Scripts\\python.exe tools\\map_models.py match [--write]

sweep: with a scratch preset loaded in the edit buffer (CLAUDE TEST; nothing is saved), changes
one block to every model id in turn with op 40 through the bridge's dev endpoint
(/api/req + /api/reply) and stores each reply in captures/model-sweep.json. Op 40's reply holds
the new block's default values. Load another preset afterwards to drop the edits.

match: compares each id's default values with the defaults in HX Edit's res\\*.models (read
locally, never stored in the repo) and lists the models that fit. --write adds the unambiguous
new ones to data/model-ids.json with "source": "sweep".
"""
import argparse
import os
import json
import math
import struct
import sys
import time
import urllib.request
from pathlib import Path

import msgpack

ROOT = Path(__file__).resolve().parent.parent
SWEEP = ROOT / "captures" / "model-sweep.json"
sys.path.insert(0, str(ROOT / "tools"))


def mp_args(slot, model):
    return msgpack.packb({98: slot, 100: {23: False, 25: model, 26: -1}})


def req(host, op, args, ch="editor", timeout=8.0):
    url = f"http://{host}/api/req?ch={ch}&op={op}&args={args.hex()}"
    for _ in range(50):
        try:
            with urllib.request.urlopen(url, timeout=5) as r:
                rid = int(r.read().split()[0])
            break
        except urllib.error.HTTPError as e:
            if e.code != 409:
                raise
            time.sleep(0.1)
    t0 = time.time()
    while time.time() - t0 < timeout:
        time.sleep(0.05)
        with urllib.request.urlopen(f"http://{host}/api/reply", timeout=5) as r:
            parts = r.read().decode().split()
        if int(parts[0]) == rid and parts[1] != "pending":
            status = int(parts[1])
            body = bytes.fromhex(parts[2]) if len(parts) > 2 else b""
            return status, body
    return None, b""


def sweep(a):
    data = json.loads(SWEEP.read_text()) if SWEEP.exists() else {}
    for mid in range(a.frm, a.to + 1):
        if str(mid) in data and not a.redo:
            continue
        st, body = req(a.host, 40, mp_args(a.slot, mid))
        rec = {"status": st}
        if body:
            try:
                rep = msgpack.unpackb(body, strict_map_key=False)
                rec["reply_status"] = rep.get(103)
                rec["result"] = rep.get(104)
            except Exception as e:  # noqa: BLE001
                rec["error"] = str(e)
        data[str(mid)] = rec
        res = rec.get("result") or {}
        blk = (res.get(24) or {}).get(20) or {} if isinstance(res, dict) else {}
        vals = (blk.get(11) or {}).get(4)
        print(mid, st, rec.get("reply_status"), "" if vals is None else f"{len(vals)} values", flush=True)
        if mid % 20 == 0:
            SWEEP.write_text(json.dumps(data, default=repr))
    SWEEP.write_text(json.dumps(data, default=repr))


def g(d, k):
    """Map lookup that works before and after the JSON round trip (int keys become strings)."""
    if not isinstance(d, dict):
        return None
    return d.get(k, d.get(str(k)))


def close(a, b):
    if isinstance(a, bool) or isinstance(b, bool):
        return bool(a) == bool(b)
    a, b = float(a), float(b)
    return math.isclose(a, b, rel_tol=0.02, abs_tol=1e-3)  # HX Edit rounds some defaults (0.7 for 0.707)


def f32(x):
    return struct.unpack("f", struct.pack("f", float(x)))[0] if not isinstance(x, bool) else x


def candidates_for(models):
    """Every (symbolicID, variant) with its expected default list and np."""
    from make_catalog import ordered_params

    out = []
    for sid, m in models.items():
        plain, at = ordered_params(m)
        ps = plain + at
        for variant in ("mono", "stereo"):
            if not m.get(variant, variant == "mono"):
                continue
            key = "default_stereo" if variant == "stereo" else "default"
            if variant == "stereo":
                ps_v = ps
            else:
                ps_v = [p for p in ps if not p.get("stereo-only")]
            plain_v = [p for p in ps_v if not p["symbolicID"].startswith("@")]
            defs = [p.get(key, p.get("default")) for p in ps_v]
            out.append((sid, variant, len(plain_v), defs, m))
    return out


def match(a):
    from make_catalog import load_models

    data = json.loads(SWEEP.read_text())
    models = load_models()
    cands = candidates_for(models)
    ids = json.loads((ROOT / "data" / "model-ids.json").read_text(encoding="utf-8"))
    known = {v["symbolicID"]: k for k, v in ids.items()}
    new, amb, none, agree, disagree = {}, {}, [], 0, []
    for mid, rec in sorted(data.items(), key=lambda x: int(x[0])):
        res = rec.get("result")
        if not isinstance(res, dict) or rec.get("reply_status") != 0:
            continue
        blk = g(g(res, 24), 20) or {}
        p = g(blk, 11) or {}
        vals, n, np_ = g(p, 4) or [], g(p, 2), g(p, 3)
        got = g(g(blk, 24), 25)
        fits = [
            (sid, var)
            for sid, var, cnp, defs, m in cands
            if len(defs) == len(vals) and cnp == np_ and all(d is None or close(f32(d), v) for d, v in zip(defs, vals))
        ]
        # Several models can fit loosely: keep the ones with the most exact matches.
        def exact(defs):
            return sum(1 for d, v in zip(defs, vals) if d is not None and math.isclose(f32(d), v, rel_tol=1e-5, abs_tol=1e-6))

        scored = {}
        for sid, var, cnp, defs, m in cands:
            if (sid, var) in fits:
                scored[sid] = max(scored.get(sid, -1), exact(defs))
        best = max(scored.values(), default=0)
        sids = sorted(s for s, sc in scored.items() if sc == best)
        if mid in ids:
            if ids[mid]["symbolicID"] in sids:
                agree += 1
            else:
                disagree.append((mid, ids[mid]["symbolicID"], sids))
            continue
        if len(sids) == 1:
            new[mid] = sids[0]  # may be the mono/stereo twin of an id already mapped
        elif sids:
            free = [s for s in sids if s not in known]
            if len(free) == 1:
                new[mid] = free[0]
            else:
                amb[mid] = sids
        else:
            none.append((mid, got, len(vals), np_))
    print(f"known ids that agree with the sweep: {agree}; disagree: {len(disagree)}")
    for d in disagree[:20]:
        print("  disagree", d)
    print(f"new unambiguous: {len(new)}; ambiguous: {len(amb)}; no free fit: {len(none)}")
    for mid, s in list(amb.items())[:40]:
        print("  ambiguous", mid, s)
    for x in none[:40]:
        print("  no fit", x)
    if a.write:
        for mid, sid in new.items():
            ids[mid] = {"symbolicID": sid, "seen": 0, "guessed": False, "conflicts": {}, "source": "sweep"}
        ids = dict(sorted(ids.items(), key=lambda x: int(x[0])))
        (ROOT / "data" / "model-ids.json").write_text(json.dumps(ids, indent=1) + "\n", encoding="utf-8")
        print(f"wrote {len(ids)} ids")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    s = sub.add_parser("sweep")
    s.add_argument("--host", default=os.environ.get("HXBRIDGE_HOST", "hx-bridge.local"))
    s.add_argument("--slot", type=int, default=2)
    s.add_argument("--from", dest="frm", type=int, default=0)
    s.add_argument("--to", type=int, default=1023)
    s.add_argument("--redo", action="store_true")
    m = sub.add_parser("match")
    m.add_argument("--write", action="store_true")
    a = ap.parse_args()
    sweep(a) if a.cmd == "sweep" else match(a)


if __name__ == "__main__":
    main()

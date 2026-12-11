"""Build the numeric model id -> symbolicID map.

Pairs every stored preset read during a setlist export (op 4 on channel 1001,
from a decoded capture's messages.jsonl) with the same slot in the exported
.hls file, then matches blocks by their parameter values.

    .venv\\Scripts\\python.exe tools\\modelmap.py captures\\<folder> [more folders...]

Writes data/model-ids.json: {id: {"symbolicID": ..., "seen": n, "conflicts": {...}}}.
"""
import base64
import collections
import json
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blob import parse  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent


def load_hls(path: Path):
    outer = json.loads(path.read_text(encoding="utf-8"))
    raw = zlib.decompress(base64.b64decode(outer["encoded_data"]))
    return json.loads(raw)


def hls_presets(hls):
    """Return list of 'tone' dicts indexed by slot."""
    # Layout varies by version; find the list of presets.
    for key in ("presets", "data"):
        if key in hls:
            node = hls[key]
            break
    else:
        node = hls
    if isinstance(node, dict) and "presets" in node:
        node = node["presets"]
    tones = []
    for p in node:
        t = p.get("tone") if isinstance(p, dict) else None
        if t is None and isinstance(p, dict) and "data" in p:
            t = p["data"].get("tone")
        tones.append(t)
    return tones


def rnd(v):
    if isinstance(v, bool):
        return int(v)
    if isinstance(v, float):
        return round(v, 3)
    return v


def hlx_blocks(tone):
    out = []
    for dsp in ("dsp0", "dsp1"):
        for name, b in (tone or {}).get(dsp, {}).items():
            if isinstance(b, dict) and "@model" in b and name.startswith(("block", "cab")):
                vals = sorted((rnd(v) for k, v in b.items() if not k.startswith("@")), key=repr)
                out.append((b["@model"], vals, b.get("@path", 0), b.get("@position", 0), name))
    return out


def blob_blocks(preset):
    out = []
    for i, s in enumerate(preset["0"]["22"]):
        if s.get("19") != 6 or not s.get("20"):
            continue
        d = s["20"]
        mid = d["24"]["25"]
        vals = [rnd(v) for v in d["11"]["4"]]
        # The last value(s) can be "@" params (e.g. @mic): 11.2 counts them, 11.3 doesn't.
        n_plain = d["11"].get("3", len(vals))
        out.append((mid, sorted(vals[:n_plain], key=repr), i))
    return out


def preset_reads(folder: Path):
    """slot -> blob bytes, from op 4 request/response pairs."""
    rows = [json.loads(l) for l in (folder / "messages.jsonl").open(encoding="utf-8")]
    want = {}
    got = {}
    for m in rows:
        v = m.get("value")
        if not isinstance(v, dict):
            continue
        if v.get("100") == 4 and isinstance(v.get("101"), dict):
            want[v["102"]] = (v["101"].get("107"), v["101"].get("108"))
        elif "103" in v and isinstance(v.get("104"), dict) and "bin" in v["104"] and v.get("102") in want:
            got[want[v["102"]]] = bytes.fromhex(v["104"]["bin"])
    return got


def main():
    folders = [Path(a) for a in sys.argv[1:]]
    votes = collections.defaultdict(collections.Counter)
    for folder in folders:
        hls_files = list(folder.glob("*.hls"))
        if not hls_files:
            print(f"{folder}: no .hls file, skipped")
            continue
        tones = hls_presets(load_hls(hls_files[0]))
        reads = preset_reads(folder)
        print(f"{folder.name}: {len(tones)} presets in .hls, {len(reads)} op-4 reads")
        for (setlist, slot), blob in sorted(reads.items()):
            if slot >= len(tones) or tones[slot] is None:
                continue
            bb = blob_blocks(parse(blob)["preset"])
            hb = hlx_blocks(tones[slot])
            used, matched = set(), set()
            for mid, vals, idx in bb:
                cands = [h for h in hb if h[1] == vals and h[4] not in used]
                if len(cands) == 1 or (cands and len({c[0] for c in cands}) == 1):
                    used.add(cands[0][4])
                    matched.add(idx)
                    votes[mid][cands[0][0]] += 1
            # Second pass: same-length value lists, pair by order for leftovers.
            left_b = [b for b in bb if b[2] not in matched]
            left_h = [h for h in hb if h[4] not in used]
            if len(left_b) == len(left_h):
                for b, h in zip(left_b, sorted(left_h, key=lambda h: (h[2], h[3]))):
                    if len(b[1]) == len(h[1]):
                        votes[b[0]][h[0] + "?"] += 1
    result = {}
    for mid, c in sorted(votes.items()):
        best, n = c.most_common(1)[0]
        result[str(mid)] = dict(symbolicID=best.rstrip("?"), seen=n, guessed=best.endswith("?"),
                                conflicts={k: v for k, v in c.items() if k != best})
    out = ROOT / "data" / "model-ids.json"
    out.parent.mkdir(exist_ok=True)
    out.write_text(json.dumps(result, indent=1), encoding="utf-8")
    sure = sum(1 for r in result.values() if not r["guessed"] and not r["conflicts"])
    print(f"{len(result)} model ids mapped ({sure} unambiguous) -> {out}")
    for k, r in list(result.items())[:60]:
        print(f"  {k:>4} {r['symbolicID']}{' (guess)' if r['guessed'] else ''}"
              f"{' CONFLICT ' + str(r['conflicts']) if r['conflicts'] else ''}")


if __name__ == "__main__":
    main()

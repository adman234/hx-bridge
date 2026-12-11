"""Back up (and restore) the HX Stomp's stored presets through the bridge.

Backup:   python tools/backup_presets.py [--host hx-bridge.local]
          -> backups/<date-time>/NNN <name>.blob for all 128 presets + manifest.json
Restore:  python tools/backup_presets.py --restore backups/<dir> --pos 13 [--pos 14 ...]
          or --restore backups/<dir> --all
          Each write names the preset the slot holds now, and the bridge keeps the old content
          in its undo log first, so a restore can itself be undone (list_undo / undo).

The .blob files are the Stomp's own preset format (what HX Edit reads with op 4); only this
bridge reads them back. The backups folder is git-ignored: it holds Adam's presets.
"""

import argparse
import hashlib
import json
import re
import sys
import time
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BACKUPS = ROOT / "backups"


def get(host, path, timeout=20):
    with urllib.request.urlopen(f"http://{host}{path}", timeout=timeout) as r:
        return r.read(), dict(r.headers)


def safe(name):
    return re.sub(r'[<>:"/\\|?*\x00-\x1f]', "_", name).strip() or "unnamed"


def backup(host):
    state = json.loads(get(host, "/api/state")[0])
    names = state["presets"]["names"]
    out = BACKUPS / time.strftime("%Y%m%d-%H%M%S")
    out.mkdir(parents=True)
    manifest = {"host": host, "time": time.strftime("%Y-%m-%d %H:%M:%S"), "presets": []}
    for pos in range(len(names)):
        for attempt in range(3):
            try:
                blob, hdr = get(host, f"/api/stored?pos={pos}")
                break
            except Exception as e:  # busy or a slow read: try again
                if attempt == 2:
                    sys.exit(f"position {pos}: {e}")
                time.sleep(1)
        name = hdr.get("X-Preset-Name", names[pos])
        if not blob.startswith(b"\xa9l6-helix"):
            sys.exit(f"position {pos}: not a preset blob ({len(blob)} B)")
        fn = f"{pos:03d} {safe(name)}.blob"
        (out / fn).write_bytes(blob)
        manifest["presets"].append({"pos": pos, "name": name, "file": fn, "bytes": len(blob),
                                    "sha256": hashlib.sha256(blob).hexdigest()})
        print(f"{pos:3d}  {len(blob):5d} B  {name}")
    (out / "manifest.json").write_text(json.dumps(manifest, indent=1), encoding="utf-8")
    print(f"\n{len(names)} presets in {out}")


def restore(host, folder, positions):
    folder = Path(folder)
    manifest = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
    byPos = {p["pos"]: p for p in manifest["presets"]}
    names = json.loads(get(host, "/api/state")[0])["presets"]["names"]
    for pos in positions:
        e = byPos[pos]
        blob = (folder / e["file"]).read_bytes()
        if hashlib.sha256(blob).hexdigest() != e["sha256"]:
            sys.exit(f"{e['file']}: checksum mismatch, not restoring")
        q = urllib.parse.urlencode({"pos": pos, "expect": names[pos], "name": e["name"]})
        req = urllib.request.Request(f"http://{host}/api/stored?{q}", data=blob, method="POST",
                                     headers={"Content-Type": "application/octet-stream"})
        try:
            with urllib.request.urlopen(req, timeout=30) as r:
                print(f"{pos:3d}  {r.read().decode().strip()}")
        except urllib.error.HTTPError as err:
            sys.exit(f"{pos:3d}  refused: {err.read().decode().strip()}")
        names = json.loads(get(host, "/api/state")[0])["presets"]["names"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default="hx-bridge.local")
    ap.add_argument("--restore", metavar="DIR")
    ap.add_argument("--pos", type=int, action="append", default=[])
    ap.add_argument("--all", action="store_true")
    a = ap.parse_args()
    if a.restore:
        positions = list(range(128)) if a.all else a.pos
        if not positions:
            sys.exit("--restore needs --pos N (repeatable) or --all")
        restore(a.host, a.restore, positions)
    else:
        backup(a.host)


if __name__ == "__main__":
    main()

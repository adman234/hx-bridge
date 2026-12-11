"""Quick per-endpoint statistics for one USBPcap file (debugging aid).

    .venv\\Scripts\\python.exe tools\\pcapstats.py captures\\<folder>\\hub3.pcap [bus:dev]
"""
import collections
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from decode import read_pcap, XFER  # noqa: E402

path = Path(sys.argv[1])
want = tuple(int(x) for x in sys.argv[2].split(":")) if len(sys.argv) > 2 else None
c = collections.Counter()
nbytes = collections.Counter()
first = {}
for p in read_pcap(path):
    if want and (p.bus, p.dev) != want:
        continue
    k = (p.bus, p.dev, f"0x{p.ep:02X}", XFER.get(p.xfer, f"type{p.xfer}"), "up" if p.from_device else "down",
         f"fn{p.function}", "data" if p.data else "nodata")
    c[k] += 1
    nbytes[k] += len(p.data)
    first.setdefault(k, p.ts)
for k, v in sorted(c.items()):
    print(k, v, "pkts", nbytes[k], "bytes", f"first {first[k]:.3f}")

"""Smoke test of the bridge's MCP endpoint with the official MCP Python SDK.

Runs on preset 14 "CLAUDE TEST" (position 13) and only changes its edit buffer, which is
discarded at the end by loading it again. The stored-preset and global tools are only called
in ways the bridge must refuse (wrong expect_name, unlisted id, out of range), plus the
read-only ones. With --save it also saves to the scratch slot and undoes that.

    .venv/Scripts/python.exe tools/mcp_smoke.py [--host hx-bridge.local] [--save]
"""

import argparse
import os
import asyncio
import json

try:
    from mcp.client.streamable_http import streamable_http_client as http_client
except ImportError:  # older SDKs
    from mcp.client.streamable_http import streamablehttp_client as http_client
from mcp import ClientSession

SCRATCH = 13


async def main(host, save):
    async with http_client(f"http://{host}/mcp") as streams:
        read, write = streams[0], streams[1]
        async with ClientSession(read, write) as s:
            init = await s.initialize()
            info = getattr(init, "server_info", None) or init.serverInfo
            print("server:", info.name, getattr(init, "protocol_version", None) or init.protocolVersion)
            tools = await s.list_tools()
            print("tools:", [t.name for t in tools.tools])
            fails = 0

            async def call(tool, expect_ok=True, **args):
                nonlocal fails
                r = await s.call_tool(tool, args)
                text = r.content[0].text if r.content else ""
                ok = not (getattr(r, "is_error", None) if hasattr(r, "is_error") else r.isError)
                mark = "ok " if ok == expect_ok else "BAD"
                if ok != expect_ok:
                    fails += 1
                print(f"{mark} {tool} {args} -> {text[:110]}")
                return text

            def layout(t):
                return " ".join(f"{b['slot']}:{b.get('name')}" for b in json.loads(t)["blocks"])

            p = await call("select_preset", position=SCRATCH)
            print("   ", layout(p))
            blocks = json.loads(p)["blocks"]
            await call("list_presets", query="claude")
            found = json.loads(await call("find_models", query="simple delay"))
            delay = next(m["model"] for m in found if m["name"] == "Simple Delay")
            await call("model_info", model=delay)
            first = blocks[0]["slot"]
            mix = next((q for q in blocks[0]["params"] if q.get("name") == "Mix"), blocks[0]["params"][0])
            await call("set_param", slot=first, param=mix["name"], value=mix["min"])
            await call("set_param", slot=first, param=mix["name"], value=mix["max"] + 100, expect_ok=False)
            await call("set_block_enabled", slot=first, on=not blocks[0]["on"])
            free = next(s for s in list(range(11, 19)) if s not in [b["slot"] for b in blocks])
            if len(blocks) >= 8:
                await call("add_block", slot=free, model=delay, expect_ok=False)
                await call("delete_block", slot=blocks[-1]["slot"])
            await call("add_block", slot=free, model=delay)
            await call("set_param", slot=free, param="Note Sync", value="1/8 Dotted")
            await call("move_block", slot=free, to=free + 1)
            await call("replace_model", slot=free + 1, model=delay)
            await call("delete_block", slot=free + 1)
            await call("select_snapshot", snapshot=1)
            await call("select_snapshot", snapshot=0)
            await call("rename_snapshot", snapshot=1, name="SMOKE TEST")
            renamed = json.loads(await call("get_preset"))["snapshots"]
            if renamed[1] != "SMOKE TEST":
                fails += 1
                print("BAD rename_snapshot: names are", renamed)
            await call("rename_snapshot", snapshot=4, name="X", expect_ok=False)
            await call("rename_snapshot", snapshot=0, name="ELEVEN CHAR", expect_ok=False)
            await call("rename_snapshot", snapshot=0, name="", expect_ok=False)
            # Stored presets and globals: only calls the bridge must refuse, and reads.
            await call("save_preset", position=SCRATCH, expect_name="NOT THIS NAME", expect_ok=False)
            await call("rename_preset", position=SCRATCH, expect_name="", name="X", expect_ok=False)
            await call("copy_preset", **{"from": 0, "to": SCRATCH, "expect_name": "NOT THIS NAME"}, expect_ok=False)
            await call("swap_presets", a=SCRATCH, b=SCRATCH, expect_name_a="x", expect_name_b="x", expect_ok=False)
            await call("list_undo")
            g = json.loads(await call("get_globals"))["globals"]
            tempo = next(x for x in g if x["name"] == "Tempo")
            await call("set_global", id=tempo["id"], value=tempo["max"] + 1, expect_ok=False)
            await call("set_global", id=28, value=1, expect_ok=False)
            irs = json.loads(await call("list_irs"))["irs"]
            if irs:  # refused: wrong name (nothing is deleted)
                await call("delete_ir", slot=irs[0]["slot"], expect_name="NOT THIS NAME", expect_ok=False)
            await call("delete_ir", slot=128 if len(irs) < 128 else 0, expect_name="x", expect_ok=False)
            if save:
                await call("save_to_scratch")
                await call("undo")
            p = await call("select_preset", position=SCRATCH)  # discard the edits
            print("   ", layout(p))
            print("FAILED:", fails) if fails else print("all calls behaved as expected")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default=os.environ.get("HXBRIDGE_HOST", "hx-bridge.local"))
    ap.add_argument("--save", action="store_true")
    a = ap.parse_args()
    asyncio.run(main(a.host, a.save))

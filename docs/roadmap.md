# Roadmap

## Long-term setup and flashing (Adam, 2026-12-11)

Setup should feel like other smart-home devices:

- **Flash and set up from a GitHub Pages site** (ESP Web Tools, as in divoom-gateway / laser-chiller). On that page you choose every setup option before flashing:
  - unit / Stomp model (HX Stomp, HX Stomp XL, … for whatever the firmware supports)
  - home Wi-Fi name and password
  - **hostname**, with a default (e.g. `hx-bridge`), so the device shows up at `http://<hostname>.local/`
  - fallback access point: its name and **password** (configurable)
- **Join the home Wi-Fi** and announce itself over mDNS at `<hostname>.local`.
- **Fallback AP:** if the home Wi-Fi can't be joined, start its own access point with the configured password, so it can always be reached and reconfigured.
- **OTA updates** from the device's own web page after the first flash (no replugging, since the USB-C port is the Stomp's host port).
- Flash the parts separately, not as one merged image, so reflashing keeps the saved settings.
- Settings can be changed later from the device's own web page as well.
- The repo is adman234/hx-bridge (private, created 2026-12-11). Ask Adam before making it public.

## Later ideas (Adam, 2026-12-11; not now)

- **Combine with helix-viewer** (`adman234/helix-viewer`, local clone `C:\Users\Adam\Documents\GitHub\helix-viewer`; views and edits `.hlx` / `.l6t` presets in the browser, via GitHub Pages or Docker). View, share, export and edit presets in the browser, then **send them to the Stomp** through the bridge. Read and write go through op 4 / op 8, with `.hlx` mapped to the device blob via `data/model-ids.json`.
- **A social site for presets:** share, upload, browse, tweak and remix presets, social-media style. It could also offer "send to my Stomp" through the bridge.

## Current state (2026-12-11, evening)

- `firmware/bridge`: phone web page, live over WebSocket. Presets, snapshots, block on/off, parameter knobs with HX Edit's names and units, and an edit mode: add (model picker), replace, delete, move/swap blocks, and save to preset 14 "CLAUDE TEST" (the only stored preset it can write). It follows changes made on the Stomp. Own AP, home Wi-Fi, `hx-bridge.local`, OTA, `/log`.
- **MCP endpoint** at `/mcp` (milestone 2): 13 tools, tested with the official MCP Python SDK (`tools/mcp_smoke.py`).
- Long messages at full speed work (512-byte windows, see `protocol-notes.md`), so whole-preset writes are possible now.
- The Stomp is on a Home Assistant smart plug (`switch.christmas_tree_lights_z_2`), so a wedged Stomp can be power-cycled without Adam.
- Model catalog and `models.tsv`: built locally from HX Edit's files by `tools/make_catalog.py`, uploaded to the bridge, never committed.

## Next

1. **Preview a whole preset** through MCP (op 21 with a blob the agent builds or edits): needs a blob encoder (`tools/blob.py` only decodes).
2. **Dual blocks** on the page (show the second model's params, add amp+cab).
3. **Setup and flash site** (milestone 3), as described above. The fallback AP should start only when home Wi-Fi fails (today it is always on).
4. Read-only extras: snapshot-controlled params, footswitch assignments and LED colours, controller assignments, tuner, tap tempo, Global EQ.
5. Before the repo goes public: remove or protect the dev endpoints (`/api/debug`, `/api/raw`, `/api/req`, `/api/tune`, `/api/blob21`), add auth for `/mcp`, add a license, and decide about `data/model-ids.json` (Line 6 symbol names).
6. Unexplained once (2026-12-11): after an add that the Stomp refused with a full chain, slot 1 was gone and an Optical Trem sat in slot 11. Not seen again; the bridge now refuses a 9th block itself.

## Hardware ideas

- A bridge crash (not a planned restart) can leave the Stomp's USB side stuck until a replug. A P-MOSFET on the Stomp's VBUS, switched by a XIAO GPIO, would let the bridge power-cycle the Stomp's USB itself. (It would not clear the full-buffer state from long messages, which needs the Stomp's own power cycled.)

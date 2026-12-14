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
- The repo is adman234/hx-bridge (created 2026-12-11, public since 2026-12-14, MIT license).

## Later ideas (Adam, 2026-12-11; not now)

- **Combine with helix-viewer** (`adman234/helix-viewer`, local clone `C:\Users\Adam\Documents\GitHub\helix-viewer`; views and edits `.hlx` / `.l6t` presets in the browser, via GitHub Pages or Docker). View, share, export and edit presets in the browser, then **send them to the Stomp** through the bridge. Read and write go through op 4 / op 8, with `.hlx` mapped to the device blob via `data/model-ids.json`.
- **A social site for presets:** share, upload, browse, tweak and remix presets, social-media style. It could also offer "send to my Stomp" through the bridge.

## Current state (2026-12-11, night)

- `firmware/bridge`: phone web page, live over WebSocket. Presets, snapshots, block on/off, parameter knobs with HX Edit's names and units (dual blocks, loopers, input/output/split/merge included), both paths' eight slots side by side (add with +, drag a block by its handle to move or swap it, in either path, hold the red ✕ to remove, on/off switch per block), a settings panel per block with a reset-to-default button on each setting, a snapshot comparison (block on/off and every snapshot-controlled setting side by side), saving into any preset, rename/copy/swap of stored presets, an undo log for every stored-preset and global change (shown as plain sentences), every Global Settings screen (writable, with the screen's labels) and Global EQ, IR management (list, import a .wav, delete; all undoable), and every other device setting by name (read-only). Own AP, home Wi-Fi, `hx-bridge.local`, OTA, `/log`.
- **MCP endpoint** at `/mcp`: 23 tools, tested with the official MCP Python SDK (`tools/mcp_smoke.py`).
- Writes to stored data follow the rules in `firmware/bridge/README.md` (name the expected preset, undo log, global table, IR use check). Adam lifted the CLAUDE TEST-only rule and allowed safe global settings management on 2026-12-11; CLAUDE TEST stays the place for experiments.
- PC tools: `backup_presets.py` (all presets to `backups/`, restore), `irs.py` (list, import .wav, delete).
- The Stomp is on a Home Assistant smart plug (`switch.christmas_tree_lights_z_2`), so a wedged Stomp can be power-cycled without Adam. The tree automations' off steps are paused while it is; re-enable them when the Stomp moves off that plug.
- Model catalog and `models.tsv`: built locally from HX Edit's files by `tools/make_catalog.py`, uploaded to the bridge, never committed.

## Next

1. **Whole presets on the bridge**: the blob encoder and `.hlx` converter work in Python (`tools/blob.py`, `tools/hlx.py`, `/api/preview`). Port the converter to the firmware so the page can upload/download `.hlx` and MCP can preview and import whole presets (needs the model and parameter symbols in `models.tsv`).
2. Add dual blocks from the page (MCP can already).
3. **Setup and flash site** (milestone 3), as described above. The fallback AP should start only when home Wi-Fi fails (today it is always on).
4. Read-only extras: footswitch assignments and LED colours, controller assignments, tuner, tap tempo.
5. Add auth for `/mcp`, the page and `/update`: anyone on the Wi-Fi can use them today. (The repo went public on 2026-12-14 with an MIT license; Adam chose to keep `data/model-ids.json`.) The dev endpoints are already left out of the normal build.
6. Unexplained once (2026-12-11): after an add that the Stomp refused with a full chain, slot 1 was gone and an Optical Trem sat in slot 11. Not seen again; the bridge now refuses a 9th block itself.

## Hardware ideas

- A bridge crash (not a planned restart) can leave the Stomp's USB side stuck until a replug. A P-MOSFET on the Stomp's VBUS, switched by a XIAO GPIO, would let the bridge power-cycle the Stomp's USB itself. (It would not clear the full-buffer state from long messages, which needs the Stomp's own power cycled.)

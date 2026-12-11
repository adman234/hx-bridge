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

## Current state (2026-12-11)

- `firmware/bridge` (milestone 1, done): phone web page, live over WebSocket. Preset and snapshot select, signal chain with block on/off, parameter knobs with HX Edit's names, units and choice names. It follows changes made on the Stomp (knobs, footswitches, snapshots, presets, the block selected on the Stomp). Own AP, home Wi-Fi, `hx-bridge.local`, OTA, `/log`. Reconnects after unplug, silent channels and planned restarts.
- Model catalog: every model id from HX Edit's `Helix.sym`, checked against the Stomp's own defaults for 737 ids (`tools/make_catalog.py`, `tools/map_models.py`). Built locally, never committed.
- `firmware/fs-test`: the full-speed test firmware, kept for reference.
- Protocol mapping: done for everything HX Edit does (see `protocol-notes.md`), except long host messages at full speed.

## Next

1. **Long messages at full speed** (needed for preset writes, op 8, and whole-preset preview, op 21). Requests of 2 packets work; streams of 512+ bytes make the Stomp stop taking data until it is power-cycled. Capture HX Edit at full speed (a USB 1.1 hub, or a PC port forced to full speed) to see how it paces them, then lift the 256-byte cap in `hxproto.cpp`.
2. **Block editing on the page**: add, delete, move, change model (ops 39, 28, 43, 40, all decoded). Show path B's split and merge points.
3. **MCP endpoint** at `/mcp` (milestone 2): read presets with names, change params and blocks, preview a whole preset live, save only to setlist 0 position 13 "CLAUDE TEST" while in development.
4. **Setup and flash site** (milestone 3), as described above. The fallback AP should start only when home Wi-Fi fails (today it is always on).
5. Read-only extras: snapshot-controlled params, footswitch assignments and LED colours, controller assignments, tuner, tap tempo, Global EQ.
6. Before the repo goes public: remove or protect the dev endpoints (`/api/debug`, `/api/raw`, `/api/req`), add a license, and decide about `data/model-ids.json` (Line 6 symbol names).

## Hardware ideas

- A bridge crash (not a planned restart) can leave the Stomp's USB side stuck until a replug. A P-MOSFET on the Stomp's VBUS, switched by a XIAO GPIO, would let the bridge power-cycle the Stomp's USB itself. (It would not clear the full-buffer state from long messages, which needs the Stomp's own power cycled.)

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
- Ask Adam before creating or publishing the GitHub repo.

## Later ideas (Adam, 2026-12-11; not now)

- **Combine with helix-viewer** (`adman234/helix-viewer`, local clone `C:\Users\Adam\Documents\GitHub\helix-viewer`; views and edits `.hlx` / `.l6t` presets in the browser, via GitHub Pages or Docker). View, share, export and edit presets in the browser, then **send them to the Stomp** through the bridge. Read and write go through op 4 / op 8, with `.hlx` mapped to the device blob via `data/model-ids.json`.
- **A social site for presets:** share, upload, browse, tweak and remix presets, social-media style. It could also offer "send to my Stomp" through the bridge.

## Current state

- `firmware/fs-test`: the full-speed test firmware. It runs its own AP (`HX-Bridge-Test`), can optionally join home Wi-Fi from the page, and has `/update` OTA. It's a stepping stone, not the final setup flow.
- Protocol mapping: done (see `protocol-notes.md`).

## Next

1. Finish testing on the XIAO: the preset list, preset select, then the live channels (1080 editor, 1002 notifications) at full speed.
2. Real firmware: protocol layer, then the web UI over WebSocket, then MCP at `/mcp`.
3. Setup and flash site as described above.

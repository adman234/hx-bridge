# HX Stomp bridge firmware (milestone 1)

The XIAO ESP32-S3 is the USB host for the HX Stomp XL and serves a phone page that follows the Stomp live:

- preset list and select (‹ › buttons or the searchable list)
- snapshot select (shows the preset's snapshot names)
- the signal chain (path A and B) with block on/off: the switch in the block panel, or long-press a block
- parameter knobs for the selected block: drag up or down, tap the value to type a number, steppers for small integer params, switches for on/off params

Changes made on the Stomp itself (preset, snapshot, footswitches, knobs) and in HX Edit show up on the page right away. Everything the page does goes to the Stomp's **edit buffer** only. Nothing is ever saved over a stored preset.

## Reaching it

- Its own Wi-Fi **HX-Bridge** (password `hxbridge`) is always on: http://192.168.4.1/
- On the home Wi-Fi (set it in Settings on the page): http://hx-bridge.local/
- `/log`: device log. `/api/state`: the whole state as JSON.

## Build and update

```powershell
cd firmware\bridge
pio run
curl.exe -F firmware=@.pio/build/xiao/firmware.bin http://hx-bridge.local/update
```

The page's Settings sheet can also upload a `firmware.bin`. If an update ever bricks it, hold **BOOT** while plugging the XIAO into the PC and run `pio run -t upload`.

## Model and parameter names

Names, ranges and units come from HX Edit's model files, which belong to Line 6. They are not in the firmware. Build the catalog on the PC from the local HX Edit install and send it to the device's flash (it stays there across firmware updates):

```powershell
.venv\Scripts\python.exe tools\make_catalog.py --check --upload hx-bridge.local
```

`--check` confirms the parameter order against every captured preset blob. Models that are not in `data/model-ids.json` yet show as "Model N" with numbered parameters.

## Code layout

| File | What it does |
|---|---|
| `src/usbhost.*` | Finds the Stomp, claims if0, one IN transfer always pending, blocking OUT |
| `src/hxproto.*` | Channels 1001/1080/1002: handshake and open, seq and byte-counter arg, ack per data packet, reassembly, keepalives, request/reply by tx id, notification callback |
| `src/mp.h` | Type-tolerant helpers over mpack's node API (integer keys, any int width) |
| `src/bridge.*` | Protocol task: connect and reconnect, preset list (op 1), current preset (op 23) and blob (op 22), notifications into state, commands from the page |
| `src/state.h` | The mirrored device state, guarded by a mutex |
| `src/web.*`, `src/index_html.h` | Async web server, WebSocket `/ws`, OTA, Wi-Fi settings, catalog upload, the page |

### Reconnecting

- Unplug and replug: the USB layer reports it and every channel is opened again.
- A channel that stops answering (2 failed requests, or 8 s without the device's own once-a-second keepalive) is reopened; a channel that won't open is retried every 3 s. After the editor or notify channel reopens, the current preset is read again.
- **Planned restarts close the channels first** (OTA update, Wi-Fi save), the way HX Edit does when it quits: `cmd 0x02` with the normal `0018` magic, the next seq and the byte counter; the Stomp echoes a `cmd 0x02`. Without this, the Stomp keeps the old sessions, and about 2 restarts in 5 left it answering nothing at all (it enumerates, but never answers a handshake or a close with any seq). Closing first went 5 out of 5.
- An **unplanned** reset (crash, watchdog) can't close the channels, and it can still leave the Stomp stuck that way. The bridge tries closing a stale session with every seq once per connection (it never worked on a truly stuck Stomp, but costs about 2.5 s per channel). After 15 s with no channel answering, the page shows a banner asking for a USB replug at the Stomp, which always clears it.
- Testing hooks: `/api/debug?ch=cfg|editor|notify&action=reopen|mute` reopens a channel, or stops sending its keepalives (the Stomp then stops answering on it within a second). `/api/debug?action=crash` restarts without closing (reproduces the stuck Stomp). `/api/raw?hex=...` sends one raw packet and logs what comes back.

### WebSocket messages

Device → page: `status`, `presets {names}`, `preset {pos, name, snap, snaps, tempo, blocks: [{s, m, on, b, np, v}]}`, `loading`, `snap`, `block {s, on}`, `param {s, k, v}`, `tempo`.
Page → device: `select {pos}`, `snap {n}`, `toggle {s, on}`, `param {s, k, v}`, `refresh`.

`s` is the block's index in the chain list (the protocol's `98`). `k` indexes the block's value list: values below `np` are ordinary params (op 30 with `29: true, 28: k`), the rest are "@" params such as a cab's mic (`29: false, 28: k - np`).

## Not done yet

- Requests longer than one packet (preset writes, op 21 whole-preset preview) need chunked sends; `hx::request` refuses them for now.
- MCP endpoint, setup/flash site, fallback-AP logic (the AP is simply always on).

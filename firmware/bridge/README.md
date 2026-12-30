# HX Stomp bridge firmware

The XIAO ESP32-S3 is the USB host for the HX Stomp XL and serves a phone page that follows the Stomp live:

- preset list and select (‹ › buttons or the searchable list)
- snapshot select (shows the preset's snapshot names)
- the signal chain (path A and B) with block on/off: the switch in the block panel, or long-press a block
- parameter knobs for the selected block: drag up or down, tap the value to type a number, steppers for small integer params, switches for on/off params. Dual blocks (amp + cab, cab + cab) get a second set of knobs for the second model; loopers and the input, output, split and merge get their own panels.
- edit mode: add, replace, delete and move blocks
- **Save** the edit buffer into any preset slot; **Manage** in the preset list renames, copies or swaps stored presets
- Settings: the **undo history**, **Global settings** (every Global Settings screen of the Stomp by submenu, with the screen's labels in dropdowns, plus Global EQ; every other device setting read-only), and the **IRs** (list, import a .wav, delete)

Changes made on the Stomp itself (preset, snapshot, footswitches, knobs) and in HX Edit show up on the page right away. Block edits go to the Stomp's **edit buffer** until saved.

### Safety rules for stored data

- Every write to a stored preset names the preset the caller expects in that slot (the page and MCP send the name they show); if the slot holds something else, the bridge refuses and changes nothing.
- Before it writes, the bridge keeps what it replaces in an **undo log** in its flash (`/undo`, the newest 40 entries): presets (the whole blob), global settings (the old value) and IRs (read back from the Stomp with op 11, name and samples; or that the slot was empty). Undo puts an entry back, and is itself undoable. A swap is one entry group, undone together.
- Global settings: only the ids in the bridge's table can be written (the Stomp XL's Global Settings screens, mapped knob by knob, plus tempo 16, the 11 Global EQ values 190–200 and Global EQ on/off 203), each checked against its type and range (list settings take whole numbers only) and read back first for the undo log. Any id can be read.
- IRs: replacing or deleting needs the IR's current name and is refused while a stored preset uses it (the bridge reads every preset to check, about 10 s) unless forced. Imports and deletes go in the undo log like everything else.
- PC backups: `tools/backup_presets.py` saves every preset to `backups/<time>/` (`--restore DIR --pos N` or `--all` puts them back through the same checks).

## Reaching it

- Its own Wi-Fi **HX-Bridge** (password `hxbridge`) is always on: http://192.168.4.1/
- On the home Wi-Fi (set it in Settings on the page): http://hx-bridge.local/
- `/log`: device log. `/api/state`: the whole state as JSON.

## Build and update

```powershell
cd firmware\bridge
pio run -e xiao
curl.exe -F firmware=@.pio/build/xiao/firmware.bin http://hx-bridge.local/update
```

`-e xiao-dev` builds the same firmware with the dev endpoints below (`-DHX_DEV=1`); the normal build leaves them out.

The page's Settings sheet can also upload a `firmware.bin`. If an update ever bricks it, hold **BOOT** while plugging the XIAO into the PC and run `pio run -t upload`.

## Model and parameter names

Names, ranges, units and choice names come from HX Edit's res folder, which belongs to Line 6. They are not in the firmware or the repo. Build the catalog on the PC from the local HX Edit install and send it to the device's flash (it stays there across firmware updates):

```powershell
.venv\Scripts\python.exe tools\make_catalog.py --check --sweep --upload hx-bridge.local
```

- `Helix.sym` gives the numeric model ids (list position) and each mono/stereo variant's params in value order; `*.models` the names, ranges and display types; `HelixControls.json` how each display type is shown (units, choice names, scaling). The page formats values the way HX Edit does.
- `--check` compares value counts with every captured preset blob. Blocks saved by older firmware can have fewer plain params; the page lines the "@" params up by the block's own `np`.
- `--sweep` compares counts and defaults with what the Stomp itself reported for each model id. To refresh that file, load CLAUDE TEST and run `tools\map_models.py sweep` (it changes one block of the edit buffer to every id with op 40; load another preset afterwards to drop the edits).

## Code layout

The same code also builds for Windows (`windows/`, see its README): everything below except `usbhost.cpp`, `esp32.cpp`, `main.cpp`, `crumb.cpp` and `net.h`, which the Windows build replaces with its own.

| File | What it does |
|---|---|
| `src/usbhost.*` | Finds the Stomp, claims if0, one IN transfer always pending, blocking OUT. `maxPacket()` tells the protocol the packet size (64 here, 512 on a PC) |
| `src/hxproto.*` | Channels 1001/1080/1002: handshake and open, seq and byte-counter arg, ack per data packet, reassembly, keepalives, request/reply by tx id, notification callback |
| `src/mp.h` | Type-tolerant helpers over mpack's node API (integer keys, any int width) |
| `src/bridge.*` | Protocol task: connect and reconnect, preset list (op 1), current preset (op 23) and blob (op 22), notifications into state, commands from the page and MCP |
| `src/store.*` | Stored presets (op 4 read, op 8 write, op 6 rename, op 71 save), global settings (op 24/25, op 85 for all at once), IRs (op 13/12/11/9/15) and the undo log |
| `src/mcp.*` | The MCP endpoint and its tools |
| `src/state.h` | The mirrored device state, guarded by a mutex |
| `src/web.*`, `src/index_html.h` | Async web server, WebSocket `/ws`, catalog upload, the page |
| `src/platform.h`, `src/esp32.cpp` | What differs per platform: Wi-Fi status, Wi-Fi settings and OTA (`/wifi`, `/update`) on the ESP32 |
| `src/main.cpp`, `src/net.h`, `src/crumb.*` | ESP32 startup, Wi-Fi and access point, the crash breadcrumb |

### Reconnecting

- Unplug and replug: the USB layer reports it and every channel is opened again.
- A channel that stops answering (2 failed requests, or 8 s without the device's own once-a-second keepalive) is reopened; a channel that won't open is retried every 3 s. After the editor or notify channel reopens, the current preset is read again.
- **Planned restarts close the channels first** (OTA update, Wi-Fi save), the way HX Edit does when it quits: `cmd 0x02` with the normal `0018` magic, the next seq and the byte counter; the Stomp echoes a `cmd 0x02`. Without this, the Stomp keeps the old sessions, and about 2 restarts in 5 left it answering nothing at all (it enumerates, but never answers a handshake or a close with any seq). Closing first went 5 out of 5.
- An **unplanned** reset (crash, watchdog) can't close the channels, and it can still leave the Stomp stuck that way. The bridge tries closing a stale session with every seq once per connection (it never worked on a truly stuck Stomp, but costs about 2.5 s per channel). After 15 s with no channel answering, the page shows a banner asking for a USB replug at the Stomp, which always clears it.
- Testing hooks: `/api/debug?ch=cfg|editor|notify&action=reopen|mute` reopens a channel, or stops sending its keepalives (the Stomp then stops answering on it within a second). `/api/debug?action=crash` restarts without closing (reproduces the stuck Stomp). `/api/raw?hex=...` sends one raw packet and logs what comes back.

### WebSocket messages

Device → page: `status {…, stuck}`, `presets {names}`, `preset {pos, name, snap, snaps, tempo, blocks: [{s, m, on, b, np, v, m2?, np2?, v2?, sp?}], io: [{s, x: in|out|split|join, m, np, v}]}`, `loading`, `snap`, `block {s, on}`, `param {s, k, v}`, `tempo`, `focus {s}` (block selected on the Stomp; the page follows it), `irs` (the IR list changed: fetch `/api/irs`).
Page → device: `select {pos}`, `snap {n}`, `toggle {s, on}`, `param {s, k, v}`, `refresh`, `add {s, m, m2?}`, `model {s, m}`, `del {s}`, `move {s, to}` (an occupied target swaps), `psave {pos, name, expect}`, `prename {pos, name, expect}`, `pcopy {pos, to, name, expect}`, `pswap {pos, to, expect, name}` (expect = name at pos, name = name at to), `undo {seq}` (0 = the newest), `gset {id, v}`. Device → page also sends `result {ok, msg}` for those.

### HTTP endpoints

- `GET /api/stored?pos=N` returns a stored preset's raw blob (header `X-Preset-Name`); `POST /api/stored?pos=N&expect=<name now>&name=<new name>` with a blob body (`Content-Type: application/octet-stream`) writes one.
- `POST /api/preview?pos=N` (body: a preset blob): loads preset N (default 13, CLAUDE TEST) if it isn't loaded, then replaces its edit buffer with the blob (op 21). Nothing is saved; selecting another preset drops it. The blob is checked first (header, one parseable map with a 20-slot chain and snapshots, nothing after it). `tools/hlx.py preview file.hlx` converts an HX Edit `.hlx` and sends it; `tools/hlx.py export --pos N` and `import` move presets as `.hlx` (import goes through `/api/stored`, so it is undoable).
- `GET /api/undo`, `GET /api/globals` (`globals`: the writable ones with group, type, range, unit, `choices` and the current `value`/`label`, all from one op 85 read; `settings`: every other named setting, read-only, names from the G lines in `models.tsv`). `set_global` (MCP) and the page's `gset` take a number, true/false or a choice label.
- `GET /api/irs[?refresh=1]`; `POST /api/irs?slot=N&name=X&expect=<name now or empty>[&force=1]` with 8192 bytes of float32 samples (48 kHz, little-endian, `application/octet-stream`); `POST /api/irs/delete?slot=N&expect=X[&force=1]`. IR slots count from 1. `tools/irs.py` wraps these and converts .wav files.

## MCP endpoint

`POST http://hx-bridge.local/mcp`: MCP over Streamable HTTP, stateless, JSON replies (no SSE stream, no sessions, no auth: LAN only). Tools: `get_preset`, `list_presets`, `select_preset`, `select_snapshot`, `rename_snapshot`, `set_block_enabled`, `set_param`, `find_models`, `model_info`, `add_block`, `replace_model`, `delete_block`, `move_block`, `save_to_scratch`, `save_preset`, `rename_preset`, `copy_preset`, `swap_presets`, `list_undo`, `undo`, `get_globals`, `set_global`, `list_irs`, `delete_ir`. Edits change the edit buffer; `save_to_scratch` writes preset 14 "CLAUDE TEST", the other stored-preset tools follow the safety rules above. `get_preset` shows every value the way the Stomp does (HX Edit's display specs, from `models.tsv`), a dual block's second model as `params2` (index 64+), and the input/output/split/merge as `io`. IR blocks pick an IR with `set_param` "IR Select" = its slot. Names, ranges and display units come from `/models.tsv` (upload with `tools/make_catalog.py --upload`).

Add it to Claude Code: `claude mcp add --transport http hx-bridge http://hx-bridge.local/mcp`. The page's Settings, Claude (MCP) shows the address and this command with copy buttons, and an on/off switch (`POST /api/mcp on=0|1`, kept across restarts; while off, `/mcp` answers 403). Test it with `tools/mcp_smoke.py` (official MCP Python SDK; it changes only CLAUDE TEST's edit buffer, and for stored data only makes calls the bridge must refuse; `--save` also saves to CLAUDE TEST and undoes it).

`s` is the block's index in the chain list (the protocol's `98`). `k` indexes the block's value list: values below `np` are ordinary params (op 30 with `29: true, 28: k`), the rest are "@" params such as a cab's mic (`29: false, 28: k - np`). A dual block's second model is `k = 64 + i`, sent with `26: 1`.

## Dev endpoints (`xiao-dev` builds only)

- `/api/req?ch=editor|cfg&op=N&args=<msgpack hex>` queues one request; `/api/reply` returns `<id> <status> <reply hex>`.
- `/api/debug?ch=…&action=reopen|mute`, `?action=crash`, `?action=echoblob` (reads the edit buffer with op 22 and writes it back with op 21: the long-message test).
- `/api/raw?hex=…` sends one raw packet.
- `/api/tune?piece=&window=&ack=&gap=&max=&align=&each=&verbose=` changes how long requests are split and paced (defaults: 44, 512, 1000 ms, 0, 12000, align on). `align=0` wedges the Stomp; that is how the window rule was confirmed.
- `/api/req?…&pad=N` sends `op N` with `{107: 0, 120: <N x's>}` (long-request test); `POST /api/blob21` + `?action=echoblob` sends a given blob with op 21.

## Not done yet

- The page can't add dual blocks (MCP can, with `model2`).
- Params the catalog has no name or type for (Multi-Head's #9–#13: one bool and four values at −120) are hidden on the page and in MCP. HX Edit doesn't show or export them either (checked with an `.hlx` export, 2026-12-11).
- Settings that aren't on the Stomp's Global Settings screens (display brightness, device state and the like) stay read-only.
- No auth on `/mcp` or the page; LAN only.
- Setup/flash site, fallback-AP logic (the AP is simply always on).

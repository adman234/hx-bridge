# Protocol notes (HX Stomp XL, HX Edit 3.82)

What the captures show, on top of OpenHX's `ref/openhx/docs/protocol/`. Each finding names the capture it came from.

## USB layout (capture `20261211-053302-pipeline-test`, high speed)

| Interface | Kind | Endpoints |
|---|---|---|
| 0 | vendor (HX Edit) | bulk OUT `0x01`, bulk IN `0x81`, 512 B |
| 1–3 | USB Audio 2.0 | iso OUT `0x03`, iso IN `0x83`, 224 B |
| 4 | USB MIDI | bulk OUT `0x02`, bulk IN `0x82`, 512 B |
| 5 | HID | interrupt IN `0x84`, 8 B, polled about every 8 ms, 2-byte report (`00 00` when idle) |

## Full speed (XIAO ESP32-S3 as host, `firmware/fs-test`, 2026-12-11)

**The Stomp XL works at full speed.** It enumerates as `LINE 6 / HX Stomp XL`, 0E41:4253, and the configuration shrinks to **one interface**: if0 vendor FF/00/00 with bulk 0x81/0x01 at **64 B** max packet. There is no audio, MIDI or HID at full speed, so the bridge gets preset-change events from the 1002 notifications instead of USB MIDI. OpenHX's handshake and both session opens all got correct replies.

Over the XIAO, the full preset list (128 presets, 3,768 bytes) arrives in about 0.6 s, and preset select (op 20) is acknowledged. In this stream the device encodes integer keys as uint16 (`CD 00 6D` for 109), so parsers must accept any msgpack integer width.

**The live channels work at full speed too.** `firmware/fs-test` opens 1080 (resource 6) and 1002 (resource 4) with a generic driver. Op 23 (current preset), op 22 (the 3.5 KB preset blob, chunked) and op 76 (Global EQ) all answered correctly.

**Framing rules (worked out from the connect capture and confirmed on hardware):**
- Each side numbers the packets it sends with its own seq: 0 for the handshake, then 2, 3, 4, …
- Every packet's `arg` is the other side's byte count: the host sends `0x1000 + bytes received`, where bytes received counts `L - 8` (everything after the 16-byte header) over all of the device's packets on that channel. The device's arg is `0x0200 + bytes it received from the host`. OpenHX's "offsets" (`0x1009`, `0x1138 + n*0x100`) are just this counter.
- `cmd 0x0C` = data + ack in one packet (0x04 | 0x08). HX Edit uses it when it has a reply to acknowledge. Sending a separate `0x08` ack after every device data packet, then requests as `0x04`, works just as well.
- The channel open body is `01 00 <res> 00 | 01 00 00 00 | <res>`, and the device answers with a 1-byte message `<res>`.
- The op 22 blob comes back as a MessagePack **str16** (`DA`), not bin.
- **Notifications work at full speed** (2026-12-11, with Adam using the Stomp): preset changes (8 … 4 with tempo/setting 22s, 39 and 28), knob turns (30 on block 5, param 0, stepping 8→5→9), footswitch block toggles (39 + 49) and settings 132/21 all arrived on 1002. Event 41 (footswitch + LED colour) did not appear this time; check whether it needs HX Edit's op 33 or a subscription.
- **Keepalive is required.** Send `cmd 0x10`, L 8, the next seq, `arg = 0x1000 + rx`, about once a second on every open channel (as HX Edit does). Without it the Stomp dropped the channel within about 70 s; with it the channel still answered after 40 s idle.

- **Closing a channel:** `cmd 0x02` with the normal `00 18` magic, L 8, the next seq and the usual byte-counter arg; the device echoes a header-only `cmd 0x02`. HX Edit closes all three channels when it quits (capture `20261211-054335-connect`, section "close hx edit"), and closes and reopens 1001 once during its connect. **Close before the host restarts.** The bridge restarting with its channels still open (VBUS stays up, so the Stomp only sees a bus reset) left the Stomp answering nothing on the vendor interface in about 2 of 5 restarts: no handshake reply, no close echo for any seq. Only a USB replug cleared it. Tried on a locked Stomp on 2026-12-24, all without effect: closing the old sessions afterwards with their exact seq and byte count (kept in RTC memory), acks with a large credit, CLEAR_FEATURE(ENDPOINT_HALT), SET_INTERFACE, SET_CONFIGURATION 0 then 1, and another restart. So the channels must be closed *before* the USB reset: a hung task no longer resets the chip after 5 s, the bridge task closes the channels first (`watchdogBegin()` in `esp32.cpp`). A program crash on a PC is harmless (8 of 8), as Windows does not reset the device then. With a close before every planned restart, 5 of 5 came back at once (2026-12-11, `firmware/bridge`).
- `cmd 0x18` (0x10 | 0x08) shows up now and then in both directions in HX Edit's captures; meaning unknown, the bridge doesn't send it.

One difference: the reply to "open stream" (seq 7) is a header-only `cmd 0x08` ack at full speed. The first data packet, which holds the total length, comes back as the reply to the first chunk request. Each device packet still arrives as one transfer (a short packet ends it), so the 16-byte header framing is unchanged.

## Full speed: host sends and long messages (bridge firmware, 2026-12-11)

- **Every host packet must fit in one short USB packet** (under the 64-byte max packet size). A single 90-byte request (`op 23` with padded args) got no reply and the channel stopped answering altogether, even keepalives, until reopened. Every request the bridge sent before that happened to be under 64 bytes. Splitting into 60-byte HX packets works: the first with the inner header and 36 payload bytes, then `cmd 0x04` packets with 44 more each. A 2-packet request got its normal reply.
- **Long messages at full speed (solved 2026-12-11).** The Stomp takes a message in **512-byte windows**, counted over the data bytes after each packet's 16-byte header (the 8-byte inner header included). No packet may cross a window boundary, and the next window may only start after the Stomp's ack for the previous one: a packet with the `0x08` bit whose arg is the byte count it has received (it starts at `0x1000` after the handshake, like the host's). The bridge sends 44 data bytes per packet and shortens the last packet before each boundary. Tested with `op 23` padded to 8 KB (188 packets, about 110 ms) and with whole presets through `op 21`. A packet that crosses a boundary gets no ack, and then the Stomp NAKs every OUT packet until **its power is cycled** (a USB replug does not help, because the Stomp keeps its own power). That is what happened in the first attempts, whose 60- and 64-byte packets did not line up with 512. HX Edit at high speed does the same thing with 512 + 32 byte packet pairs (capture `20261211-061132-blocks`).
- **Long messages at high speed (solved 2026-12-24, Windows bridge).** The rule above is not enough at high speed. Every packet from the Stomp (acks, replies, keepalives) carries in its arg how many data bytes it has taken on that channel: `0x200` + the bytes since the channel was opened, the 9-byte open request included (so 521 right after the open; seen in `20261211-054335-connect`). The count often moves by only part of what was sent, 8 bytes of a window say. HX Edit keeps at most 512 bytes beyond that count in flight and sizes each packet to the room left, up to 496 data bytes (a full 512-byte packet), so its packets do not follow fixed windows at all (`20261211-065307-preset-manage`, `20261211-055921-import-export`). Sending 512 bytes after any ack, as the full-speed rule does, overfilled the Stomp twice in the first Windows tests and wedged it until a power cycle, once with 492 + 20 and once with 496 + 16 splits. The bridge now follows HX Edit's rule at high speed (`tune.credit` in `hxproto.cpp`); whole presets (3.6 KB through `op 8`) then go out in 15 or 16 packets in about 0.1 to 0.4 s. The full-speed path is unchanged. (The `0x1000` start mentioned above holds for the host's arg, not the Stomp's.)
- **When the Stomp's USB side freezes (2026-12-24).** Three separate things, all seen on the same day:
  - *Nobody reads its messages.* The args are credits: the host's `0x1000 + bytes received` lets the Stomp send 4096 bytes ahead, the Stomp's `0x200 + bytes received` lets the host send 512. A host that stalls for seconds stops handing out credit while the Stomp keeps queueing messages (about 13 a second while signal goes through it: notification 22 `{82: 0, 68: 10, 121: 27, 106: nil}`), and then the Stomp stops taking packets too. That was the ESP32's undo log.
  - *A stale credit.* After a host that ended without closing its channels, packets of the old session can still arrive during the new handshake. Their count is not ours; believing it left the channel unable to send. The counters now start over at the handshake reply, and a count above what was sent is ignored.
  - *Out of the blue:* once, on the PC, both directions stopped within 0.2 s during ordinary traffic, with matching counts. Cause not proven, and not reproduced in about 5,000 packets. The bridge differed from HX Edit in acking every packet within microseconds (HX Edit: about 8 ms later, one ack for all that came in) and in sending keepalives on busy channels (HX Edit: only after a second without sending); it now does both as HX Edit does.
  - *Recovery:* closing the interface and claiming it again (CLEAR_FEATURE(ENDPOINT_HALT) on both endpoints, then a close of our old sessions and new handshakes) brings it back without a power cycle. About 1 s on the ESP32; without the close the Stomp ignores the first handshakes and it takes up to 16 s. A channel being opened must not hold up the keepalives of the others, or the Stomp drops those. `usbh::recover()` does this when a send times out or nothing arrives for 4 s. The Windows bridge also logs its last 60 transfers when a send times out.
- **`op 21`'s blob (`110`) is MessagePack str16**, like `op 22`'s reply (HX Edit sends `da 0c ad …`). Sent as bin, the Stomp answers `255 {111: -3}` partway through the message and then wedges. With str16 it answers status 1 partway through (after about 1.5 KB, before the message is complete), then notification 20 `{102: tx, 103: 0}` when the preset is loaded.
- `op 39` (add block) refuses a 9th block with `255 {111: -19}`: the Stomp XL holds 8.
- **A block's value count depends on the firmware that saved it.** New firmware params are appended to the plain list: Nonlinear had 13 plain values in presets stored earlier and 18 in a freshly created block; Feedbacker 12 and 13. So the "@" params must be lined up by the block's own plain count (`11.3`), not the catalog's.
- `op 40` (change model) works for any id the Stomp supports and returns the new block's defaults, so it can be used to check a model catalog (`tools/map_models.py sweep`). It refuses (status 255) the dual cab + IR models, splits/joins, FX Loop 3/4 and other routing blocks when used on an effect slot.
- Notification **39** = block focus `{98: slot, 26: 0}`: the block selected on the Stomp (or with a footswitch press). Notification **43** = snapshot renamed `{92: n, 109: name}`. Notification **41** = footswitch LED `{70: switch, 63: on, 66: colour}`, seen together with 49 for footswitch toggles.

## Idle HX Edit session: three channels and keepalives (capture `20261211-054246-hxedit-idle`)

While HX Edit sits connected and idle, it keeps three logical channels open. Each one exchanges a 16-byte `cmd 0x10` packet about once per second in each direction:

| Host addr | Device addr | Host → device arg | Device → host arg |
|---|---|---|---|
| `0x1001` | `0x03EF` | `0x1F47` | `0x0265` |
| `0x1002` | `0x03F0` | `0x1009` | `0x0209` |
| `0x1080` | `0x03ED` | `0x1F15` | `0x02C1` |

- Header layout, little-endian: `len u16 | magic 00 18 | src u16 | dst u16 | 00 | seq u8 | 00 | cmd u8 | arg u32`. Here `len` is 8, meaning the bytes after the first 8.
- Each direction of each channel has its own `seq` counter, incremented by 1 per packet.
- The `cmd 0x10` packets look like acks or keepalives. The `arg` stays constant while idle, so it may be a window or offset value. This needs confirming in the connect capture.
- OpenHX uses only channel `0x1001 → 0x03EF`. (See the connect section below for what each channel is for.)

## HX Edit connect sequence (capture `20261211-054335-connect`, fw `v3.71-32-g1039661`)

`tools/decode.py` now reassembles multi-packet messages and writes `messages.txt`, which holds just the request/response conversation.

### Packet framing (all channels)

`len u16 | magic (00 28 for the channel-open packet, else 00 18) | src u16 | dst u16 | 00 | seq u8 | 00 | cmd u8 | arg u32 | ...`

- `cmd 0x02` opens a channel (the 20-byte packet with magic `0028`, as in OpenHX's HANDSHAKE). Each channel is opened separately.
- `cmd 0x04` and `cmd 0x0C` carry data. Bytes 16–17 are `01 00` for a request and `00 00` for a reply. Bytes 18–19 are the channel's resource id. Bytes 20–23 are the payload length, and the payload starts at byte 24.
- **Long messages are chunked.** The first packet holds the total length at 20–23 and payload from 24. Each following packet (`cmd 0x04`, normally 272 B) carries 256 more payload bytes from byte 16. The receiver acks each chunk with a 16-byte `cmd 0x08` whose `arg` grows by `0x100` each time.
- `cmd 0x10` is the keepalive/ack described above.
- The meaning of the `arg` field is still unclear. It changes with the bytes transferred, so it looks like a running offset or ack counter.

### Channels and resource ids

| Channel | Resource id (first data packet) | Used for |
|---|---|---|
| `1001↔03EF` | 5 (reply carries `P36Main`), then 2 | OpenHX's channel: setlists, preset list, IR list |
| `1080↔03ED` | 6 | **Live preset/editor channel**: current preset, global EQ, settings |
| `1002↔03F0` | 4 | Opened but idle during connect. Probably notifications. |

### Messages (MessagePack envelope: `102` tx id, `100` opcode, `101` args → `103` status, `104` result)

| Ch | Op | Args | Result | Meaning (best guess) |
|---|---|---|---|---|
| 1080 | 76 | `{}` | `{63: true, 55: [110, .707, 0, 2000, .707, 0, 8000, .707, 0, 19.9, 20100]}` | Global EQ: on, 3 bands of (freq, Q, gain), low cut, high cut |
| 1080 | 24 | `{118: n}` | `{118: n, 119: value}` | **Read global setting n.** Seen: 128→0, 14→2, 73→1, 136→0, 27→false, 15→40.0 |
| 1080 | 23 | - | `{107: setlist, 108: slot, 109: name, 117: false, 83: [5916, 0], 92: 0}` | Current preset: setlist 0, slot 0, "BASS: Woody Blue"; 117 is probably "edited" |
| 1080 | 22 | - | `104` = a 3,542-byte binary string | **The whole current preset** (format below) |
| 1080 | 99 | `{}` | `{63: false}` | Unknown on/off state (looper? tuner?) |
| 1001 | 254 | `{}` | null | Session open (as in OpenHX) |
| 1001 | 0 | - | `[{0: "PRESETS"}]` | Setlist names |
| 1001 | 1 | `{107: 0, 101: 2}` | `[{slot: {109: name, 123, 124, 125}}, ...]` | Preset list for a setlist. Empty slots are left out. |
| 1001 | 112 | - | null | Unknown |
| 1001 | 13 | `{101: 2}` | `[{112: idx, 109: "E120 Fixed", 104: md5, ...}]` | **IR list** (name and hash per IR) |

### Preset blob (op 22), decoded by `tools/blob.py`

The blob is: msgpack str `"l6-helix\0"` + msgpack str16 holding 12 × u32 LE offsets (an index) + **one MessagePack map** at byte 61:

| Key | Content |
|---|---|
| 7 | Device: `36: "P36"` (product code), `37: "v3.71-..."` (firmware) |
| 0 | **Signal chain**: `22` is a list of slots, where `19` = slot type (0 input, 6 block, 1 output, 2 split, 3 merge, 8 empty) and `20` = slot data. For a block, `20.24.25` = **numeric model id**, `20.10` = **enabled**, `20.11.4` = **parameter values by position**, and `20.9` is the channel/stereo flags |
| 3 | Block display info: name ("Simple Pitch", "Thrifter Fuzz", "1x18 Woody Blue", "Deluxe Comp", "Chorus", "Simple EQ", ...) and an id field |
| 10 | Snapshots (about 2 KB): per-snapshot block states and parameter values |
| 2 | Controller/footswitch assignments, it seems (all zeros in this preset) |
| 5 | Preset-wide values: `16: 120.0` = tempo, plus others |
| 4 | 13 nulls (unknown, maybe snapshot names) |
| 1, 6 | Small or unknown |

### Building a blob (`tools/blob.py encode`, checked byte for byte on 128 stored presets)

The Stomp's encoding is MessagePack's shortest form with four exceptions: floats are always float32, strings over 31 bytes are str16 (never str8), and the controller tables `2.0[]` (int16) and `2.1[][]` (uint8) keep a fixed width. The 12 index offsets are the map's start, then where keys 0, 1, 3, 4, 2, 5, 6, 7, 10 and 12 begin (a missing key points at the end). The Stomp writes the keys in the order 7, 0, 1, 3, 4, 2, 5, 6, 10 (12). `encode(decode_raw(b)) == b` for all 128.

Two generations of blob are stored: the current one (111 presets) has the Powercab/DT globals (5.252/253/380/381), 16 Command Center entries per snapshot and `None` as the first item of each block state; 17 older presets have 14 entries and `False`. HX Edit's import writes the current one (3,702 B for CLAUDE TEST, which reads back as 3,542 B in the old format).

### Blob ↔ `.hlx` (`tools/hlx.py`, checked against HX Edit's backup of the same 128 presets)

Export matches HX Edit's `.hlx` exactly for all 128; importing HX Edit's `.hlx` gives the Stomp's own blob for 110 of the 111 current-format presets (floats compared at 6 digits). The map:

- **Chain** `0.22`: slot 0 input A `{5: @input, 7: [noiseGate, threshold, decay]}`, 1–8 path A positions 0–7, 9 output A `{6: @output, 7: [pan, gain]}`, 10 split `{14: input B, 15: {8: model, 13: position + 1, 10: enabled, 7: values}, 18: split on}`, 11–18 path B, 19 merge `{16: output B, 17: …, 18}`; `0.21` = 1 for topology SABJ. Without a split the `.hlx` shows positions 0/8 while the Stomp keeps 1/9.
- **Block** (type 6) `{24: {23: has a 2nd model, 25: model id, 26: 2nd model id}, 9: kind, 10: enabled, 11: {2: count, 3: plain count, 4: values}, 12: the 2nd model's values}`; IR blocks have `27` (the IR's md5) instead of `12`. The 2nd model is the cab of an amp+cab or cab+cab block; the `.hlx` writes it as `cab0`, `cab1`… with `@cab` in the block. Kind → `@type`: 1/24/25 → 0, 17 → 1 amp, 15/31 → 2 cab, 18/33 → 3 amp+cab, 16/32 → 4 cab+cab, 19 → 5 IR, 8/9 → 7 delay/reverb/FX loop; looper slots (type 7) `{8: model, 9: 22, 10, 7}` → `@type` 6. Blocks are named `block0…` in path/position order. `@stereo` only for models with both variants; a mono block also lists its stereo-only params at their defaults; amps get `@bypassvolume` 1.0 (not stored). Two models (VIC_FeedbackSim, ReverbNonLinear) store fewer plain values than Helix.sym lists.
- **Values**: by position, plain params in Helix.sym order then "@" params (see `make_catalog.py`); the `.hlx` writes floats with 6 significant digits (C++'s default precision), so it is slightly lossy.
- **Controllers** `4[c]` (c = controller number: 1 EXP 1, 2 EXP 2, 3–10 footswitches 1–8, 12 Snapshot, …): `{0: assignment index, 1: {0: c, 2: min, 3: max, 5: slot, 6: {28: 0 block / 1 its cab, 29: value index}, 7: cab flag, 13: snapshot_disable}}`.
- **Snapshot-controlled params** are assignments to controller 12 (`@controller: 12` in an .hlx; min/max = the param's own range). The chain (`0.22`) keeps the value the preset was saved with and is not updated when the snapshot changes, also not in the op 22 edit buffer: the live value is `10.10[10.6].2[assignment][2]`. The bridge applies it when it parses the blob (2026-12-12; checked on Woody Blue, whose four snapshots carry their own Auto Filter Mix and amp Drive).
- **Footswitches** `3.8[k]` (switch k+1): entries `{10: order?, 11: {0: 1 bypass / 2 parameter / 3 command, 5: label, 6: LED colour, 7: on, 8: slot, 9: param ref}, 12: momentary, 13: custom label set, 14: custom label}`; the first entry is `@fs_primary`; `3.7` = global `@pedalstate`.
- **Snapshots** `10.10[0..3]`: `{0: valid, 1: 16 Command Center entries [slot or 16, fs_enabled, 7 values], 2: 64 controller values [fs_enabled, assignment index, value] (unused [false, 64, nil]), 3: 20 slot states [?, on] indexed by slot (empty slots read on), 4: name, 5: tempo, 12: LED colour, 14: custom name}`; `10.6` current snapshot; `10.8` the number of controller assignments (all of `4[]`, in all 128 backed-up presets). If `10.8` is too low, editing a snapshot-controlled parameter makes the Stomp treat it as a new assignment: every snapshot gets the new value and the values of other parameters can get mixed up (2026-12-24, Woody Blue; `tools/hlx.py` used to write 0).
- **Globals** `5`: 16 tempo, 30 guitarinputZ, 134 guitarpad, 45–56/111–116 Variax, 252/253/380/381 Powercab/DT; `6.98` cursor slot; `12` the IR uuid table (`irUuidTable`).
- **Command Center** `2.0[n]` type, `2.1[n]` 7 values; n 0–5 Inst1–6, 6–13 FS1–8. Seen: 16 looper (`@behavior`, `@press`, `@relhold`), 19 program change (`@program` …).
- Not in an `.hlx`: the firmware that made the preset (7.35; the `.hlx` has the current one), `10.7`, the order of a switch's 2nd+ entries.

**Op 21 from the bridge (2026-12-12):** `POST /api/preview` loads a preset and replaces its edit buffer with a blob converted from an `.hlx`; the Stomp answers status 1, then notifications 39, 21 and 20, and reading the edit buffer back shows the change (a renamed snapshot, a changed Mix). **The Stomp drops channels whose host keepalives stop for a few seconds** (seen 2026-12-12): two host stalls of about 3 s within a few seconds silenced all three channels until the bridge reopened them. The stalls were the bridge's own: MCP `get_preset` read the 300 KB model table a byte at a time (3.4 s) in the web server's task, which ran at priority 10 on the USB task's core. Fixed with a buffered reader (0.27 s) and the web task pinned to the other core; the bridge now logs any keepalive that goes out more than 600 ms late.

## Control commands (captures `20261211-054727-preset-nav`, `20261211-055035-params`)

All of these go on the live channel `1080→03ED`, inside the normal envelope (`100` op, `101` args).

| Op | Args | Effect |
|---|---|---|
| 20 | `{107: setlist, 108: slot}` | **Load a preset.** The reply has status 1 (async). Completion arrives as notification 20 (below). |
| 88 | `{92: n}` | **Select snapshot** n (0-based) |
| 78 | `{98: block, 26: 0}` | Select (focus) a block, i.e. the cursor |
| 30 | `{98: block, 29: true, 26: 0, 28: param, 119: value}` | **Set a parameter.** `28` is the index in the block's value list. The reply echoes the args. Dragging a knob sends about 60 of these per second. |
| 30 | `{98: block, 29: false, 26: 0, 28: 0, 119: int}` | `29: false` seems to address the block's special "@" params. Here it set the cab's `@mic` (the last item in the value list; `11.2` counts it, `11.3` doesn't). |
| 41 | `{98: block, 59: bool}` | **Turn a block on or off** |
| 23, 22 | - | HX Edit re-reads the preset name and blob after every preset or snapshot change |

`98` (block) is the **index into the preset's signal-chain list** (key `0.22`): input = 0, then the blocks in order. `26` is always 0 so far. It may select the A/B part of a dual block, or the DSP.

On channel `1001→03EF`:

| Op | Args | Effect |
|---|---|---|
| 4 | `{107: setlist, 108: slot, 101: 2}` | **Read any stored preset's blob without loading it** (HX Edit's export). It's wrapped in op 255 … op 254, which look like begin/end of an exclusive section. |

## Preset write, export and model change (capture `20261211-055921-import-export`)

| Ch | Op | Args | Effect |
|---|---|---|---|
| 1001 | 255 / 254 | `{}` | **Begin / end** an exclusive storage section. It brackets every op 4 and op 8 sequence. |
| 1001 | 4 | `{107, 108, 101: 2}` | Read a stored preset blob. A setlist export (`.hls`) does this for all 128 slots in about 2.4 s. |
| 1001 | 8 | `{107: setlist, 108: slot, 109: name, 123: false, 124: false, 125: 0, 110: <blob>}` | **Write a whole preset into a slot** (HX Edit's Import). Status 1 (async); notification 6 `{107, 108, 109}`, then notification 1 `{102: tx, 103: 0}` when it's stored. Afterwards HX Edit re-reads the list with op 1. The blob written was 3,702 B, against 3,542 B when the same preset was read. The difference still needs checking before the bridge writes presets. |
| 1080 | 40 | `{98: block, 100: {23: false, 25: model id, 26: -1}}` | **Change a block's model.** The reply holds the new block's full slot data, including default params and IR hash `27`. Followed by notifications 49, 31 `{98, 70, 79}` and 49. |
| 1080 | 33 | `{102: 6}` | Reads controller/footswitch assignment info, it seems (the reply lists assignable items, e.g. "Impulse Response") |
| 1001 | 109 | `{64: model id, 106: false}` | Unknown. Sent after a model change; maybe "recently used" or favourites. |

**Careful:** this capture's "import" wrote BASS: Woody Blue into **setlist 0 slot 13** (it held a v3.02 template preset before), and the "clear" step was skipped.

## Signal-chain editing (capture `20261211-061132-blocks`, preset Guitar Wah Pedal)

All on the live channel `1080→03ED`, editing the **current preset's edit buffer** (nothing is stored until a save):

| Op | Args | Effect |
|---|---|---|
| 39 | `{98: slot, 99: {19: 6, 20: {24: {23: false, 25: model, 26: -1}, 9: 1, 10: true}}}` | **Add a block** of the given model in an empty slot. The reply has the full block with default params. Notification 49 `{121: 10, 106: {98}}`. |
| 40 | `{98: slot, 100: {23: false, 25: model, 26: -1}}` | **Change a block's model** (seen with id 683, so ids go past 681) |
| 28 | `{98: slot}` | **Delete a block.** Notification 49 `{121: 14}`. |
| 43 | `{75: from slot, 76: to slot}` | **Move a block** to another slot. Moving slot 4 → 14 put it on the lower (B) path; 14 → 4 moved it back. Notifications 49 `{121: 13}` and 26 (path/split layout). |
| 21 | `{110: <preset blob>}` | **Replace the whole edit buffer with a blob.** HX Edit used this for a drag within the top path, which is why another block moved too. Async: status 1, then notification 20 when done, then 34, 39, 31 and 21. **Useful for the AI agent: build a whole preset and preview it live without saving.** |

Slot numbers: key `0.22` is a list of 20 slots. 0 = input, 1–8 = path A, 9 = output, 10 = split, 11–18 = path B, 19 = join. Key `19` of each slot is its kind: 0 input, 1 output, 2 split, 3 join, 6 block, 7 special (IR 1024/looper style), 8 empty.

Key `20.9` of a block is its **family**, which `op 39` must get right: 1 most effects, 8 delay/reverb, 17 amp/preamp, 15 cab, 31 IR cab, 9 FX loop, 25 send/return, 19 IR, 24 poly pitch. Dual blocks set `24.23: true` and `24.26` = the second model, with its values in key `12`: 18 amp + cab, 33 amp + IR cab, 16 cab + cab, 32 pan IR cab + pan IR cab (the "with pan" IR cabs only exist as halves of a dual). The Stomp does not always check the family (it took amp + IR cab as 18), so the bridge looks it up in `models.tsv` instead of guessing. A plain effect added with family 1 can be switched to any model `op 40` accepts, and `op 40` then sets the family itself; that is how the bridge adds most models. Notification 49's `121` seems to name the kind of change (17 = on/off, 10 = block added/replaced, 14 = deleted, 13 = moved, 47 = model changed).

Discarding edits: there is no "revert" command. HX Edit reloads a preset (op 20) and the edits are dropped. `117` in op 23's reply stays false even while edited, so the "edited" flag is somewhere else.

## Actions on the Stomp itself (capture `20261211-061352-stomp-controls`, BASS: Woody Blue)

Everything shows up as notifications on `03F0→1002`; HX Edit only reacts.

| Event | Payload | Meaning |
|---|---|---|
| 39 | `{98: slot, 26: 0}` | Block focus moved. Touching a footswitch (it's touch-sensitive) or scrolling sends this before the press. |
| 41 | `{70: footswitch, 63: on, 66: LED colour}` | **Footswitch pressed.** It's followed by 49 `{121: 17, 106: {98, 59}}` for the block it toggled. Colour is 0xRRGGBB (e.g. 8716032 = 0x850000 when on, 527360 = 0x080C00 when off; dim = off). |
| 22 | `{118: 132, 119: bool}`, `{118: 21, 119: 0/1}` | Toggled by footswitch/menu actions; meaning still unknown (perhaps a screen or footswitch-page state) |
| 22 | `{121: 26, 106: {63: bool}}` | **Tuner** opened (`63: false`) or closed (`true`). While it's open, a burst of payloads the decoder shows as `null`; probably tuner pitch data in another format, still to decode. |

After every footswitch event HX Edit sends op 33 `{102: n}` and gets the footswitch's assignment: `{67: [{59: on, 66: colour, 69: {109: block name, 98: slot, …}}]}`. So **op 33 = read footswitch n**, and footswitch n+1 ↔ `102: n`.

Not captured: tap tempo (no notification at all, maybe only the tempo setting 16 changes when the tempo actually changes), knob 1 on an amp (only block focus events appeared, so the knob probably wasn't turned on the parameter page), and snapshot selection on the Stomp (skipped).

## Snapshots (capture `20261211-062012-snapshots`, BASS: Woody Blue)

| Op | Args | Effect | Notification |
|---|---|---|---|
| 88 | `{92: n}` | Select snapshot n (0-based) | 42 `{92}` start, 23, 49 for each block whose on/off differs, 46 `{92}` end |
| 89 | `{92: n, 109: "NAME\0"}` | **Rename snapshot** n | 43 `{92, 109}` |
| 90 | `{}` | **Copy the current snapshot** to the clipboard (on the device) | 44 `{92, 93}` |
| 91 | `{}` | **Paste into the current snapshot** | 44, then a full snapshot change (42 … 46) |
| 30 | (as usual) | A parameter edited while a snapshot is selected goes to that snapshot when the parameter is snapshot-controlled | - |

After every snapshot change HX Edit reads global setting 73 (value 1), probably the "Snapshot edits: recall/discard" preference. Snapshot names, block states and per-snapshot values live in preset key `10`.

## Global settings and assignments (capture `20261211-063343-settings`)

| Ch | Op | Args | Effect |
|---|---|---|---|
| 1080 | 24 | `{118: id}` | Read a global setting → `{118, 119 value}` |
| 1080 | 25 | `{118: id, 119: value}` | **Write a global setting.** Echoed as notification 22. |
| 1080 | 76 | `{}` | Read Global EQ → `{63: enabled, 55: [lowFreq, lowQ, lowGain, midFreq, midQ, midGain, highFreq, highQ, highGain, lowCut, highCut]}` |
| 1080 | 56 | `{98: block, 102: footswitch}` | **Assign a block's on/off to a footswitch.** Notifications 33 `{98, 70: old fs}` and 31 `{98, 70: new fs, 79: true}`. |
| 1080 | 37 | `{98: block, 95: ?, 96: ?, 74: 0, 71: controller}` | **Controller assign** for a block parameter; `71: 0` clears it. The reply holds the assignment (`0`, `1` controller, `4`, `5` block, `9`, `10` min/max?, `11`). Notification 34. |
| 1001 | 6 | `{107, 108, 109: name}` | Probably **rename a stored preset**: sent during the tempo step with the unchanged name. The stored Woody Blue blob is byte-identical before and after, so it didn't save the edits. Notification 6, then 1 (done). |

Global setting ids seen: 15 (40.0), 16 tempo, 21, 27, 28 current preset, 73 (snapshot edits?), 95, 96 (the toggle changed in this session), 129–131, 132, 136, 190 Global EQ low freq, 192 low gain, 199 low cut, 201, 202. A Global EQ drag sends op 25 about 4 times a second.

**Confirmed from the bridge (2026-12-11):** op 24 answers status 0 for ids 0–136, 150–164 and 190–203; values come back as bool, int, float or nil. **190–200 are the 11 Global EQ values in op 76's order**, **203 is Global EQ on/off** (op 76 key 63 follows it), and **op 25 `{118: 16, 119: bpm}` sets the tempo**. The bridge writes only ids in its table with ranges (`store.cpp`; the mapped Global Settings below, 16, 190–200 and 203) and keeps the old value in its undo log.

**All global settings at once, and their names (2026-12-11, HX Edit backup):** op 85 `{}` on the editor channel answers `{104: bin}`, the bin holding a msgpack map `{0: [{150: v}, … {164: v}] DSP, 1: [{190: v}, … {203: v}] Global EQ, 2: [{0: v}, … {136: v}] System, 3: [{0: v}, … {10: v}] Tuner (its own ids), 4: nil}`; unused ids are nil. HX Edit's .hxb backup stores the same values by name (`DSP`, `EQ`, `System`, `Tuner`). The names come from tables in HX Edit.exe: 24-byte records `{name pointer, id, type 0 int / 1 float / 2 bool, float default, int default, flags}` ending at id 0xFFFF; HX Edit picks the table by device id in code (`cmp edi, 0x0021000B; mov edi, table` for the Stomp XL). All 127 backup names matched the op 85 values. Examples: 15 TempoGlobal, 16 TempoPreset, 17 TempoSelect, 22 DisplayMainBrightness, 27 PresetNumbering, 28 LastActivePreset, 67 SnapshotMode, 73 SnapshotEdits, 86 TunerRefFreq, 127 AutoImpedence, 130/131 FS7/FS8Function, 136 LinkDualCabs, 156 MasterVolSelect, 157 MasterVolState, 158 HeadphoneMonitor. HX Edit names both 91 and 92 `TunerString4`. Flag 256 marks device state (LastActivePreset, LastHomeView ...). The tables hold no ranges or option names (those were mapped on the Stomp, below); `tools/make_catalog.py` puts the names into `models.tsv` (G lines, local only), and the page and MCP show the rest read-only.

**The Global Settings screens, mapped (2026-12-11, `tools/settings_map.ps1`):** each knob of the Stomp XL's Global Settings was swept end to end while the bridge logged notification 22 (`setting <id> <name> = <value>`), and the labels were read off the screen. Fully left is the lowest value (false for a bool). HX Edit's names often differ from the screen's: Input Level is `GuitarPad`, Send/Return L/R are `FX1/FX2InstLine`, Volume Controls is `MasterVolSelect`, Phones Monitor is `HeadphoneMonitor`, the tuner reference (425–455 Hz, whole steps) is `TunerRefFreq`. The second knob on Preferences page 4 (`LinkDualCabs`, Off/On) is not in the manual. Several settings have more positions than the manual lists (Stomp Select 4, Snapshot Mode 3 with Toggle, MIDI Base Channel 17 with Omni). The bridge writes all of these (`store.cpp` DEFS), plus tempo 16 and Global EQ:

| Submenu | Setting (screen name) | id | type | values |
|---|---|---|---|---|
| Ins/Outs | Input Level | 31 | bool | false Inst, true Line |
| Ins/Outs | Output Level | 94 | bool | false Inst, true Line |
| Ins/Outs | Send/Return L | 2 | bool | false Inst, true Line |
| Ins/Outs | Send/Return R | 3 | bool | false Inst, true Line |
| Ins/Outs | Return Type | 154 | int | 0 Return, 1 Aux In |
| Ins/Outs | USB In 1/2 Trim | 153 | float | -60 to 18 dB |
| Ins/Outs | Phones Monitor | 158 | int | 1 Main L/R, 2 Send |
| Ins/Outs | Volume Controls | 156 | int | 1 Phones, 2 Main+HP |
| Preferences | Bypass Type | 81 | bool | false Analog, true DSP |
| Preferences | Snapshot Edits | 73 | int | 0 Recall, 1 Discard |
| Preferences | Tempo Pitch | 65 | bool | false Authentic, true Transparent |
| Preferences | EXP/FS Tip | 95 | bool | false EXP 1, true FS7 |
| Preferences | EXP/FS Ring | 96 | bool | false EXP 2, true FS8 |
| Preferences | Tip Polarity | 68 | int | 0 Normal, 1 Inverted |
| Preferences | Ring Polarity | 69 | int | 0 Normal, 1 Inverted |
| Preferences | Preset Numbering | 27 | bool | false 01A-32D, true 000-127 |
| Preferences | Snapshot Reselect | 103 | int | 0 Reload, 1 Toggle Previous |
| Preferences | Auto In-Z | 127 | int | 0 First, 1 Enabled |
| Preferences | Link Dual Cabs | 136 | int | 0 Off, 1 On |
| Footswitches | Stomp Select | 17 | int | 0 Off, 1 Touch, 2 Press, 3 Both |
| Footswitches | Stomp Mode | 19 | int | 0 4 Switch, 1 6 Switch |
| Footswitches | Preset Mode | 18 | int | 0 Momentary, 1 Latching |
| Footswitches | Snapshot Mode | 67 | int | 0 Momentary, 1 Latching, 2 Toggle |
| Footswitches | Up/Down Switches | 20 | int | 0 Bank, 1 Preset, 2 Snapshot |
| Footswitches | Swap Up/Down | 117 | int | 0 Off, 1 On |
| Footswitches | TAP Function | 129 | bool | false TAP/Tuner, true All Bypass |
| Footswitches | FS7 Function | 130 | int | 0 TAP/Tuner, 1 Stomp 7, 2 Bank Up, 3 Bank Down, 4 Preset Up, 5 Preset Down, 6 Snapshot Up, 7 Snapshot Down, 8 All Bypass, 9 Toggle EXP |
| Footswitches | FS8 Function | 131 | int | 0 TAP/Tuner, 1 Stomp 8, 2 Bank Up, 3 Bank Down, 4 Preset Up, 5 Preset Down, 6 Snapshot Up, 7 Snapshot Down, 8 All Bypass, 9 Toggle EXP |
| EXP Pedals | EXP 1 Position | 66 | int | 0 Snapshot, 1 Preset, 2 Global |
| EXP Pedals | EXP 2 Position | 71 | int | 0 Snapshot, 1 Preset, 2 Global |
| MIDI/Tempo | MIDI Base Channel | 9 | int | 0–15 = channel 1–16, 16 Omni |
| MIDI/Tempo | MIDI Thru | 10 | bool | false Off, true On |
| MIDI/Tempo | Rx MIDI Clock | 13 | int | 0 Off, 1 MIDI, 2 USB, 3 Auto |
| MIDI/Tempo | Tx MIDI Clock | 76 | int | 0 Off, 1 MIDI, 2 USB, 3 MIDI/USB |
| MIDI/Tempo | Tempo Select | 14 | int | 0 Snapshot, 1 Preset, 2 Global |
| MIDI/Tempo | Global BPM | 15 | float | 30 to 240 BPM |
| MIDI/Tempo | Tempo | 16 | float | 30 to 240 BPM |
| MIDI/Tempo | USB MIDI | 11 | bool | false Off, true On |
| MIDI/Tempo | MIDI PC Rx | 12 | int | 0 Off, 1 MIDI, 2 USB, 3 MIDI/USB |
| MIDI/Tempo | MIDI PC Tx | 77 | int | 0 Off, 1 MIDI, 2 USB, 3 MIDI/USB |
| Displays | LED Rings | 25 | bool | false Off/Brt, true Dim/Brt |
| Displays | Tap LED | 26 | bool | false Off, true On |
| Tuner | Tuner Reference | 86 | float | 425 to 455 Hz |

HX Edit's .hxb backup (zlib parts in an `AF6L` container): the global settings JSON, every IR as a 48 kHz float WAV, "umds" (1164 per-model user defaults) and all presets as .hlx JSON. It reads them with op 85, op 13/12/11 and op 4 per preset.

## Preset management (capture `20261211-065307-preset-manage`, slot 13)

| Ch | Op | Args | Effect |
|---|---|---|---|
| 1001 | 6 | `{107, 108, 109: name}` | **Rename a stored preset** (confirmed). Status 1, then notifications 1 and 6. |
| 1080 | 71 | `{107, 108, 109: name}` | **Save the edit buffer** into a slot under a name (Ctrl+S). Notification 5 `{107, 108, 116: u32 checksum}`, then 6. |
| 1001 | 8 | `{107, 108, 109, 123, 124, 125, 110: blob}` | Write a blob into a slot. HX Edit's Paste is a read (op 4) followed by this. |
| 1001 | 2 | `{107: setlist, 110: <msgpack list>, 101: 2}` | **Reorder the setlist.** The list is the whole new order: each entry is `{id: {109: name, 123, 124, 125}}`, in display order. Ids are stable and not the same as the position (this Stomp already has 6/7/10 shuffled: position 6 is id 7, Looper). Notification 3, then 1. |

Op 20 and op 4 take the **position** (`108`). After the swap, CLAUDE TEST (id 13) was loaded as `108: 14`. Op 1's list gives `{id: …}` in position order, which is how to translate.

**Test slot:** setlist 0, position 13 ("CLAUDE TEST") is the place for experiments. Since 2026-12-11 (Adam) the bridge may write any slot, but each write names the preset it expects there (refused otherwise) and keeps the replaced blob in its undo log first.

**Confirmed from the bridge (2026-12-11):** op 8 with the blob as **str16** (bin is refused with `111: -3`) and the name with a trailing NUL writes a slot byte for byte (re-read with op 4 is identical); status 1, then notifications 6 and 1 `{102: tx, 103: 0}`. Op 6 rename: status 1, then notification 1. Op 71 saves the edit buffer (status 0) and makes the target the current preset. Writing the slot of the loaded preset makes the Stomp reload it by itself.

There is no "clear" in HX Edit's right-click menu. Clearing a slot is presumably writing a blank preset with op 8.

## IRs (capture `20261211-064906-leftovers`)

All on `1001→03EF`, bracketed by op 255 … 254 like preset writes:

| Op | Args | Effect |
|---|---|---|
| 13 | `{101: 2}` | List IRs → `[{112: slot, 109: name, 104: md5, 123, 124, 125}]` |
| 9 | `{112: slot, 113: checksum, 109: name + NUL, 114: 1, 115: 3, 123: false, 124: false, 125: 0, 110: <8192 B as str16>}` | **Import an IR** (confirmed from the bridge). 8192 B = 2048 float32 little-endian samples at 48 kHz; HX Edit converts the .wav first. **`113` is the sum of the 2048 samples read as little-endian uint32, modulo 2³²**: with a wrong value the Stomp still answers status 1 and notification 1 but quietly doesn't store the IR. Status 1, then notification 1 when stored; the list read right after may not show it yet. |
| 15 | `{112: slot}` | **Delete an IR** |

Slots count from 0 here; IR blocks (IR 1024/2048, models 149/150/708) pick one with their first param **IR Select = slot + 1** (an ordinary op 30), and the Stomp then sets the block's key `27` to that IR's md5. Presets refer to IRs by that md5 (the md5 of the 8192 sample bytes), so a preset blob that uses an IR contains its md5 as text. **Reading an IR back** (HX Edit's backup, capture `20261211-172523-backup`): inside op 255/254, op 12 `{112: slot}` answers `{112, 113 checksum, 109 name+NUL, 114: 1, 115: 3, 123, 124, 125}` (an empty slot answers status 0 too, with `113: 0`, name `"\0"`, `114: 0`, `115: 1`), and op 11 `{112: slot, 101: 2}` answers `{104: the 8192 sample bytes}`, whose uint32 sum equals key 113. The bridge keeps an IR this way before it deletes or overwrites one, so IR changes are undoable.

## Dual blocks, special blocks and the fixed slots (from the bridge, 2026-12-11)

- **Dual blocks** (`24.23: true`): the second model's params are set with op 30 `{98: slot, 29: true, 26: 1, 28: index, 119: value}`; `26: 0` is the first model. Notification 30 carries the same `26`. The bridge calls the second model's params 64 + index.
- **Special blocks** (slot kind 7: loopers): model in `20.8`, family `20.9`, on `20.10`, values in `20.7` (`{2, 3, 4}` like key 11). op 30 by slot works on them.
- **Input / output** (slots 0 and 9): values in `20.7` (input: gate on, threshold, decay; output: pan, level), catalogued as models 147 and 181. **Split / merge** (10 and 19): the model is nested, `20.15` / `20.17` with `8` model (257 Split Y, 151 Mixer, ...) and `7` values. op 30 by slot number sets all four.

## Not captured (and not needed yet)

- **Tap tempo:** no traffic at all, perhaps because TAP was reassigned on this Stomp.
- **Knob on the amp:** only setting 132 toggled. Knob turns do show up as notification 30 (seen for the cab in session 3).
- **Tuner pitch:** the tuner stream arrives while the tuner is open, but the decoder shows it as `null`; it needs an instrument plugged in to see values change.

## Model id map (`tools/modelmap.py` → `data/model-ids.json`)

Built by pairing the 128 op-4 blobs with the `.hls` export of the same moment and matching blocks by parameter values. **250 ids mapped, none ambiguous.** Mono and stereo variants have different ids (Deluxe Comp is 119 mono and 124 stereo; Simple 3-Band EQ is 132 and 136). Ids range up to about 400, and the catalog has 681 models, so models that appear in none of the presets still need mapping. Two ways to fill the gaps: add the model in HX Edit and capture the op 40, or note that most ids look grouped by category (amps from 0, cabs around 55–74, delays around 83–94, dist 95–106, comp/gate around 119–124, EQ around 129–136), which helps guesswork.

## Notifications (device → host on channel `03F0→1002`)

The Stomp pushes these for changes made in HX Edit **and on the Stomp itself**. That's all the web page needs for live updates. Envelope: `{105: event, 106: data}`. The data is usually `{82, 68, 121, 106: payload}`, where 82/68/121 are still unknown, possibly a type/size descriptor.

| Event | Payload | Meaning |
|---|---|---|
| 20 | `{102: tx, 103: status, 104}` | Async completion of a request (seen after op 20) |
| 8 | `{107, 108}` | Preset change starting (setlist, slot) |
| 4 | `{107, 108}` | Preset change finished |
| 22 | `{118: setting, 119: value}` | Global/runtime setting changed. Seen: 16 = tempo 120, 15 = 40.0, 28 = current preset slot, 21 and 132 toggled by footswitches on the Stomp |
| 39 | `{98: block, 26: 0}` | Block focus changed |
| 30 | `{98, 29, 26, 28, 119}` | **Parameter changed**, same shape as op 30. Turning knob 1 on the Stomp produced these (cab `@mic` 4→7→4). |
| 49 | `{98: block, 59: bool}` | Block on/off changed (also sent per block when a snapshot changes) |
| 42, 23, 46 | `{92: n}`, `{23: 0}`, `{92: n}` | Snapshot change start, ?, end |

The Stomp also sends **USB MIDI Program Change** on every preset change (PC 1, 3, 0, …).

## Mapping the preset blob onto `.hlx` (export `captures/20261211-055035-params/export-woody-blue.hlx`)

The blob's signal-chain list matches the `.hlx` blocks one to one, and the values follow the `.hlx` parameter order:

| Slot | Model id | `.hlx` model |
|---|---|---|
| 1 | 300 | HD2_FilterAutoFilter |
| 2 | 136 | HD2_EQSimple3Band |
| 3 | 119 | HD2_CompressorDeluxeComp: values `[Threshold, Ratio, Attack, Release, Mix, Level, Knee]` |
| 4 | 296 | HD2_PitchSimplePitch |
| 5 | 386 | HD2_DistThrifterFuzz |
| 6 | 350 | HD2_AmpWoodyBlue (`9: 17`) |
| 7 | 366 | HD2_Cab1x18WoodyBlue (`9: 15`): `[Distance, LowCut, HighCut, EarlyReflections, Level, @mic]` |
| 8 | 166 | HD2_Chorus |
| 9 | - | output; 10 = split, 19 = join |

**Numeric model id → symbolicID: solved. `res\Helix.sym` is a list whose position is the model id** (it agrees with all 250 ids mapped from presets, covers 829 of its 833 entries, and its symbols carry the variant, e.g. `...Stereo` / `...Mono`). Its per-entry parameter list gives the variant's plain params in value order. See `tools/make_catalog.py`. Older background: `res\HelixModelDefs.bin` is a MessagePack list of 681 model definitions with names, params, ranges and defaults, but it has no numeric id: its list position doesn't match, and neither does alphabetical order. HX Edit's own binaries don't contain the table either. Plan: export the whole setlist (`.hls`, session `import-export`), read every stored preset with op 4, and pair the models up by slot. That covers every model in the presets on the device. Models in no preset can be mapped later by adding them in HX Edit and capturing.

### Model catalog (local only)

HX Edit ships `res\HX_ModelCatalog.json` and `res\*.models`. The `.models` files list every model's `symbolicID`, display name, and an ordered `params` list with name, type, min, max and default. That order should match the positional values in `20.11.4`, so this catalog gives the AI agent names and ranges for every parameter. Still missing: the map from the numeric model id (`25`) to `symbolicID`, which is probably in `res\HelixModelDefs.bin`. These are Line 6 files, so the bridge should read them from the local HX Edit install, not redistribute them. The other two channels (`0x1002/0x03F0` and `0x1080/0x03ED`) are new. One of them probably carries the live updates (knob or preset changes made on the Stomp).

# Capture checklist

Goal: record every HX Edit operation so the bridge can do all of it over USB.
Each session below is one `capture.ps1` run. Keep sessions short and focused:
one feature per capture is much easier to decode than one giant capture.

## Before the first capture

1. In HX Edit, make a **full backup** (File > Create Backup) and keep the file. Everything below edits presets.
2. Pick a **scratch preset slot** (e.g. the last one, 125D) and do all edits there.
3. Export that scratch preset to `.hlx` before and after each editing session.
   The `.hlx` is JSON, so it is the ground truth for what the USB bytes mean.
   Save exports in the capture's folder.

## How to label

- Type the label **before** doing the action, press Enter, then do the action, then wait about 2 seconds.
- Put exact values in the label: `amp Drive 5.0 -> 7.5`, not `turn drive`. The point is to match the bytes to known numbers.
- Do one change per label. Repeat important ones with different values, such as 0, max, and a mid value, to reveal the number encoding.

## Sessions

| # | Name | What to do (one label each) | Why |
|---|---|---|---|
| 1 | `connect` | Start the capture with HX Edit closed. Plug in the Stomp (or power it on). Open HX Edit and wait until it shows the presets. Close HX Edit. | Enumeration, descriptors, full handshake, initial sync |
| 2 | `preset-nav` | Select 5 different presets in HX Edit, then press the footswitches on the Stomp to change preset | Select command, and device-to-host notifications |
| 3 | `params` | On one block, change each type of parameter: a knob (Drive 0 -> 5 -> 10), a dB value, a ms or Hz value, an on/off switch, a list choice (a mic, for example) | Parameter set message, value encoding |
| 4 | `params-from-stomp` | Turn knobs and toggle a block on the **Stomp itself** with HX Edit connected | Live updates for the web page |
| 5 | `blocks` | Bypass and enable a block, add a block, change its model, move it, delete it, then change the path (parallel B) | Signal-chain editing |
| 6 | `snapshots` | Select snapshots 1, 2 and 3, change a parameter in each, rename a snapshot, and copy one snapshot to another | Snapshots |
| 7 | `preset-manage` | Rename the scratch preset, save it, copy and paste it to another slot, clear a slot, swap two presets, and drag to reorder | Preset management |
| 8 | `import-export` | Export a preset to .hlx, import a .hlx into the scratch slot, export a setlist | **The full preset read and write. This is the most important session** |
| 9 | `assign` | Assign a footswitch, a Controller Assign (an expression pedal or CC to a parameter), and the Command Center MIDI | Assignments |
| 10 | `global` | Change a few Global Settings (ins and outs, EQ, preferences), then change them back | Global settings |
| 11 | `irs` | Import an IR, select it in an IR block, then delete it | IR management |
| 12 | `tuner-tempo` | Tuner on and off, then tap tempo and set the BPM | Misc |
| 13 | `backup` | Run a full backup, after session 8 is decoded | Full device dump format |

Don't capture firmware updates. Never send captured firmware or preset bytes back to the device until the bridge code has been tested against a backup.

## After each session

```powershell
.\.venv\Scripts\python.exe tools\decode.py captures\<folder>
```

Then ask Claude to analyse `captures\<folder>\decoded.txt` together with the `.hlx` exports. Findings go in `docs/protocol-notes.md` (and upstream to OpenHX's `docs/protocol/`).

## Full-speed question (ESP32-S3)

The capture's `device.txt` shows the max packet sizes at the speed the PC used (high speed). To learn whether the Stomp still works at full speed, as on the ESP32-S3, plug it into the PC through a **USB 1.1 hub**, or an old full-speed-only hub, run session 1 again, and check that HX Edit still connects. `device.txt` will then show the full-speed endpoint sizes.

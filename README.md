# hx-bridge

A USB-host bridge for the Line 6 HX Stomp XL. A Seeed XIAO ESP32-S3 plugs into the Stomp's USB port and serves a phone web page that follows the Stomp live: presets, snapshots, the signal chain with block on/off, and parameter knobs. An MCP endpoint lets Claude and other AI agents read and edit presets.

There is also an [Android app](android/README.md) around the same page, and a [Windows version](windows/README.md): `hx-bridge.exe` runs the same bridge with the Stomp plugged into the PC, and its window adds it to Claude Code with one button.

It talks HX Edit's own USB protocol, mapped from captures on top of what [OpenHX](https://github.com/allansomensi/openhx) documents. It works at the ESP32-S3's full speed (12 Mbit/s).

## Layout

| Path | What |
|---|---|
| `firmware/bridge` | The bridge firmware (PlatformIO). Start with its [README](firmware/bridge/README.md). |
| `windows` | The same bridge for Windows (CMake, MSVC): the Stomp on the PC's USB through Line 6's WinUSB driver. See its [README](windows/README.md). |
| `firmware/fs-test` | The full-speed test firmware that proved the protocol works over the XIAO |
| `docs/protocol-notes.md` | The protocol: framing, channels, every opcode and notification seen so far |
| `docs/roadmap.md` | Where this is going (setup/flash site, MCP) |
| `tools/` | Capture and decode tooling (below); `make_catalog.py` builds the bridge's model catalog from the local HX Edit install, `map_models.py` checks it against the Stomp, `mcp_smoke.py` tests the MCP endpoint, `backup_presets.py` backs up and restores every stored preset, `irs.py` lists, imports (.wav) and deletes IRs |
| `data/model-ids.json` | Numeric model id → model, worked out from preset exports |

Not in the repo: `captures/` (raw USB captures, several GB), `ref/` (a local OpenHX copy), `backups/` (preset backups), and `data/catalog.json.gz` / `data/models.tsv`. That last file holds names and ranges from HX Edit's model files, which belong to Line 6: `tools/make_catalog.py` builds it from the local HX Edit install and uploads it to the device.

## Quick start

```powershell
cd firmware\bridge
pio run
curl.exe -F firmware=@.pio/build/xiao/firmware.bin http://hx-bridge.local/update
cd ..\..
.\.venv\Scripts\python.exe tools\make_catalog.py --check --upload hx-bridge.local
```

The first flash goes over USB: hold BOOT while plugging the XIAO into the PC, then `pio run -t upload`. Wiring and power are in [firmware/fs-test/README.md](firmware/fs-test/README.md).

Network: with no home Wi-Fi saved, or after 20 s without it, the bridge opens its own access point "HX-Bridge" (password `hxbridge`, page at http://192.168.4.1/); it closes again once home Wi-Fi has been up for a minute and nobody is connected to it. Settings → Home Wi-Fi and Settings → Name and access point change the home network, the bridge's name (`<name>.local`) and the access point's name and password. Each form saves only its own fields and refuses invalid values without saving anything. `/update` answers OK only after the whole firmware file was written and accepted.

## Capture setup (Windows)

Done once already: Wireshark 4.6 + USBPcap 1.5.4 (winget), USBPcapCMD added to Wireshark's extcap, and the venv. **Reboot once after installing USBPcap** before capturing.

```powershell
.\tools\setup-capture.ps1                        # re-run only if the setup breaks
.\tools\capture.ps1 -Session blocks              # guided: shows each step, Enter = done, s = skip, n = note
.\tools\capture.ps1 -Name something              # free-form: type your own labels, q to stop
.\.venv\Scripts\python.exe tools\decode.py captures\<folder>
.\.venv\Scripts\python.exe tools\selftest.py     # decoder self-test
```

`capture.ps1` records all USB root hubs (USBPcap, elevated) and writes `markers.jsonl` with your labels. `decode.py` reads the `.pcap` files directly, finds the Stomp by VID `0x0E41`, and writes:

- `decoded.txt`: HX packets grouped by label, with the header (seq, cmd), MessagePack payloads and hex
- `packets.jsonl`: the same data as JSON, for scripted analysis
- `device.txt`: interfaces and endpoints, including max packet sizes

The captures can also be opened in Wireshark, with the display filter `usb.device_address == N`. Guided sessions live in `docs/sessions/*.txt`, one `label | instruction` per line.

## License

MIT, see [LICENSE](LICENSE). This is an independent project, not made or endorsed by Line 6 or Yamaha Guitar Group; HX Stomp, Helix and HX Edit are their trademarks. The model catalog and models list are built from your own HX Edit install by `tools/make_catalog.py` and are not part of this repository.

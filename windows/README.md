# HX Bridge for Windows

`hx-bridge.exe` is the bridge for a Stomp that is plugged into the PC instead of the XIAO. It runs the same code as the firmware (`firmware/bridge/src`), so it has the same page, the same MCP endpoint (`POST /mcp`, the same tools) and the same safety rules: stored writes name the preset they expect, and every preset, IR and global setting change goes into the undo log first.

## Install

1. Install HX Edit (it brings Line 6's USB drivers). The bridge uses the driver that is already bound to the Stomp XL's editor interface (`USB\VID_0E41&PID_4253&MI_00`, Line 6's `l6winusb.inf`), so nothing is replaced: no Zadig, audio and HX Edit keep working.
2. Download `hx-bridge-<version>.exe` from the [releases](https://github.com/adman234/hx-bridge/releases) (tags `win-v*`) and put it anywhere. It is one portable file.
3. Plug the Stomp into the PC and start the exe. A tray icon appears; double-click it to open the page (http://127.0.0.1:8099/).

Model and parameter names come from the local HX Edit install, as for the XIAO:

```powershell
.venv\Scripts\python.exe tools\make_catalog.py --check --upload 127.0.0.1:8099
```

## HX Edit and the bridge

Windows lets one program at a time use the Stomp's editor interface. So:

- While HX Edit has the Stomp, the page shows "HX Edit has the Stomp" and the bridge tries again every second.
- **Release** (in the page's banner, Settings > This PC, or the tray menu) closes the bridge's sessions the way HX Edit does when it quits, then lets go. The bridge leaves the Stomp alone until you press **Take it back**.
- **Hand the Stomp to HX Edit when it starts** (on by default) does that by itself: when HX Edit starts, the bridge releases the Stomp, and when HX Edit quits, it takes it back.

## Tray menu

Open HX Bridge, the current state, Release / Take back, Copy MCP address, Copy Claude Code command, LAN access, Copy LAN link, Start with Windows, Open data folder, Show log, Quit. Quit closes the Stomp's sessions first (and so does logging off or shutting down).

## Claude (MCP)

```powershell
claude mcp add --transport http --scope user hx-bridge http://127.0.0.1:8099/mcp
```

The tray's "Copy Claude Code command" copies exactly that. The MCP switch in the page's settings turns `/mcp` off and on, as on the XIAO.

## LAN access

By default the bridge listens on 127.0.0.1 only: nothing outside this PC can reach it. Turn on **LAN access** (Settings > This PC, or the tray) to use it from a phone or another computer:

- Other devices need the **LAN link** (`http://<PC address>:8099/?t=<token>`), shown in Settings > This PC and copied by the tray. Opening it once stores the token in a cookie.
- MCP clients on other computers send the token as a header: `claude mcp add --transport http --scope user hx-bridge http://<PC address>:8099/mcp --header "Authorization: Bearer <token>"`. The page shows that command when it is opened from another computer.
- **Make a new link** replaces the token; devices that had the old one need the new link.
- Windows asks once whether HX Bridge may accept connections: allow it on private networks.
- Requests from other web sites are refused whether LAN access is on or off: the bridge only answers to its IP addresses, `localhost` and the computer's own name, and refuses requests whose `Origin` is another site (so a web page can't use your bridge through your browser).

## Data

Everything lives in `%APPDATA%\hx-bridge`:

| File | What |
|---|---|
| `settings.ini` | Port, LAN access, token, MCP on/off, auto release |
| `undo\` | The undo log (the newest 500 entries; the XIAO keeps 40) |
| `models.tsv`, `catalog.json.gz` | The model catalog from `make_catalog.py` |
| `hx-bridge.log` | The log (also at `/log`); starts over above 2 MB |

`tools/backup_presets.py --host 127.0.0.1:8099` saves every preset to `backups/`, as with the XIAO.

## Options

```
hx-bridge.exe [--port N] [--data DIR] [--open] [--console]
```

`--port` overrides the port (default 8099, also `win.port` in settings.ini), `--data` uses another data folder (one bridge runs per data folder; starting a second one just opens the page), `--open` opens the page at start, `--console` shows the log in a console window.

## Build

Visual Studio 2022 (or its Build Tools) with the C++ workload, and CMake 3.24 or newer:

```powershell
cmake -S windows -B build/windows
cmake --build build/windows --config Release
```

The result is `build\windows\Release\hx-bridge.exe` (static C runtime). CMake fetches civetweb 1.16 (MIT), ArduinoJson 7.4.2 (MIT) and mpack 1.1.1 (MIT) at pinned, hash-checked versions. CI builds it, and the ESP32 firmware, whenever either changes; a `win-v1.2.3` tag publishes the exe as a release.

## How it is put together

| Path | What |
|---|---|
| `../firmware/bridge/src` | The shared bridge: protocol, state, stored presets and undo log, MCP, page, web routes |
| `compat/` | Windows stand-ins for what that code uses: Arduino `String`, `millis`, FreeRTOS queues and mutexes, LittleFS and Preferences (files in the data folder), and the ESPAsyncWebServer API |
| `src/usb_winusb.cpp` | `usbhost.h` over WinUSB: finds the Stomp by Line 6's interface GUID, four IN transfers pending, release/take back |
| `src/webserver.cpp` | The ESPAsyncWebServer API on civetweb, and the WebSocket |
| `src/platform_win.cpp` | `platform.h` for Windows: status fields, `/api/usb` and `/api/pc`, access checks, settings |
| `src/main_win.cpp` | Startup, the tray icon and menu |
| `embed_page.cmake` | Turns `index_html.h` into a byte array at build time (MSVC refuses string literals that long) |

The PC talks to the Stomp at high speed (512-byte packets) instead of the XIAO's full speed (64), and long messages then go out the way HX Edit sends them: up to 496 data bytes per packet, never more than 512 bytes beyond what the Stomp has confirmed (`docs/protocol-notes.md`, "Long messages at high speed").

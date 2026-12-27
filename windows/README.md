# HX Bridge for Windows

Lets Claude read and change an HX Stomp XL that is plugged into this PC. `hx-bridge.exe` is one file with a small window and a tray icon; it runs the same code as the firmware (`firmware/bridge/src`), so it also has the same page, the same MCP tools and the same safety rules: stored writes name the preset they expect, and every preset, IR and global setting change goes into the undo log first.

## Set up

1. Install [HX Edit](https://line6.com/software/). It brings the USB driver and the model names; nothing is replaced (no Zadig), so audio and HX Edit keep working.
2. Download `hx-bridge-<version>.exe` from the [releases](https://github.com/adman234/hx-bridge/releases) (tags `win-v*`), plug the Stomp in and open the exe. It isn't code-signed, so Windows SmartScreen may warn: More info, Run anyway.
3. Press **Add to Claude**, start a new Claude Code session and ask about your Stomp.

The window shows what is missing: the Stomp, HX Edit, or the entry in Claude Code.

**Add to Claude** copies the exe to `%LOCALAPPDATA%\Programs\HX Bridge` (so the download can go) and runs `claude mcp add` for your user. The entry is called `hx-bridge`, or `hx-bridge-pc` if that name is taken, for example by a XIAO. **To update**, open the newer exe and press **Update**. **To uninstall**, press **Remove**, untick **Start on PC startup**, quit from the tray icon and delete that folder and `%APPDATA%\hx-bridge`.

## When it runs

Claude starts `hx-bridge.exe --stdio` for each session. That process passes messages to one bridge in the background, which holds the Stomp, so several sessions can share it. A bridge that Claude started quits about 20 seconds after the last session and page are closed. One that you opened stays in the tray.

The tray icon's colour shows the Stomp: green connected, amber busy or connecting, red not found. Click it for the window, right-click it to open the page, release the Stomp or quit.

| Option | Default | What it does |
|---|---|---|
| Minimize to tray | on | Minimizing or closing the window keeps HX Bridge in the tray. Off: closing the window quits, once no Claude session uses it. |
| Check for updates | on | Asks GitHub once a day whether there is a newer release and tells you. It sends nothing about you or the Stomp, and never downloads or installs by itself. **Check now** works either way. |
| Start on PC startup | off | Starts in the tray when you sign in: for the page or a phone without Claude. |

## HX Edit and the bridge

Windows lets one program at a time use the Stomp's editor interface. So:

- While HX Edit has the Stomp, the page shows "HX Edit has the Stomp" and the bridge tries again every second.
- **Release** (in the page's banner or Settings > This PC) closes the bridge's sessions the way HX Edit does when it quits, then lets go. The bridge leaves the Stomp alone until you press **Take it back**.
- **Hand the Stomp to HX Edit when it starts** (on by default) does that by itself: when HX Edit starts, the bridge releases the Stomp, and when HX Edit quits, it takes it back.

## Claude over HTTP

The bridge also serves MCP at `http://127.0.0.1:8099/mcp` for clients that can't start a program. Nothing starts the bridge for those, so tick **Start on PC startup**:

```powershell
claude mcp add --transport http --scope user hx-bridge http://127.0.0.1:8099/mcp
```

The MCP switch in the page's settings turns MCP off and on for all clients, as on the XIAO.

## LAN access

By default the bridge listens on 127.0.0.1 only: nothing outside this PC can reach it. Turn on **LAN access** (the page's Settings > This PC) to use it from a phone or another computer (with **Start on PC startup** ticked, it is always there):

- Other devices need the **LAN link** (`http://<PC address>:8099/?t=<token>`), shown in Settings > This PC. Opening it once stores the token in a cookie.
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
| `models.tsv`, `catalog.json.gz` | Model and setting names, read from HX Edit again whenever it is updated |
| `hx-bridge.log` | The log (also at `/log`); starts over above 2 MB |

`tools/backup_presets.py --host 127.0.0.1:8099` saves every preset to `backups/`, as with the XIAO.

## Options

```
hx-bridge.exe [--tray | --stdio | --background | --add-to-claude | --remove-from-claude] [--port N] [--data DIR] [--console]
```

`--port` overrides the port (default 8099, also `win.port` in settings.ini), `--data` uses another data folder (one bridge runs per data folder; starting a second one shows the window of the first), `--tray` starts without the window, `--background` does too and quits when nothing uses it, `--add-to-claude` and `--remove-from-claude` do what the button does, `--console` shows the log in a console window.

## Build

Visual Studio 2022 (or its Build Tools) with the C++ workload, and CMake 3.24 or newer:

```powershell
cmake -S windows -B build/windows
cmake --build build/windows --config Release
```

The result is `build\windows\Release\hx-bridge.exe` (static C runtime). CMake fetches civetweb 1.16 (MIT), ArduinoJson 7.4.2 (MIT) and mpack 1.1.1 (MIT) at pinned, hash-checked versions. CI builds it, and the ESP32 firmware, whenever either changes; a `win-v1.2.3` tag publishes the exe as a release, with `RELEASE-NOTES.md` as its text. `tests/stdio_smoke.py` tests `--stdio` without a Stomp.

## How it is put together

| Path | What |
|---|---|
| `../firmware/bridge/src` | The shared bridge: protocol, state, stored presets and undo log, MCP, page, web routes |
| `compat/` | Windows stand-ins for what that code uses: Arduino `String`, `millis`, FreeRTOS queues and mutexes, LittleFS and Preferences (files in the data folder), and the ESPAsyncWebServer API |
| `src/usb_winusb.cpp` | `usbhost.h` over WinUSB: finds the Stomp by Line 6's interface GUID, four IN transfers pending, release/take back |
| `src/webserver.cpp` | The ESPAsyncWebServer API on civetweb, and the WebSocket |
| `src/platform_win.cpp` | `platform.h` for Windows: status fields, `/api/usb` and `/api/pc`, access checks, settings |
| `src/main_win.cpp` | Startup, the window, the tray icon, quitting when idle |
| `src/update.cpp` | The update check |
| `src/stdio.cpp` | `--stdio`: the MCP server Claude starts |
| `src/instance.cpp` | Finding and starting the one bridge that everything shares |
| `src/claude_setup.cpp` | Add to Claude, and the installed copy of the exe |
| `src/hxedit_import.cpp` | Names from HX Edit: the same output as `tools/make_catalog.py` |
| `embed_page.cmake` | Turns `index_html.h` into a byte array at build time (MSVC refuses string literals that long) |

The PC talks to the Stomp at high speed (512-byte packets) instead of the XIAO's full speed (64), and long messages then go out the way HX Edit sends them: up to 496 data bytes per packet, never more than 512 bytes beyond what the Stomp has confirmed (`docs/protocol-notes.md`, "Long messages at high speed").

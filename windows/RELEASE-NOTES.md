Lets Claude read and change an HX Stomp XL plugged into your Windows PC.

1. Install [HX Edit](https://line6.com/software/) if you don't have it: the USB driver and the model names come from it.
2. Plug the Stomp in, download the exe below and open it. It isn't code-signed, so Windows may warn: More info, Run anyway.
3. Press **Add to Claude**, start a new Claude Code session and ask, for example, "What preset is loaded on my Stomp?"

- It lives in the system tray, and Claude starts it when it isn't running.
- Options: minimize to tray, check for updates, start on PC startup.
- Changes stay in the edit buffer until you ask to save, and every overwritten preset goes into an undo log.
- HX Edit and the bridge take turns with the Stomp by themselves.
- Only this PC can reach it unless you turn on LAN access.

It works with the HX Stomp XL and Claude Code on 64-bit Windows (tested on Windows 11). This is an independent project, not made or endorsed by Line 6 or Yamaha Guitar Group.

[Setup, options and uninstalling](https://github.com/adman234/hx-bridge/blob/main/windows/README.md)

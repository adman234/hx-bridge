# HX Bridge for Android

The bridge's web page as an app. The page itself still comes from the bridge, so the app always matches the firmware and rarely needs an update. Around it the app adds:

- a saved bridge address, and a connect screen that lists bridges found on the Wi-Fi (mDNS) and keeps trying while the bridge is off
- one live connection at a time, closed in the background and reopened at once on return
- Wi-Fi without internet (the bridge's own access point, or an outage at home), where Android would otherwise use mobile data
- Back closes sheets and panels; alerts, confirmations and name prompts are normal app dialogs
- settings: keep the screen on, full screen, stay upright

`app/src/main/assets/page.js` is the only part that touches the page. It relies on `ws`, `connect()`, Escape, `.sheet`, `#panel` and `#setSheet`; keep those when changing `index_html.h`.

## Build and test

`tools/vm-build.sh` runs the unit tests, lint and both builds in the Linux test VM (usage in the file). `tools/fake_bridge.py` stands in for the bridge with made-up presets: run it on the PC and enter the PC's IP and port in the app.

## Release

1. Update `RELEASE-NOTES.md` and commit.
2. Tag it `app-v<version>` (for example `app-v0.1.1`) and push the tag.

GitHub Actions then builds, signs and publishes the APK. The signing key comes from the repo secrets `HXBRIDGE_KEYSTORE_B64` and `HXBRIDGE_KEYSTORE_PASSWORD`; an update only installs over an app signed with the same key.

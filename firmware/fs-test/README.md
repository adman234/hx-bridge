# Full-speed test firmware (XIAO ESP32-S3)

This answers one question before the real firmware is written: does the HX Stomp XL still offer and answer its vendor interface when the host is **full speed** (12 Mbit/s), which is all the ESP32-S3 can do?

The firmware:
- Logs the Stomp's descriptors as seen at full speed.
- Runs OpenHX's handshake on interface 0 and reads the preset list.
- Lets you select a preset from a web page.

## Flash it (XIAO plugged into the PC)

```powershell
cd firmware\fs-test
pio run -t upload
```

After flashing, the XIAO's USB-C port switches to host mode, so its COM port disappears. That's expected. To flash again later, hold **BOOT** while plugging it into the PC.

## Wire it to the Stomp

The Stomp has its own power supply, but it only connects when it sees 5 V on the USB cable, and the XIAO is the one that has to supply it. On the XIAO the **5V pin is wired straight to the USB-C VBUS**, so power the XIAO through that pin. Either of these works:

- **No soldering:** a USB-C OTG adapter with a charging input (an "OTG + charge" splitter). Plug its USB-C plug into the XIAO, a 5 V charger into its charge port, and the Stomp cable into its USB-A port.
- **Pins:** feed 5 V from any USB charger into the XIAO's **5V** and **GND** pins, through a Schottky diode (anode on the supply, band toward the 5V pin), as Seeed recommends. Then connect a USB-C to USB-B cable (or whatever fits the Stomp's port) from the XIAO to the Stomp.

## Read the result

1. Join Wi-Fi **HX-Bridge-Test** (password `hxbridge`) on a phone or the PC.
2. Open http://192.168.4.1/.

The log shows:
- `speed: FULL`, then every interface and endpoint. The vendor bulk endpoints should show `max packet 64` at full speed.
- The handshake replies and the preset list (`preset 0: BASS: Woody Blue`, …).
- **Select preset** with 13 switches the Stomp to CLAUDE TEST. Select 0 to go back.

If the log says the vendor interface isn't offered, or the handshake never gets a reply, the S3 can't do it and the bridge needs an ESP32-P4 (high-speed host).

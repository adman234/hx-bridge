#pragma once
#include <Arduino.h>

// USB host side: finds the Stomp, claims its vendor interface (if0, bulk 0x01/0x81, 64 B at
// full speed) and moves whole transfers in and out. One IN transfer is always pending; each
// completed one (one device packet, ended by a short packet) lands in a queue.
//
// Two implementations: usbhost.cpp (the ESP32 as USB host, full speed) and
// windows/src/usb_winusb.cpp (the PC, high speed, through the Line 6 WinUSB driver).

namespace usbh {

static const size_t XFER_SIZE = 512;

struct Pkt {
  uint16_t len;
  uint8_t data[XFER_SIZE];
};

// RESET: detached by recover(), with the Stomp still plugged in and still holding our sessions.
enum Event { NONE, ATTACHED, DETACHED, RESET };

void begin();
// Called from the protocol task only: handles plug/unplug, returns what changed.
Event service();
bool ready();
bool send(const uint8_t *d, size_t n);       // blocking, up to 2 s
bool recv(Pkt &p, uint32_t ms);              // next IN packet
void stats(uint32_t &inPackets, uint32_t &dropped);
// The bulk endpoints' max packet size: 64 at full speed (ESP32), 512 at high speed (PC).
uint16_t maxPacket();
// The Stomp stopped taking or sending anything: let go of the interface and claim it again, which
// resets both endpoints. service() reports RESET, then ATTACHED. send() does this by itself when
// a transfer times out. It brings a frozen Stomp back without a power cycle.
void recover(const char *why);
// Windows: the page or tray asked to hand the Stomp to HX Edit (WinUSB allows one owner). The
// bridge task closes the channels, then calls release(); service() reports DETACHED and the
// Stomp is left alone until it is taken back. Always false on the ESP32.
bool releaseRequested();
void release();

}  // namespace usbh

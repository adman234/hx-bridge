#pragma once
#include <Arduino.h>

// USB host side: finds the Stomp, claims its vendor interface (if0, bulk 0x01/0x81, 64 B at
// full speed) and moves whole transfers in and out. One IN transfer is always pending; each
// completed one (one device packet, ended by a short packet) lands in a queue.

namespace usbh {

static const size_t XFER_SIZE = 512;

struct Pkt {
  uint16_t len;
  uint8_t data[XFER_SIZE];
};

enum Event { NONE, ATTACHED, DETACHED };

void begin();
// Called from the protocol task only: handles plug/unplug, returns what changed.
Event service();
bool ready();
bool send(const uint8_t *d, size_t n);       // blocking, up to 2 s
bool recv(Pkt &p, uint32_t ms);              // next IN packet
void stats(uint32_t &inPackets, uint32_t &dropped);

}  // namespace usbh

#pragma once
// HX Stomp vendor protocol (docs/protocol-notes.md, "Full speed" section).
//
// Three logical channels share the vendor bulk pipe, told apart by the 16-byte header's
// src/dst addresses:
//   cfg     1001 <-> 03EF, resource 2: storage (setlists, preset list, IRs)
//   editor  1080 <-> 03ED, resource 6: live editor (current preset, blob, params, snapshots)
//   notify  1002 <-> 03F0, resource 4: device notifications {105: event, 106: {..., 106: payload}}
//
// Framing per channel: each side numbers its packets (seq 0 for the handshake, then 2, 3, ...).
// Every host packet's arg is 0x1000 + payload bytes received from the device on that channel.
// cmd 02 open, 04 data, 08 ack, 0C data+ack, 10 keepalive. Data bodies start with an 8-byte
// inner header (01 00 <res> 00 <len u32>, 00 00 ... for replies); long messages continue in
// further packets (payload from byte 16) and every device data packet is acked with a cmd 08
// (a few ms later, and several packets with one ack if they come together, as HX Edit does).
//
// Everything here runs on the protocol task only.
#include <Arduino.h>
#include <functional>

#include "mp.h"

namespace hx {

struct Channel {
  const char *name;
  uint16_t host, dev;
  uint8_t res;
  size_t cap;
  uint8_t *msg = nullptr;
  bool up = false;
  uint8_t seq = 0;
  uint32_t rx = 0;
  size_t need = 0, have = 0;
  bool gotHandshake = false, gotClose = false;
  uint32_t acksIn = 0;
  uint32_t devGot = 0x200;  // the device's count, in the arg of every packet it sends: 0x200 + data bytes it got since open
  uint32_t txCount = 0, lastAckArg = 0;  // data bytes sent; the arg of the last ack  // packets with the ack bit (0x08) set: 0x08, 0x0C, 0x18
  bool staleTried = false;  // the 256-seq stale close runs once per connection
  uint32_t openFails = 0;
  uint32_t msgCount = 0, lastRx = 0, lastTx = 0;
  uint32_t ackBytes = 0, ackSince = 0;  // data received and not acked yet, and since when
  uint32_t keepalivesIn = 0, emptyAcks = 0;
  int fails = 0;
  bool mute = false;  // debug: stop sending keepalives (the Stomp then drops the channel)
  uint32_t openedAt = 0, retryAt = 0;
  Channel(const char *n, uint16_t h, uint16_t d, uint8_t r, size_t c) : name(n), host(h), dev(d), res(r), cap(c) {}
};

extern Channel cfg, editor, notify;

using ArgsFn = std::function<void(mpack_writer_t *)>;
using NotifyFn = void (*)(int event, mpack_node_t payload, mpack_node_t whole);

void begin(NotifyFn onNotify);
// Opens (or reopens) a channel: handshake, then the resource open. Returns true when up.
bool open(Channel &c);
// keepSessions: the Stomp still has our sessions (after usbh::RESET); open() then closes them first.
void markAllDown(bool keepSessions = false);
// Closes a channel (or all) the way HX Edit does on exit. Do this before any planned restart:
// the Stomp keeps sessions that were never closed, and then may ignore the next handshake.
void close(Channel &c);
void closeAll();
// Debug: send raw bytes as one OUT transfer, then log every packet that arrives for ms.
void sendRaw(const uint8_t *d, size_t n, uint32_t ms);
// Handles incoming packets for up to ms (acks, reassembly, notifications, replies).
void pump(uint32_t ms);
// Sends a keepalive on every open channel that has sent nothing for a second.
void keepalives();
// Sends {102: tx, 100: op, 101: args} and waits for the reply with the same tx.
// Returns the reply's status (103; 0 = done, 1 = async) or a negative error:
// -1 timeout, -2 channel down, -3 request too big. The reply bytes stay valid until the next
// request; read them with replyTree().
// How long requests are split and paced (adjustable at run time through /api/tune while the
// full-speed rules are being worked out). piece = body bytes per packet (packet = piece + 16).
struct Tune {
  uint16_t piece = 44, window = 512, ackWait = 1000, gapMs = 0, maxReq = 12000;
  uint16_t fullData = 0;  // data bytes that fill a max-size USB packet (high speed); 0 = none
  bool credit = false;    // high speed: keep at most one window unacked, from the Stomp's byte count
  bool align = true, ackEach = false, verbose = false;
};
extern Tune tune;
int request(Channel &c, uint8_t op, const ArgsFn &args = nullptr, uint32_t timeoutMs = 3000);
const uint8_t *replyData();
size_t replyLen();
uint16_t lastTx();  // the tx of the last request sent (async completions carry it)

}  // namespace hx

#include "hxproto.h"

#include "log.h"
#include "usbhost.h"

namespace hx {

Channel cfg{"cfg", 0x1001, 0x03EF, 2, 16384};  // stored preset blobs come back here
Channel editor{"editor", 0x1080, 0x03ED, 6, 16384};
Channel notify{"notify", 0x1002, 0x03F0, 4, 4096};
static Channel *const ALL[] = {&cfg, &editor, &notify};

static NotifyFn notifyFn = nullptr;
static uint8_t replyBuf[16384];
static size_t replyN = 0;
static Channel *pendingCh = nullptr;
static uint16_t pendingTx = 0;
static bool replyDone = false;
static Channel *openingCh = nullptr;
static bool openDone = false;
static uint16_t nextTx = 2000;

const uint8_t *replyData() { return replyBuf; }
static uint16_t lastTxSent = 0;
uint16_t lastTx() { return lastTxSent; }
size_t replyLen() { return replyN; }

}  // namespace hx

void mpToText(mpack_node_t n, String &out, size_t maxLen) {
  if (out.length() > maxLen) return;
  switch (mpType(n)) {
    case mpack_type_nil: out += "nil"; break;
    case mpack_type_missing: out += "?"; break;
    case mpack_type_bool: out += mpack_node_bool(n) ? "true" : "false"; break;
    case mpack_type_uint:
    case mpack_type_int: out += String(mpInt(n)); break;
    case mpack_type_float:
    case mpack_type_double: out += String(mpFloat(n), 3); break;
    case mpack_type_str: {
      char s[48];
      mpStr(n, s, sizeof s);
      out += '"';
      out += s;
      out += '"';
      break;
    }
    case mpack_type_bin: out += "<bin " + String((unsigned)mpack_node_data_len(n)) + ">"; break;
    case mpack_type_array: {
      size_t cnt = mpack_node_array_length(n);
      out += '[';
      for (size_t i = 0; i < cnt; i++) {
        if (i) out += ", ";
        if (i >= 12 || out.length() > maxLen) {
          out += "...";
          break;
        }
        mpToText(mpack_node_array_at(n, i), out, maxLen);
      }
      out += ']';
      break;
    }
    case mpack_type_map: {
      size_t cnt = mpack_node_map_count(n);
      out += '{';
      for (size_t i = 0; i < cnt; i++) {
        if (i) out += ", ";
        if (out.length() > maxLen) {
          out += "...";
          break;
        }
        mpToText(mpack_node_map_key_at(n, i), out, maxLen);
        out += ": ";
        mpToText(mpack_node_map_value_at(n, i), out, maxLen);
      }
      out += '}';
      break;
    }
    default: out += "<?>";
  }
}

namespace hx {

void begin(NotifyFn onNotify) {
  notifyFn = onNotify;
  for (Channel *c : ALL) c->msg = (uint8_t *)malloc(c->cap);
}

static void send(Channel &c, uint8_t cmd, const uint8_t *body, size_t n, bool handshake = false) {
  uint8_t pkt[usbh::XFER_SIZE] = {};
  size_t total = 16 + n;
  if (total > sizeof pkt) return;
  uint16_t L = total - 8;
  pkt[0] = L;
  pkt[1] = L >> 8;
  pkt[3] = handshake ? 0x28 : 0x18;
  pkt[4] = c.host;
  pkt[5] = c.host >> 8;
  pkt[6] = c.dev;
  pkt[7] = c.dev >> 8;
  pkt[9] = handshake ? 0 : c.seq;
  pkt[11] = cmd;
  uint32_t arg = handshake ? 0x21000100 : 0x1000 + c.rx;
  memcpy(pkt + 12, &arg, 4);
  if (n) memcpy(pkt + 16, body, n);
  if (!usbh::send(pkt, (total + 3) & ~3u)) c.fails++;
  else if (cmd & 0x04) c.txCount += n;
  c.lastTx = millis();
  if (cmd & 0x08) c.ackBytes = 0;
  if (!handshake) c.seq++;
}

// Acks go out the way HX Edit sends them (measured in the captures: about 8 ms after the packet,
// one ack for all that arrived meanwhile), not at once: an ack within microseconds of every packet
// was the main difference from HX Edit when the Stomp's USB side froze (2026-12-24). The host's arg
// allows the Stomp 4096 bytes ahead, so half of that at the latest.
static const uint32_t ACK_MS = 6, ACK_BYTES = 2048;

static void flushAcks() {
  for (Channel *c : ALL)
    if (c->ackBytes && (c->ackBytes >= ACK_BYTES || millis() - c->ackSince >= ACK_MS)) send(*c, 0x08, nullptr, 0);
}

static void onMessage(Channel &c) {
  c.msgCount++;
  if (openingCh == &c && !openDone) {  // the open reply is a 1-byte message: the resource id
    openDone = true;
    return;
  }
  MpTree t(c.msg, c.have);
  if (!t.ok) {
    loghex((String(c.name) + " <- undecodable").c_str(), c.msg, c.have, 24);
    return;
  }
  if (mpHas(t.root, 105)) {
    int ev = mpInt(mpGet(t.root, 105), -1);
    mpack_node_t d = mpGet(t.root, 106);
    mpack_node_t payload = mpHas(d, 106) ? mpGet(d, 106) : d;
    if (notifyFn) notifyFn(ev, payload, t.root);
    return;
  }
  if (tune.verbose && mpHas(t.root, 102) && mpHas(t.root, 103)) {
    String s;
    mpToText(t.root, s, 120);
    logf("%s <- reply %s (pending tx %u, done %d)", c.name, s.c_str(), (unsigned)pendingTx, replyDone);
  }
  if (pendingCh == &c && !replyDone && mpHas(t.root, 102) && mpInt(mpGet(t.root, 102)) == pendingTx) {
    memcpy(replyBuf, c.msg, c.have);
    replyN = c.have;
    replyDone = true;
    return;
  }
  String s;
  mpToText(t.root, s, 200);
  logf("%s <- unexpected: %s", c.name, s.c_str());
}

static void onPacket(const usbh::Pkt &p) {
  if (p.len < 16) return;
  uint16_t from = p.data[4] | p.data[5] << 8;
  Channel *cp = nullptr;
  for (Channel *c : ALL)
    if (c->dev == from) cp = c;
  if (!cp) {
    loghex("packet from unknown address", p.data, p.len, 20);
    return;
  }
  Channel &c = *cp;
  c.lastRx = millis();
  uint8_t cmd = p.data[11];
  uint16_t L = p.data[0] | p.data[1] << 8;
  if (cmd == 0x02) {  // magic 0028: handshake reply; 0018: close acknowledged
    if (p.data[3] == 0x28) {
      c.gotHandshake = true;  // a new session: whatever came before it belongs to the old one
      c.rx = c.ackBytes = 0;
      c.need = c.have = 0;
      c.devGot = 0x200;
    } else c.gotClose = true;
    return;
  }
  {  // The device's count of bytes it got. It never goes backwards, and never past what was sent: a
     // packet left over from an earlier session on this address carries that session's count.
    uint32_t got;
    memcpy(&got, p.data + 12, 4);
    if (got - c.devGot < 0x80000000u && got - 0x200 <= c.txCount) c.devGot = got;
  }
  if (cmd & 0x08) {
    c.acksIn++;
    memcpy(&c.lastAckArg, p.data + 12, 4);
  }
  if (L <= 8) {
    if (cmd & 0x10) c.keepalivesIn++;
    if (cmd == 0x08) c.emptyAcks++;
    else if (cmd != 0x10 && cmd != 0x18) loghex((String(c.name) + ": header-only cmd").c_str(), p.data, p.len, 16);
    return;
  }
  if (cmd != 0x04 && cmd != 0x0C) {
    loghex((String(c.name) + ": unexpected cmd").c_str(), p.data, p.len, 24);
    return;
  }
  size_t end = min<size_t>(L + 8, p.len);
  c.rx += L - 8;
  if (!c.ackBytes) c.ackSince = millis();
  c.ackBytes += L - 8;
  if (c.need == 0) {  // first packet of a message: inner header with the total length
    if (end < 24) return;
    c.need = p.data[20] | p.data[21] << 8 | p.data[22] << 16 | (uint32_t)p.data[23] << 24;
    c.have = 0;
    size_t take = min(end - 24, c.need);
    if (take <= c.cap) memcpy(c.msg, p.data + 24, take);
    c.have = take;
  } else {
    size_t take = min(end - 16, c.need - c.have);
    if (c.have + take <= c.cap) memcpy(c.msg + c.have, p.data + 16, take);
    c.have += take;
  }
  if (c.have >= c.need) {
    if (c.need <= c.cap) onMessage(c);
    else logf("%s <- %u B message, too big to keep", c.name, (unsigned)c.need);
    c.need = c.have = 0;
  }
}

void pump(uint32_t ms) {
  usbh::Pkt p;
  uint32_t start = millis();
  do {
    if (usbh::recv(p, 5)) {
      onPacket(p);
      while (usbh::recv(p, 0)) {
        onPacket(p);
        flushAcks();
      }
    }
    flushAcks();
  } while (millis() - start < ms);
}

void keepalives() {
  uint32_t now = millis();
  for (Channel *c : ALL)
    if (c->up && !c->mute && now - c->lastTx >= 1000) {
      if (now - c->lastTx > 1600 && c->lastTx > c->openedAt)
        logf("%s: keepalive %lu ms late (seq %u, rx %lu)", c->name, (unsigned long)(now - c->lastTx - 1000), c->seq, (unsigned long)c->rx);
      send(*c, 0x10, nullptr, 0);
    }
}

void markAllDown(bool keepSessions) {
  for (Channel *c : ALL) {
    c->up = false;
    c->need = c->have = 0;
    c->ackBytes = 0;
    if (!keepSessions) c->openedAt = 0;
    c->staleTried = false;
    c->openFails = 0;
  }
  pendingCh = openingCh = nullptr;
}

// Close as HX Edit does when it quits: cmd 02 with the normal magic, the next seq and the byte
// counter; the device echoes a cmd 02. Waits up to 250 ms for the echo.
static bool sendClose(Channel &c) {
  c.gotClose = false;
  send(c, 0x02, nullptr, 0);
  uint32_t t0 = millis();
  while (!c.gotClose && millis() - t0 < 250) pump(5);
  return c.gotClose;
}

void close(Channel &c) {
  if (!c.up) return;
  bool ok = sendClose(c);
  c.up = false;
  logf("%s channel closed%s", c.name, ok ? "" : " (no echo)");
}

void closeAll() {
  for (Channel *c : ALL) close(*c);
}

void sendRaw(const uint8_t *d, size_t n, uint32_t ms) {
  loghex("raw ->", d, n, 40);
  if (!usbh::send(d, n)) logf("raw: send failed");
  usbh::Pkt p;
  uint32_t t0 = millis();
  while (millis() - t0 < ms)
    if (usbh::recv(p, 10)) {
      loghex("raw <-", p.data, p.len, 40);
      onPacket(p);
    }
}

// A session left open by an earlier run of the bridge (it restarted without closing, e.g. a
// crash) makes the Stomp ignore new handshakes on that address. Its next seq is unknown, so try
// a close with every seq, from `first` on, until the Stomp echoes one. The other channels need
// their keepalives meanwhile, or the Stomp drops them and they have to be reopened too.
static bool closeStale(Channel &c, uint8_t first) {
  uint32_t t0 = millis();
  for (int s = 0; s < 256; s++) {
    keepalives();
    c.seq = (uint8_t)(first + s);
    c.gotClose = false;
    send(c, 0x02, nullptr, 0);
    uint32_t t1 = millis();
    while (!c.gotClose && millis() - t1 < 6) pump(1);
    if (c.gotClose) {
      logf("%s: closed a stale session (seq %u, %lu ms)", c.name, (unsigned)(uint8_t)(first + s), (unsigned long)(millis() - t0));
      return true;
    }
  }
  logf("%s: no handshake reply, and no stale session found to close", c.name);
  return false;
}

bool open(Channel &c) {
  // A session this boot already opened on this address: close it properly first.
  // If that gets no echo, the Stomp missed the last few packets: its next seq is a bit lower.
  uint8_t staleFrom = c.openedAt ? c.seq - 6 : 0;
  if (c.openedAt && usbh::ready()) sendClose(c);
  c.up = false;
  c.seq = 2;
  c.rx = 0;
  c.txCount = 0;
  c.devGot = 0x200;
  c.need = c.have = 0;
  c.ackBytes = 0;
  c.fails = 0;
  c.mute = false;
  static const uint8_t hs[4] = {0x00, 0x10, 0x00, 0x00};
  bool ok = false;
  for (int attempt = 0; attempt < 4 && !ok; attempt++) {
    c.gotHandshake = false;
    send(c, 0x02, hs, sizeof hs, true);
    uint32_t t0 = millis();
    while (!c.gotHandshake && millis() - t0 < 400) {
      pump(10);
      keepalives();
    }
    ok = c.gotHandshake;
    if (!ok && attempt == 0 && !c.staleTried) {
      c.staleTried = true;
      closeStale(c, staleFrom);
      c.seq = 2;
      c.rx = 0;
      c.txCount = 0;
      c.devGot = 0x200;
    }
  }
  if (!ok) {
    c.openFails++;
    if (c.openFails <= 3 || c.openFails % 20 == 0) logf("%s: no handshake reply (%u tries)", c.name, c.openFails);
    return false;
  }
  c.openFails = 0;
  uint8_t body[9] = {0x01, 0x00, c.res, 0x00, 0x01, 0x00, 0x00, 0x00, c.res};
  openingCh = &c;
  openDone = false;
  send(c, 0x04, body, sizeof body);
  uint32_t t0 = millis();
  while (!openDone && millis() - t0 < 1500) {
    pump(10);
    keepalives();
  }
  openingCh = nullptr;
  c.up = openDone;
  c.fails = 0;
  c.lastRx = c.openedAt = millis();
  logf("%s channel %04X<->%04X (resource %d): %s", c.name, c.host, c.dev, c.res, c.up ? "open" : "NO REPLY");
  return c.up;
}

// Requests longer than one packet go out in pieces. At full speed every host packet must fit in
// one short USB packet (under the 64-byte max packet size): a single 90-byte request stalls the
// channel until it is reopened. So each packet carries at most 44 bytes after its 16-byte header.
// The Stomp takes the stream in 512-byte windows (counting the 8-byte inner header): no packet
// may cross a window boundary, and the next window may only start after the Stomp's ack (a
// packet with the 0x08 bit) for the previous one. A packet that crosses a boundary gets no ack,
// and the Stomp then NAKs everything until it is power-cycled (a USB replug is not enough).
// Tested up to 8 KB (2026-12-11).
// At high speed (a PC) HX Edit does it differently: every packet from the Stomp carries 0x200 +
// the bytes it has taken since the channel opened, often only part of what was sent (8 bytes of a window, say), and HX
// Edit keeps at most 512 bytes unacked, sending up to 496 per packet into whatever room is left.
// Waiting for "an ack" after each 512 bytes instead overfilled the Stomp twice and wedged it
// until a power cycle (2026-12-24, captures 20261211-065307-preset-manage and -055921). With
// tune.credit the bridge follows HX Edit's rule.
static uint8_t txBuf[12288];
Tune tune;

int request(Channel &c, uint8_t op, const ArgsFn &args, uint32_t timeoutMs) {
  if (!c.up) return -2;
  uint8_t *body = txBuf;
  body[0] = 0x01;
  body[1] = 0x00;
  body[2] = c.res;
  body[3] = 0x00;
  uint16_t tx = nextTx++;
  lastTxSent = tx;
  if (nextTx > 60000) nextTx = 2000;
  mpack_writer_t w;
  mpack_writer_init(&w, (char *)body + 8, sizeof txBuf - 8);
  mpack_start_map(&w, 3);
  mpack_write_uint(&w, 102);
  mpack_write_uint(&w, tx);
  mpack_write_uint(&w, 100);
  mpack_write_uint(&w, op);
  mpack_write_uint(&w, 101);
  if (args) args(&w);
  else mpack_write_nil(&w);
  mpack_finish_map(&w);
  size_t n = mpack_writer_buffer_used(&w);
  if (mpack_writer_destroy(&w) != mpack_ok || n > tune.maxReq) {
    logf("%s: op %d request too big (%u B, max %u)", c.name, op, (unsigned)n, (unsigned)tune.maxReq);
    return -3;
  }
  uint32_t len = n;
  memcpy(body + 4, &len, 4);
  pendingCh = &c;
  pendingTx = tx;
  replyDone = false;
  // body = inner header + payload, sent in slices of tune.piece bytes (one packet each). With a
  // window, a slice never crosses a window boundary and the host waits for the device's ack
  // (any packet with the 0x08 bit) at each boundary.
  const size_t total = 8 + n;
  size_t pos = 0, win = 0, packets = 0;
  uint32_t a0 = c.acksIn, tSend = millis();
  if (tune.credit && c.txCount - (c.devGot - 0x200) > tune.window)  // counts that disagree: sends nothing
    logf("%s: op %d: %d bytes unacked before sending (device has %u, sent %u)", c.name, op, (int)(c.txCount - (c.devGot - 0x200)), (unsigned)(c.devGot - 0x200), (unsigned)c.txCount);
  while (pos < total && c.up) {
    size_t k = total - pos < tune.piece ? total - pos : tune.piece;
    if (tune.credit) {
      uint32_t t = millis();
      size_t room = 0;
      for (;;) {
        uint32_t unacked = c.txCount - (c.devGot - 0x200);
        room = unacked < tune.window ? tune.window - unacked : 0;
        if (room || millis() - t >= tune.ackWait || !c.up || !usbh::ready()) break;
        pump(2);
      }
      if (!room) {  // stop rather than overfill the Stomp's buffer
        logf("%s: op %d: no room after %u of %u bytes (%u packets; device has %u, sent %u); giving up", c.name, op, (unsigned)pos, (unsigned)total, (unsigned)packets, (unsigned)(c.devGot - 0x200), (unsigned)c.txCount);
        pendingCh = nullptr;
        c.fails++;
        return -1;
      }
      if (k > room) k = room;
    } else if (tune.window && tune.align && k > tune.window - win) k = tune.window - win;
    // A full-size USB packet does not end a transfer, so a request never ends on one: the Stomp
    // would wait for the rest. One byte less makes the last packet short.
    if (tune.fullData && k == tune.fullData && pos + k == total) k--;
    send(c, 0x04, body + pos, k);
    pos += k;
    win += k;
    packets++;
    if (tune.gapMs) {
      uint32_t g = millis();
      while (millis() - g < tune.gapMs) pump(1);
    }
    if (!tune.credit && pos < total && (tune.ackEach || (tune.window && win >= tune.window))) {
      uint32_t t = millis();
      while (c.acksIn == a0 && millis() - t < tune.ackWait && c.up && usbh::ready()) pump(2);
      if (c.acksIn == a0) {  // stop rather than overfill the Stomp's buffer
        logf("%s: op %d: no ack after %u of %u bytes (%u packets); giving up", c.name, op, (unsigned)pos, (unsigned)total, (unsigned)packets);
        pendingCh = nullptr;
        c.fails++;
        return -1;
      }
      if (tune.verbose) logf("%s: ack at %u/%u: device has %u, sent %u", c.name, (unsigned)pos, (unsigned)total, (unsigned)(c.devGot - 0x200), (unsigned)c.txCount);
      a0 = c.acksIn;
      win = tune.window && win >= tune.window ? win - tune.window : 0;
    }
  }
  if (tune.verbose && packets > 1) {  // the ack for the last part, if one comes
    uint32_t t = millis();
    while (c.acksIn == a0 && millis() - t < 300) pump(2);
    logf("%s: end: device has %u, sent %u%s", c.name, (unsigned)(c.devGot - 0x200), (unsigned)c.txCount, c.acksIn == a0 ? " (no final ack)" : "");
  }
  if (packets > 1) logf("%s: op %d sent: %u B in %u packets, %u ms (device has %u, sent %u)", c.name, op, (unsigned)total, (unsigned)packets, (unsigned)(millis() - tSend), (unsigned)(c.devGot - 0x200), (unsigned)c.txCount);
  uint32_t acks0 = c.emptyAcks;
  uint32_t t0 = millis(), lastPoll = millis();
  while (!replyDone && millis() - t0 < timeoutMs && c.up && usbh::ready()) {
    uint32_t before = c.lastRx;
    pump(10);
    keepalives();
    // At full speed the device sometimes answers a request with a bare ack and sends the reply
    // only when polled with another ack (seen on the preset list). Poll while it is idle.
    if (!replyDone && c.need == 0 && c.emptyAcks != acks0 && c.lastRx == before && millis() - lastPoll > 40) {
      lastPoll = millis();
      send(c, 0x08, nullptr, 0);
    }
  }
  pendingCh = nullptr;
  if (!replyDone) {
    c.fails++;
    logf("%s: no reply to op %d (tx %u)", c.name, op, tx);
    return c.up ? -1 : -2;
  }
  c.fails = 0;
  MpTree t(replyBuf, replyN);
  return mpInt(mpGet(t.root, 103), 0);
}

}  // namespace hx

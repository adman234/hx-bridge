// HX Stomp full-speed test.
//
// The XIAO ESP32-S3 acts as USB host (full speed only) to the HX Stomp XL and:
//   1. logs the device and configuration descriptors as the Stomp presents them at full speed,
//   2. runs OpenHX's session handshake on the vendor interface (if0, EP 0x01/0x81),
//   3. reads the preset list, and can select a preset (a visible change on the Stomp).
// Results are shown on a web page: join Wi-Fi "HX-Bridge-Test" (password hxbridge),
// then open http://192.168.4.1/.
//
// Packet bytes come from OpenHX (ref/openhx/crates/core/src/usb/protocol.rs, MIT).

#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <stdarg.h>

#include "usb/usb_host.h"

static const char *AP_SSID = "HX-Bridge-Test";
static const char *AP_PASS = "hxbridge";
static const uint16_t LINE6_VID = 0x0E41;
static const uint8_t EP_OUT = 0x01, EP_IN = 0x81, HX_IFACE = 0;
static const size_t XFER_SIZE = 512;

// ---------------------------------------------------------------- log

static String logBuf;
static SemaphoreHandle_t logMux;

static void logf(const char *fmt, ...) {
  char line[300];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  char ts[16];
  snprintf(ts, sizeof ts, "%8.2f  ", millis() / 1000.0);
  xSemaphoreTake(logMux, portMAX_DELAY);
  logBuf += ts;
  logBuf += line;
  logBuf += '\n';
  if (logBuf.length() > 40000) logBuf.remove(0, logBuf.length() - 30000);
  xSemaphoreGive(logMux);
  Serial.println(line);  // UART0 (pin D6) for anyone with a serial adapter
}

static void loghex(const char *label, const uint8_t *d, int n, int max = 40) {
  char line[300];
  int p = snprintf(line, sizeof line, "%s (%d B):", label, n);
  for (int i = 0; i < n && i < max && p < (int)sizeof line - 4; i++) p += snprintf(line + p, sizeof line - p, " %02X", d[i]);
  if (n > max) snprintf(line + p, sizeof line - p, " ...");
  logf("%s", line);
}

// ---------------------------------------------------------------- USB host plumbing

struct Pkt {
  uint16_t len;
  uint8_t data[XFER_SIZE];
};

static usb_host_client_handle_t client;
static usb_device_handle_t dev = nullptr;
static volatile uint8_t newDevAddr = 0;
static volatile bool devGone = false;
static QueueHandle_t inQ;
static SemaphoreHandle_t outDone;
static usb_transfer_t *inXfer = nullptr, *outXfer = nullptr;
static volatile usb_transfer_status_t outStatus;
static volatile bool hxReady = false;
static volatile uint32_t inPackets = 0, inErrors = 0;

static void clientEvent(const usb_host_client_event_msg_t *msg, void *) {
  if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) newDevAddr = msg->new_dev.address;
  else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) devGone = true;
}

static void usbLibTask(void *) {
  for (;;) {
    uint32_t flags;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
  }
}

static void usbClientTask(void *) {
  for (;;) usb_host_client_handle_events(client, portMAX_DELAY);
}

static QueueHandle_t liveQ;  // packets from the editor (03ED) and notification (03F0) channels

static void inDone(usb_transfer_t *t) {
  if (t->status == USB_TRANSFER_STATUS_COMPLETED) {
    inPackets++;
    Pkt p;
    p.len = t->actual_num_bytes;
    memcpy(p.data, t->data_buffer, p.len);
    uint16_t from = p.len >= 8 ? (p.data[4] | p.data[5] << 8) : 0;
    QueueHandle_t q = (from == 0x03ED || from == 0x03F0) ? liveQ : inQ;
    if (xQueueSend(q, &p, 0) != pdTRUE) inErrors++;
    if (!devGone) usb_host_transfer_submit(t);  // keep one IN transfer pending at all times
  } else {
    inErrors++;
    logf("IN transfer ended with status %d", (int)t->status);
  }
}

static void outCb(usb_transfer_t *t) {
  outStatus = t->status;
  xSemaphoreGive(outDone);
}

static bool bulkOut(const uint8_t *d, size_t n) {
  memcpy(outXfer->data_buffer, d, n);
  outXfer->num_bytes = n;
  esp_err_t e = usb_host_transfer_submit(outXfer);
  if (e != ESP_OK) {
    logf("OUT submit failed: %s", esp_err_to_name(e));
    return false;
  }
  if (xSemaphoreTake(outDone, pdMS_TO_TICKS(2000)) != pdTRUE) {
    logf("OUT timed out");
    return false;
  }
  if (outStatus != USB_TRANSFER_STATUS_COMPLETED) {
    logf("OUT status %d", (int)outStatus);
    return false;
  }
  return true;
}

// Wait for a reply whose sequence byte (offset 9) matches; log anything else.
static int readFor(uint8_t seq, Pkt &p, uint32_t ms) {
  uint32_t start = millis();
  while (millis() - start < ms) {
    if (xQueueReceive(inQ, &p, pdMS_TO_TICKS(ms - (millis() - start) + 1)) != pdTRUE) break;
    if (p.len > 11 && p.data[9] == seq) return p.len;
    loghex("  (other packet)", p.data, p.len, 16);
  }
  return -1;
}

static void drain() {
  Pkt p;
  while (xQueueReceive(inQ, &p, pdMS_TO_TICKS(60)) == pdTRUE) {
  }
}

// ---------------------------------------------------------------- HX protocol (from OpenHX)

static const uint8_t HANDSHAKE[] = {0x0C, 0x00, 0x00, 0x28, 0x01, 0x10, 0xEF, 0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x01,
                                    0x00, 0x21, 0x00, 0x10, 0x00, 0x00};
static const uint8_t SESSION_OPEN_1[] = {0x11, 0x00, 0x00, 0x18, 0x01, 0x10, 0xEF, 0x03, 0x00, 0x02, 0x00, 0x04, 0x00, 0x10,
                                         0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00};
static const uint8_t SESSION_CHUNK_1[] = {0x08, 0x00, 0x00, 0x18, 0x01, 0x10, 0xEF, 0x03,
                                          0x00, 0x03, 0x00, 0x08, 0x09, 0x10, 0x00, 0x00};
static const uint8_t SESSION_OPEN_2[] = {0x1A, 0x00, 0x00, 0x18, 0x01, 0x10, 0xEF, 0x03, 0x00, 0x04, 0x00, 0x04,
                                         0x09, 0x10, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x0A, 0x00, 0x00, 0x00,
                                         0x83, 0x66, 0xCD, 0x03, 0xE8, 0x64, 0xCC, 0xFE, 0x65, 0x80, 0x00, 0x00};
static const uint8_t SESSION_CHUNK_2[] = {0x08, 0x00, 0x00, 0x18, 0x01, 0x10, 0xEF, 0x03,
                                          0x00, 0x05, 0x00, 0x08, 0x1A, 0x10, 0x00, 0x00};
static const uint8_t OPEN_PRESETS[] = {0x19, 0x00, 0x00, 0x18, 0x01, 0x10, 0xEF, 0x03, 0x00, 0x06, 0x00, 0x04,
                                       0x1A, 0x10, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x09, 0x00, 0x00, 0x00,
                                       0x83, 0x66, 0xCD, 0x03, 0xE9, 0x64, 0x00, 0x65, 0xC0, 0x00, 0x00, 0x00};

static bool exchange(const char *name, const uint8_t *pkt, size_t n, Pkt &reply, uint32_t ms = 2000) {
  if (!bulkOut(pkt, n)) return false;
  int r = readFor(pkt[9], reply, ms);
  if (r < 0) {
    logf("%s: no reply", name);
    return false;
  }
  loghex(name, reply.data, reply.len, 24);
  return true;
}

static bool sessionInit() {
  Pkt p;
  drain();
  bool ok = false;
  for (int attempt = 0; attempt < 4 && !ok; attempt++) {
    if (!bulkOut(HANDSHAKE, sizeof HANDSHAKE)) return false;
    ok = readFor(0x00, p, 400) >= 0;
  }
  if (!ok) {
    logf("handshake: no reply after 4 tries");
    return false;
  }
  loghex("handshake", p.data, p.len, 24);
  return exchange("session open 1", SESSION_OPEN_1, sizeof SESSION_OPEN_1, p) &&
         exchange("session chunk 1", SESSION_CHUNK_1, sizeof SESSION_CHUNK_1, p) &&
         exchange("session open 2", SESSION_OPEN_2, sizeof SESSION_OPEN_2, p) &&
         exchange("session chunk 2", SESSION_CHUNK_2, sizeof SESSION_CHUNK_2, p);
}

// Preset entries in the stream: 0x81 <slot> 0x84 <key 109> <str>, where the device may encode
// integers as fixint, uint8 (CC xx) or uint16 (CD hi lo).
static int readUInt(const uint8_t *s, size_t n, size_t i, size_t &next) {
  if (i < n && s[i] < 0x80) return next = i + 1, s[i];
  if (i + 1 < n && s[i] == 0xCC) return next = i + 2, s[i + 1];
  if (i + 2 < n && s[i] == 0xCD) return next = i + 3, s[i + 1] << 8 | s[i + 2];
  return -1;
}

static void printPresetNames(const uint8_t *s, size_t n) {
  int count = 0;
  for (size_t i = 0; i + 4 < n; i++) {
    if (s[i] != 0x81) continue;
    size_t j;
    int slot = readUInt(s, n, i + 1, j);
    if (slot < 0 || j >= n || s[j] != 0x84) continue;
    size_t k;
    if (readUInt(s, n, j + 1, k) != 109 || k >= n) continue;
    size_t len, off;
    uint8_t t = s[k];
    if ((t & 0xE0) == 0xA0) len = t & 0x1F, off = k + 1;
    else if (t == 0xD9 && k + 1 < n) len = s[k + 1], off = k + 2;
    else continue;
    if (off + len > n) continue;
    char name[40];
    size_t m = min(len, sizeof name - 1);
    memcpy(name, s + off, m);
    name[m] = 0;
    if (m && name[m - 1] == 0) m--;
    logf("  preset %3d: %s", slot, name);
    count++;
  }
  logf("%d presets listed", count);
}

static void listPresets() {
  logf("--- list presets (setlist 0)");
  uint32_t t0 = millis();
  if (!sessionInit()) return;
  Pkt p;
  if (!exchange("open presets", OPEN_PRESETS, sizeof OPEN_PRESETS, p)) return;
  uint8_t req[40] = {0x1D, 0x00, 0x00, 0x18, 0x01, 0x10, 0xEF, 0x03, 0x00, 0x07, 0x00, 0x0C, 0x38, 0x10,
                     0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x0D, 0x00, 0x00, 0x00, 0x83, 0x66, 0xCD, 0x03,
                     0xEA, 0x64, 0x01, 0x65, 0x82, 0x6B, 0x00, 0x65, 0x02, 0x00, 0x00, 0x00};
  if (!exchange("open stream", req, sizeof req, p)) return;
  // At high speed the reply to "open stream" already carries data. At full speed it is a
  // header-only ack, and the data (whose inner header holds the total length) arrives in
  // reply to the first chunk request. So take the length from the first packet with data.
  static uint8_t stream[16384];
  size_t got = 0, expected = 0;
  bool haveLen = false;
  auto take = [&](const Pkt &q) {
    if (q.len <= 16) return;
    if (!haveLen && q.len >= 24) {
      expected = 8 + (q.data[20] | q.data[21] << 8 | q.data[22] << 16 | (uint32_t)q.data[23] << 24);
      haveLen = true;
    }
    if (got + q.len - 16 <= sizeof stream) {
      memcpy(stream + got, q.data + 16, q.len - 16);
      got += q.len - 16;
    }
  };
  take(p);
  uint8_t seq = 0x08;
  uint32_t offset = 0x1138;
  int requests = 0, empty = 0;
  while ((!haveLen || got < expected) && requests++ < 128) {
    uint8_t pg[16] = {0x08, 0x00, 0x00, 0x18, 0x01, 0x10, 0xEF, 0x03, 0x00, seq, 0x00, 0x08,
                      (uint8_t)offset, (uint8_t)(offset >> 8), (uint8_t)(offset >> 16), (uint8_t)(offset >> 24)};
    if (!bulkOut(pg, sizeof pg)) return;
    if (readFor(seq, p, 2000) < 0) {
      logf("stream: no reply to chunk request %d", requests);
      break;
    }
    if (p.len <= 16) empty++;
    if (requests <= 2) loghex("  chunk", p.data, p.len, 24);
    take(p);
    offset += 0x100;
    seq++;
  }
  if (empty) logf("stream: %d header-only replies (device not ready yet)", empty);
  logf("stream: %u of %u bytes in %d chunk requests, %lu ms", (unsigned)got, (unsigned)expected, requests,
       millis() - t0);
  printPresetNames(stream, got);
  drain();
}

static void selectPreset(uint8_t slot) {
  logf("--- select preset %d", slot);
  if (!sessionInit()) return;
  uint8_t req[40] = {0x1D, 0x00, 0x00, 0x18, 0x01, 0x10, 0xEF, 0x03, 0x00, 0x06, 0x00, 0x04, 0x1A, 0x10,
                     0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x0D, 0x00, 0x00, 0x00, 0x83, 0x66, 0xCD, 0x03,
                     0xF2, 0x64, 0x14, 0x65, 0x82, 0x6B, 0x00, 0x6C, slot, 0x00, 0x00, 0x00};
  Pkt p;
  if (exchange("select", req, sizeof req, p)) logf("select sent; the Stomp should now show preset %d", slot);
  drain();
}

// ---------------------------------------------------------------- live channels (HX Edit's 1080 editor + 1002 notifications)
//
// Framing (docs/protocol-notes.md): each side numbers its own packets (seq), and every packet's arg is
// 0x1000 (host side) + the number of bytes after the 8-byte prefix that the other side has sent so far.
// cmd 02 = channel open, 04 = data, 08 = ack, 0C = data + ack, 10 = keepalive. Data bodies start with an
// 8-byte inner header: 01 00 <res> 00 <len u32>, then the MessagePack payload. Long messages continue in
// further packets whose payload starts at byte 16, and each packet is acked with a cmd 08.

struct Chan {
  const char *name;
  uint16_t host, dev;
  uint8_t res;
  uint8_t seq;
  uint32_t rx;
  bool up;
  uint8_t *msg;
  size_t cap, need, have;
  uint32_t msgCount;
};
static uint8_t editorBuf[12288], notifyBuf[4096];
static Chan editor = {"editor", 0x1080, 0x03ED, 6, 0, 0, false, editorBuf, sizeof editorBuf, 0, 0, 0};
static Chan notify = {"notify", 0x1002, 0x03F0, 4, 0, 0, false, notifyBuf, sizeof notifyBuf, 0, 0, 0};
static uint16_t nextTx = 2000;

static void chanSend(Chan &c, uint8_t cmd, const uint8_t *body, size_t n, bool handshake = false) {
  uint8_t pkt[XFER_SIZE] = {};
  size_t total = 16 + n;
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
  uint32_t arg = 0x1000 + c.rx;
  if (handshake) arg = 0x21000100;
  memcpy(pkt + 12, &arg, 4);
  memcpy(pkt + 16, body, n);
  bulkOut(pkt, (total + 3) & ~3u);
  if (!handshake) c.seq++;
}

// Tiny MessagePack-to-text printer for the log.
static size_t mpPrint(const uint8_t *s, size_t n, size_t i, String &out, int depth = 0) {
  if (i >= n || out.length() > 600) return n;
  uint8_t t = s[i];
  auto be = [&](size_t at, int bytes) {
    uint32_t v = 0;
    for (int k = 0; k < bytes && at + k < n; k++) v = v << 8 | s[at + k];
    return v;
  };
  if (t < 0x80) return out += t, i + 1;
  if (t >= 0xE0) return out += (int)(int8_t)t, i + 1;
  if ((t & 0xE0) == 0xA0 || t == 0xD9 || t == 0xDA) {
    size_t len = t == 0xD9 ? s[i + 1] : t == 0xDA ? be(i + 1, 2) : t & 0x1F;
    size_t off = i + (t == 0xD9 ? 2 : t == 0xDA ? 3 : 1);
    out += '"';
    for (size_t k = 0; k < len && off + k < n; k++)
      if (s[off + k] >= 32) out += (char)s[off + k];
    out += '"';
    return off + len;
  }
  if (t == 0xC4 || t == 0xC5 || t == 0xC6) {
    int w = t == 0xC4 ? 1 : t == 0xC5 ? 2 : 4;
    uint32_t len = be(i + 1, w);
    out += "<bin " + String(len) + " B>";
    return i + 1 + w + len;
  }
  if ((t & 0xF0) == 0x90 || (t & 0xF0) == 0x80 || t == 0xDC || t == 0xDE) {
    bool map = (t & 0xF0) == 0x80 || t == 0xDE;
    size_t cnt = (t == 0xDC || t == 0xDE) ? be(i + 1, 2) : t & 0x0F;
    i += (t == 0xDC || t == 0xDE) ? 3 : 1;
    out += map ? '{' : '[';
    for (size_t k = 0; k < cnt && i < n; k++) {
      if (k) out += ", ";
      if (k >= 12 && !map) {
        out += "...";
        // skip the rest without printing
        String sink;
        for (; k < cnt && i < n; k++) i = mpPrint(s, n, i, sink, depth + 1);
        break;
      }
      i = mpPrint(s, n, i, out, depth + 1);
      if (map) {
        out += ": ";
        i = mpPrint(s, n, i, out, depth + 1);
      }
    }
    out += map ? '}' : ']';
    return i;
  }
  switch (t) {
    case 0xC0: return out += "nil", i + 1;
    case 0xC2: return out += "false", i + 1;
    case 0xC3: return out += "true", i + 1;
    case 0xCC: return out += s[i + 1], i + 2;
    case 0xCD: return out += be(i + 1, 2), i + 3;
    case 0xCE: return out += be(i + 1, 4), i + 5;
    case 0xD0: return out += (int)(int8_t)s[i + 1], i + 2;
    case 0xD1: return out += (int)(int16_t)be(i + 1, 2), i + 3;
    case 0xD2: return out += (int)(int32_t)be(i + 1, 4), i + 5;
    case 0xCA: {
      uint32_t v = be(i + 1, 4);
      float f;
      memcpy(&f, &v, 4);
      return out += String(f, 3), i + 5;
    }
    default: return out += "?" + String(t, HEX), n;
  }
}

static void onMessage(Chan &c) {
  c.msgCount++;
  String txt;
  mpPrint(c.msg, c.have, 0, txt);
  logf("%s <- %u B: %s", c.name, (unsigned)c.have, txt.c_str());
}

// Handle one packet from the device on a live channel.
static void livePacket(const Pkt &p) {
  uint16_t from = p.data[4] | p.data[5] << 8;
  Chan &c = from == editor.dev ? editor : notify;
  uint8_t cmd = p.data[11];
  uint16_t L = p.data[0] | p.data[1] << 8;
  if (cmd == 0x02) return;  // handshake reply
  if (L <= 8) return;       // pure ack or keepalive
  if (cmd != 0x04 && cmd != 0x0C) {
    loghex("  live: unexpected", p.data, p.len, 24);
    return;
  }
  size_t end = min<size_t>(L + 8, p.len);
  c.rx += L - 8;
  if (c.need == 0) {  // first packet of a message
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
  chanSend(c, 0x08, nullptr, 0);  // ack every data packet
  if (c.have >= c.need) {
    if (c.need <= c.cap) onMessage(c);
    else logf("%s <- %u B message (too big to keep)", c.name, (unsigned)c.need);
    c.need = c.have = 0;
  }
}

static void pumpLive(uint32_t ms) {
  Pkt p;
  uint32_t start = millis();
  do {
    if (xQueueReceive(liveQ, &p, pdMS_TO_TICKS(10)) == pdTRUE) livePacket(p);
  } while (millis() - start < ms);
}

static bool openChan(Chan &c) {
  c.seq = 2;
  c.rx = 0;
  c.need = c.have = 0;
  uint8_t hs[4] = {0x00, 0x10, 0x00, 0x00};
  chanSend(c, 0x02, hs, 4, true);
  pumpLive(150);
  uint8_t open[9] = {0x01, 0x00, c.res, 0x00, 0x01, 0x00, 0x00, 0x00, c.res};
  uint32_t before = c.msgCount;
  chanSend(c, 0x04, open, sizeof open);
  uint32_t start = millis();
  while (c.msgCount == before && millis() - start < 1500) pumpLive(20);
  c.up = c.msgCount != before;
  logf("%s channel (%04X<->%04X, resource %d): %s", c.name, c.host, c.dev, c.res, c.up ? "open" : "NO REPLY");
  return c.up;
}

// Send {102: tx, 100: op, 101: args} on the editor channel and wait for the reply.
static void editorRequest(uint8_t op, const uint8_t *args, size_t argLen) {
  if (!editor.up) {
    logf("editor channel is not open");
    return;
  }
  uint8_t body[8 + 64] = {0x01, 0x00, editor.res, 0x00};
  size_t n = 0;
  uint8_t *m = body + 8;
  uint16_t tx = nextTx++;
  m[n++] = 0x83;
  m[n++] = 0x66;
  m[n++] = 0xCD;
  m[n++] = tx >> 8;
  m[n++] = tx;
  m[n++] = 0x64;
  m[n++] = op;
  m[n++] = 0x65;
  memcpy(m + n, args, argLen);
  n += argLen;
  uint32_t len = n;
  memcpy(body + 4, &len, 4);
  logf("editor -> op %d (tx %d)", op, tx);
  uint32_t before = editor.msgCount, start = millis();
  chanSend(editor, 0x04, body, 8 + n);
  while (editor.msgCount == before && millis() - start < 3000) pumpLive(20);
  if (editor.msgCount == before) logf("editor: no reply to op %d", op);
}

static void startLive() {
  logf("--- opening HX Edit's live channels");
  openChan(editor);
  openChan(notify);
  static const uint8_t NIL[] = {0xC0}, EMPTY[] = {0x80};
  editorRequest(23, NIL, 1);    // current preset
  editorRequest(22, NIL, 1);    // whole current preset blob
  editorRequest(76, EMPTY, 1);  // global EQ
  logf("live channels ready: press footswitches or change presets on the Stomp; events appear here");
}

// ---------------------------------------------------------------- device setup

static void logStringDesc(const char *label, const usb_str_desc_t *s) {
  if (!s) return;
  char out[64];
  int n = 0;
  for (int i = 0; i < (s->bLength - 2) / 2 && n < 63; i++) out[n++] = (char)s->wData[i];
  out[n] = 0;
  logf("%s: %s", label, out);
}

static void openDevice(uint8_t addr) {
  esp_err_t e = usb_host_device_open(client, addr, &dev);
  if (e != ESP_OK) {
    logf("device_open failed: %s", esp_err_to_name(e));
    return;
  }
  usb_device_info_t info;
  usb_host_device_info(dev, &info);
  logf("=== device at address %d, speed: %s, bMaxPacketSize0 %d", addr,
       info.speed == USB_SPEED_FULL ? "FULL (12 Mbit/s)" : "LOW", info.bMaxPacketSize0);
  logStringDesc("manufacturer", info.str_desc_manufacturer);
  logStringDesc("product", info.str_desc_product);
  const usb_device_desc_t *dd;
  usb_host_get_device_descriptor(dev, &dd);
  logf("VID:PID %04X:%04X  bcdUSB %04X  bcdDevice %04X  configs %d", dd->idVendor, dd->idProduct, dd->bcdUSB,
       dd->bcdDevice, dd->bNumConfigurations);

  const usb_config_desc_t *cd;
  usb_host_get_active_config_descriptor(dev, &cd);
  logf("config: %d interfaces, %d bytes, max power %d mA", cd->bNumInterfaces, cd->wTotalLength, cd->bMaxPower * 2);
  const uint8_t *d = (const uint8_t *)cd;
  bool vendorOk = false;
  int curIf = -1, curAlt = -1;
  for (int i = 0; i < cd->wTotalLength && d[i] >= 2; i += d[i]) {
    if (d[i + 1] == 0x04) {
      curIf = d[i + 2];
      curAlt = d[i + 3];
      logf("  if%d alt%d  class %02X/%02X/%02X  %d endpoints", curIf, curAlt, d[i + 5], d[i + 6], d[i + 7], d[i + 4]);
    } else if (d[i + 1] == 0x05) {
      static const char *types[] = {"control", "iso", "bulk", "interrupt"};
      uint16_t mps = d[i + 4] | d[i + 5] << 8;
      logf("     ep %02X %-9s max packet %d  interval %d", d[i + 2], types[d[i + 3] & 3], mps, d[i + 6]);
      if (curIf == HX_IFACE && curAlt == 0 && (d[i + 2] == EP_IN || d[i + 2] == EP_OUT) && (d[i + 3] & 3) == 2)
        vendorOk = true;
    }
  }
  if (dd->idVendor != LINE6_VID) {
    logf("not a Line 6 device; ignoring it");
    return;
  }
  if (!vendorOk) {
    logf("RESULT: the vendor interface (if0, bulk 0x01/0x81) is NOT offered at full speed. Needs a high-speed host.");
    return;
  }
  e = usb_host_interface_claim(client, dev, HX_IFACE, 0);
  if (e != ESP_OK) {
    logf("claim if0 failed: %s", esp_err_to_name(e));
    return;
  }
  usb_host_transfer_alloc(XFER_SIZE, 0, &inXfer);
  usb_host_transfer_alloc(XFER_SIZE, 0, &outXfer);
  inXfer->device_handle = outXfer->device_handle = dev;
  inXfer->bEndpointAddress = EP_IN;
  inXfer->num_bytes = XFER_SIZE;
  inXfer->callback = inDone;
  outXfer->bEndpointAddress = EP_OUT;
  outXfer->callback = outCb;
  e = usb_host_transfer_submit(inXfer);
  if (e != ESP_OK) {
    logf("IN submit failed: %s", esp_err_to_name(e));
    return;
  }
  hxReady = true;
  logf("vendor interface claimed; running the preset list test");
  listPresets();
  startLive();
}

static void closeDevice() {
  hxReady = false;
  editor.up = notify.up = false;
  logf("=== device unplugged");
  if (dev) {
    usb_host_interface_release(client, dev, HX_IFACE);
    if (inXfer) usb_host_transfer_free(inXfer);
    if (outXfer) usb_host_transfer_free(outXfer);
    inXfer = outXfer = nullptr;
    usb_host_device_close(client, dev);
    dev = nullptr;
  }
  devGone = false;
}

// ---------------------------------------------------------------- worker + web

static QueueHandle_t cmdQ;  // int: -1 = list, 0..127 = select preset, 1000+op = editor request

static void hxTask(void *) {
  for (;;) {
    if (newDevAddr) {
      uint8_t a = newDevAddr;
      newDevAddr = 0;
      openDevice(a);
    }
    if (devGone) closeDevice();
    if (hxReady) pumpLive(30);  // handle notifications and editor replies as they arrive
    // HX Edit sends a keepalive (cmd 0x10, arg = byte counter) on every open channel about once a
    // second; without it the Stomp drops the channel within a minute.
    static uint32_t lastKeepalive = 0;
    if (hxReady && millis() - lastKeepalive > 1000) {
      lastKeepalive = millis();
      if (editor.up) chanSend(editor, 0x10, nullptr, 0);
      if (notify.up) chanSend(notify, 0x10, nullptr, 0);
    }
    int cmd;
    if (xQueueReceive(cmdQ, &cmd, pdMS_TO_TICKS(hxReady ? 0 : 100)) == pdTRUE) {
      if (!hxReady) logf("no Stomp connected");
      else if (cmd < 0) listPresets();
      else if (cmd >= 1000) {
        static const uint8_t NIL[] = {0xC0};
        editorRequest(cmd - 1000, NIL, 1);
      } else selectPreset(cmd);
    }
  }
}

static WebServer web(80);

static const char PAGE[] PROGMEM = R"HTML(<!doctype html><html><head><meta name=viewport content="width=device-width">
<title>HX full-speed test</title><style>body{font:14px system-ui;margin:12px;background:#111;color:#ddd}
pre{background:#000;padding:8px;white-space:pre-wrap;font:12px monospace}button,input{font-size:16px;margin:4px}</style></head>
<body><h3>HX Stomp full-speed test</h3>
<button onclick="fetch('/list')">List presets</button>
<input id=n type=number min=0 max=127 value=13 style="width:5em">
<button onclick="fetch('/select?n='+n.value)">Select preset</button>
<button onclick="copyLog()">Copy log</button>
<pre id=log>loading...</pre>
<details><summary>Home Wi-Fi (lets Claude update and read this device from the PC)</summary>
<p id=sta></p><form method=post action=/wifi>
<input name=ssid placeholder="Wi-Fi name"><br><input name=pass type=password placeholder="password"><br>
<button>Save and restart</button></form></details>
<script>
function copyLog(){const t=document.createElement('textarea');t.value=log.textContent;document.body.appendChild(t);
t.select();document.execCommand('copy');t.remove()}
async function r(){try{log.textContent=await (await fetch('/log')).text();
sta.textContent=await (await fetch('/sta')).text()}catch(e){}setTimeout(r,1000)}r()</script></body></html>)HTML";

void setup() {
  Serial.begin(115200);
  logMux = xSemaphoreCreateMutex();
  inQ = xQueueCreate(32, sizeof(Pkt));
  liveQ = xQueueCreate(32, sizeof(Pkt));
  outDone = xSemaphoreCreateBinary();
  cmdQ = xQueueCreate(4, sizeof(int));

  // Own access point always; also join the home network if one was saved from the page.
  Preferences prefs;
  prefs.begin("hx", true);
  String ssid = prefs.getString("ssid", ""), pass = prefs.getString("pass", "");
  prefs.end();
  WiFi.mode(WIFI_AP_STA);
  WiFi.setHostname("hx-bridge");
  WiFi.softAP(AP_SSID, AP_PASS);
  logf("Wi-Fi \"%s\" up, open http://%s/", AP_SSID, WiFi.softAPIP().toString().c_str());
  if (ssid.length()) {
    WiFi.begin(ssid.c_str(), pass.c_str());
    logf("joining home Wi-Fi \"%s\"", ssid.c_str());
  }
  MDNS.begin("hx-bridge");
  MDNS.addService("http", "tcp", 80);

  web.on("/sta", [] {
    web.send(200, "text/plain",
             WiFi.status() == WL_CONNECTED ? "Home Wi-Fi: connected, http://hx-bridge.local/ or http://" +
                                                 WiFi.localIP().toString() + "/"
                                           : String("Home Wi-Fi: not connected"));
  });
  web.on("/wifi", HTTP_POST, [] {
    Preferences p;
    p.begin("hx", false);
    p.putString("ssid", web.arg("ssid"));
    p.putString("pass", web.arg("pass"));
    p.end();
    web.send(200, "text/plain", "Saved. Restarting; reconnect to HX-Bridge-Test and reload in 10 s.");
    delay(500);
    ESP.restart();
  });
  // Over-the-air update: curl -F firmware=@firmware.bin http://hx-bridge.local/update
  web.on(
      "/update", HTTP_POST,
      [] {
        bool ok = !Update.hasError();
        web.send(ok ? 200 : 500, "text/plain", ok ? "OK, restarting\n" : "update failed\n");
        delay(500);
        if (ok) ESP.restart();
      },
      [] {
        HTTPUpload &u = web.upload();
        if (u.status == UPLOAD_FILE_START) {
          logf("OTA update starting");
          Update.begin(UPDATE_SIZE_UNKNOWN);
        } else if (u.status == UPLOAD_FILE_WRITE) {
          Update.write(u.buf, u.currentSize);
        } else if (u.status == UPLOAD_FILE_END) {
          if (Update.end(true)) logf("OTA update written: %u bytes", (unsigned)u.totalSize);
          else logf("OTA update failed: %s", Update.errorString());
        }
      });

  web.on("/", [] { web.send_P(200, "text/html", PAGE); });
  web.on("/log", [] {
    xSemaphoreTake(logMux, portMAX_DELAY);
    String copy = logBuf;
    xSemaphoreGive(logMux);
    web.send(200, "text/plain", copy);
  });
  web.on("/list", [] {
    int c = -1;
    xQueueSend(cmdQ, &c, 0);
    web.send(200, "text/plain", "ok");
  });
  web.on("/op", [] {  // editor request with nil args, e.g. /op?n=23
    int n = web.arg("n").toInt();
    if (n < 0 || n > 127) return web.send(400, "text/plain", "0..127");
    n += 1000;
    xQueueSend(cmdQ, &n, 0);
    web.send(200, "text/plain", "ok");
  });
  web.on("/select", [] {
    int n = web.arg("n").toInt();
    if (n < 0 || n > 127) return web.send(400, "text/plain", "0..127");
    xQueueSend(cmdQ, &n, 0);
    web.send(200, "text/plain", "ok");
  });
  web.begin();

  usb_host_config_t hc = {};
  hc.intr_flags = ESP_INTR_FLAG_LEVEL1;
  esp_err_t e = usb_host_install(&hc);
  logf("USB host install: %s", esp_err_to_name(e));
  xTaskCreatePinnedToCore(usbLibTask, "usblib", 4096, nullptr, 20, nullptr, 0);
  usb_host_client_config_t cc = {};
  cc.is_synchronous = false;
  cc.max_num_event_msg = 8;
  cc.async.client_event_callback = clientEvent;
  e = usb_host_client_register(&cc, &client);
  logf("USB client register: %s. Waiting for the Stomp...", esp_err_to_name(e));
  xTaskCreatePinnedToCore(usbClientTask, "usbclient", 4096, nullptr, 15, nullptr, 0);
  xTaskCreatePinnedToCore(hxTask, "hx", 8192, nullptr, 5, nullptr, 1);
}

void loop() {
  web.handleClient();
  static bool wasUp = false;
  bool up = WiFi.status() == WL_CONNECTED;
  if (up != wasUp) {
    wasUp = up;
    if (up) logf("home Wi-Fi connected: http://hx-bridge.local/  (%s)", WiFi.localIP().toString().c_str());
  }
  delay(2);
}

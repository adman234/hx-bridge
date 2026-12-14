#include "web.h"

#include <ArduinoJson.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>

#include "bridge.h"
#include "hxproto.h"
#include "index_html.h"
#include "log.h"
#include "models.h"
#include "net.h"
#include "store.h"
#include "mcp.h"
#include "state.h"

using namespace st;

static AsyncWebServer server(80);
static AsyncWebSocket ws("/ws");
static uint32_t restartAt = 0;
static size_t otaWritten = 0;  // bytes of a finished, accepted /update upload (0 = none)
static String otaError;        // why the last /update upload failed
static File uploadFile;

static const char *CATALOG = "/catalog.json.gz";

void wsBroadcast(const String &json) {
  if (ws.count()) ws.textAll(json);
}

static String serialize(JsonDocument &d) {
  String s;
  serializeJson(d, s);
  return s;
}

String statusJson() {
  JsonDocument d;
  d["t"] = "status";
  lock();
  d["usb"] = S.usb;
  d["cfg"] = S.cfgUp;
  d["editor"] = S.editorUp;
  d["notify"] = S.notifyUp;
  d["stuck"] = S.stuck;
  unlock();
  d["sta"] = WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String();
  d["ip"] = WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String();
  d["rssi"] = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
  d["host"] = netHost();
  d["apssid"] = netApSsid();
  d["ap"] = netApOn();
  d["catalog"] = LittleFS.exists(CATALOG);
  d["models"] = models::count();
  d["mcp"] = mcpEnabled();
  d["up"] = millis() / 1000;
  return serialize(d);
}

String presetsJson() {
  JsonDocument d;
  d["t"] = "presets";
  JsonArray a = d["names"].to<JsonArray>();
  lock();
  d["setlist"] = S.setlist;
  for (int i = 0; i < S.presetCount; i++) a.add(S.presets[i]);
  unlock();
  return serialize(d);
}

String presetJson() {
  JsonDocument d;
  d["t"] = "preset";
  lock();
  d["have"] = S.havePreset;
  d["loading"] = S.loading;
  d["setlist"] = S.setlist;
  d["pos"] = S.pos;
  d["name"] = S.name;
  d["snap"] = S.snap;
  d["tempo"] = S.tempo;
  JsonArray sn = d["snaps"].to<JsonArray>();
  for (int i = 0; i < NSNAP; i++) sn.add(S.snaps[i]);
  JsonArray bl = d["blocks"].to<JsonArray>();
  JsonArray io = d["io"].to<JsonArray>();
  for (int i = 0; i < S.nblocks + S.nio; i++) {
    const Block &b = i < S.nblocks ? S.blocks[i] : S.io[i - S.nblocks];
    JsonObject o = (i < S.nblocks ? bl : io).add<JsonObject>();
    if (b.io) o["x"] = b.io == IO_INPUT ? "in" : b.io == IO_OUTPUT ? "out" : b.io == IO_SPLIT ? "split" : "join";
    o["s"] = b.slot;
    o["m"] = b.model;
    o["on"] = b.on;
    o["b"] = b.pathB;
    o["np"] = b.np;
    auto vals = [](JsonArray v, const Param *p, int n) {
      for (int k = 0; k < n; k++) {
        if (p[k].t == V_BOOL) v.add(p[k].v != 0);
        else if (p[k].t == V_INT) v.add((long)p[k].v);
        else v.add(p[k].v);
      }
    };
    vals(o["v"].to<JsonArray>(), b.p, b.n);
    if (b.special) o["sp"] = true;
    if (b.model2) {  // dual block: second model; its params are k = 64 + i
      o["m2"] = b.model2;
      o["np2"] = b.np2;
      vals(o["v2"].to<JsonArray>(), b.p2, b.n2);
    }
  }
  if (S.haveSnapOn) {  // all snapshots: on bits by slot, and [slot, k, [value per snapshot]]
    JsonObject sc = d["sc"].to<JsonObject>();
    JsonArray on = sc["on"].to<JsonArray>();
    for (int i = 0; i < NSNAP; i++) on.add(S.snapOn[i]);
    JsonArray cl = sc["c"].to<JsonArray>();
    for (int i = 0; i < S.nsnapctl; i++) {
      JsonArray e = cl.add<JsonArray>();
      e.add(S.snapctl[i].slot);
      e.add(S.snapctl[i].k);
      JsonArray v = e.add<JsonArray>();
      for (int j = 0; j < NSNAP; j++) v.add(S.snapctl[i].v[j]);
    }
  }
  unlock();
  return serialize(d);
}

String undoJson() {
  static store::UndoInfo list[store::UNDO_KEEP];
  int n = store::listUndo(list, store::UNDO_KEEP);
  JsonDocument d;
  d["t"] = "undo";
  JsonArray a = d["list"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    JsonObject o = a.add<JsonObject>();
    o["seq"] = list[i].seq;
    if (list[i].group != list[i].seq) o["group"] = list[i].group;
    uint8_t k = list[i].kind;
    o["kind"] = k == store::U_PRESET ? "preset" : k == store::U_IR ? "ir" : "global";
    o["what"] = list[i].what;
    o["undone"] = list[i].undone;
    if (k == store::U_PRESET) {
      o["pos"] = list[i].pos;
      o["name"] = list[i].name;
    } else if (k == store::U_IR) {
      o["slot"] = list[i].pos + 1;  // IR slots count from 1 everywhere outside the bridge
      if (list[i].len) o["name"] = list[i].name;  // cut to 19 characters; no name = the slot was empty
    } else {
      o["id"] = list[i].id;
      o["old"] = list[i].value;
    }
  }
  return serialize(d);
}

String irsJson(bool refresh) {
  static store::IrInfo l[store::IR_SLOTS];
  int n = irCache(l, store::IR_SLOTS);
  if (n < 0 || refresh) {
    Cmd c;
    c.kind = C_IRLIST;
    int st;
    String msg;
    bridgeRun(c, 6000, st, msg);
    n = irCache(l, store::IR_SLOTS);
  }
  JsonDocument d;
  d["t"] = "irs";
  d["slots"] = store::IR_SLOTS;
  JsonArray a = d["irs"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    JsonObject o = a.add<JsonObject>();
    o["slot"] = l[i].slot + 1;
    o["name"] = l[i].name;
    o["md5"] = l[i].md5;
  }
  if (n < 0) d["error"] = "could not read the IR list";
  return serialize(d);
}

String globalsJson() {
  JsonDocument d;
  // One op 85 read gets every value; ids it doesn't report fall back to a single read.
  Cmd c;
  c.kind = C_GALL;
  int st;
  String msg;
  static store::GlobalVal v[200];
  int nv = bridgeRun(c, 5000, st, msg) && st >= 0 ? globalCache(v, 200) : 0;
  int n;
  const store::GlobalDef *defs = store::globalDefs(&n);
  JsonArray a = d["globals"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    const store::GlobalDef &g = defs[i];
    JsonObject o = a.add<JsonObject>();
    o["id"] = g.id;
    o["name"] = g.name;
    o["group"] = g.group;
    o["type"] = g.vtype == 2 ? "bool" : g.vtype == 0 ? "int" : "float";
    o["min"] = g.min;
    o["max"] = g.max;
    if (*g.unit) o["unit"] = g.unit;
    if (g.step > 0) o["step"] = g.step;
    if (g.choices) {
      JsonArray ch = o["choices"].to<JsonArray>();
      char l[32];
      for (int k = 0; k <= (int)(g.max - g.min); k++) ch.add(String(store::globalLabel(&g, g.min + k, l, sizeof l)));
    }
    bool have = false;
    float val = 0;
    for (int k = 0; k < nv; k++)
      if (v[k].id == g.id) { have = true; val = v[k].value; break; }
    if (!have) {
      Cmd r;
      r.kind = C_GREAD;
      r.a = g.id;
      if (bridgeRun(r, 3000, st, msg) && st >= 0) {
        have = true;
        val = msg.substring(msg.lastIndexOf(' ') + 1).toFloat();
      }
    }
    if (!have) continue;
    if (g.vtype == 2) o["value"] = val != 0;
    else if (g.vtype == 0) o["value"] = (long)lroundf(val);
    else o["value"] = val;
    char l[32];
    if (*store::globalLabel(&g, val, l, sizeof l)) o["label"] = String(l);
  }
  // Every other named setting, read-only (names from HX Edit's table, in models.tsv).
  if (nv) {
    JsonArray s = d["settings"].to<JsonArray>();
    for (int i = 0; i < nv; i++) {
      const char *nm = models::globalName(v[i].id);
      if (!nm || store::globalDef(v[i].id) || models::globalFlags(v[i].id) & 256) continue;  // unnamed, writable (above) or device state
      JsonObject o = s.add<JsonObject>();
      o["id"] = v[i].id;
      o["name"] = nm;
      if (v[i].vtype == 2) o["value"] = v[i].value != 0;
      else if (v[i].vtype == 0) o["value"] = (long)v[i].value;
      else o["value"] = v[i].value;
    }
    if (!models::globalName(0)) d["note"] = "upload models.tsv (tools/make_catalog.py --upload) for the setting names";
  }
  return serialize(d);
}

static void onWsMessage(AsyncWebSocketClient *client, const char *data, size_t len) {
  JsonDocument d;
  if (deserializeJson(d, data, len)) return;
  const char *t = d["t"] | "";
  Cmd c;
  if (!strcmp(t, "select")) {
    c.kind = C_SELECT;
    c.a = d["pos"] | -1;
    if (c.a < 0 || c.a >= MAX_PRESETS) return;
  } else if (!strcmp(t, "snap")) {
    c.kind = C_SNAP;
    c.a = d["n"] | -1;
    if (c.a < 0 || c.a >= NSNAP) return;
  } else if (!strcmp(t, "toggle")) {
    c.kind = C_TOGGLE;
    c.a = d["s"] | -1;
    c.b = (d["on"] | false) ? 1 : 0;
    if (c.a < 0) return;
  } else if (!strcmp(t, "param")) {
    c.kind = C_PARAM;
    c.a = d["s"] | -1;
    c.b = d["k"] | -1;
    c.v = d["v"].is<bool>() ? (d["v"].as<bool>() ? 1.f : 0.f) : d["v"].as<float>();
    if (c.a < 0 || c.b < 0) return;
  } else if (!strcmp(t, "refresh")) {
    c.kind = C_REFRESH;
  } else if (!strcmp(t, "add") || !strcmp(t, "model")) {
    c.kind = !strcmp(t, "add") ? C_ADD : C_MODEL;
    c.a = d["s"] | -1;
    c.b = d["m"] | -1;
    c.v = (d["m2"] | -1) + 1;  // dual block: second model (amp+cab, cab+cab); 0 = none
    if (c.a < 0 || c.b < 0) return;
  } else if (!strcmp(t, "del")) {
    c.kind = C_DEL;
    c.a = d["s"] | -1;
    if (c.a < 0) return;
  } else if (!strcmp(t, "move")) {
    c.kind = C_MOVE;
    c.a = d["s"] | -1;
    c.b = d["to"] | -1;
    if (c.a < 0 || c.b < 0) return;
  } else if (!strcmp(t, "psave") || !strcmp(t, "prename") || !strcmp(t, "pcopy") || !strcmp(t, "pswap")) {
    // Stored presets: the page sends the name it shows for the target slot ("expect"); the
    // bridge refuses if the slot holds something else, and keeps the old content for undo.
    c.kind = !strcmp(t, "psave") ? C_PSAVE : !strcmp(t, "prename") ? C_PRENAME : !strcmp(t, "pcopy") ? C_PCOPY : C_PSWAP;
    c.a = d["pos"] | -1;
    c.b = d["to"] | -1;
    strlcpy(c.name, d["name"] | "", sizeof c.name);
    strlcpy(c.expect, d["expect"] | "", sizeof c.expect);
    if (c.a < 0 || c.a >= MAX_PRESETS) return;
    if ((c.kind == C_PCOPY || c.kind == C_PSWAP) && (c.b < 0 || c.b >= MAX_PRESETS)) return;
  } else if (!strcmp(t, "undo")) {
    c.kind = C_UNDO;
    c.v = d["seq"] | 0;
  } else if (!strcmp(t, "gset")) {
    c.kind = C_GSET;
    c.a = d["id"] | -1;
    c.v = d["v"].is<bool>() ? (d["v"].as<bool>() ? 1.f : 0.f) : d["v"].as<float>();
    if (c.a < 0) return;
    if (d["v"].is<const char *>() && !store::globalChoice(store::globalDef(c.a), d["v"].as<const char *>(), &c.v)) return;
  } else {
    return;
  }
  if (!bridgeCommand(c)) logf("web: command queue full");
}

static void onWsEvent(AsyncWebSocket *, AsyncWebSocketClient *client, AwsEventType type, void *arg, uint8_t *data,
                      size_t len) {
  if (type == WS_EVT_CONNECT) {
    client->text(statusJson());
    client->text(presetsJson());
    client->text(presetJson());
  } else if (type == WS_EVT_DATA) {
    AwsFrameInfo *info = (AwsFrameInfo *)arg;
    if (info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT)
      onWsMessage(client, (const char *)data, len);
  }
}

void webBegin() {
  if (!LittleFS.begin(true)) logf("LittleFS: mount failed");
  models::begin();
  store::begin();

  ws.onEvent(onWsEvent);
  server.addHandler(&ws);

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *r) {
    AsyncWebServerResponse *res = r->beginResponse(200, "text/html", (const uint8_t *)INDEX_HTML, strlen(INDEX_HTML));
    r->send(res);
  });
  server.on("/log", HTTP_GET, [](AsyncWebServerRequest *r) { r->send(200, "text/plain", logText()); });
#if HX_DEV
  // Development build only (env xiao-dev): raw protocol access that bypasses the bridge's
  // checks and the undo log. The normal build leaves all of these out.
  // Recovery testing: /api/debug?ch=editor&action=reopen|mute
  server.on("/api/debug", HTTP_GET, [](AsyncWebServerRequest *r) {
    String ch = r->hasParam("ch") ? r->getParam("ch")->value() : "";
    String act = r->hasParam("action") ? r->getParam("action")->value() : "";
    Cmd c;
    if (act == "echoblob") {  // chunked-send test: write the edit buffer back unchanged
      c.kind = C_ECHOBLOB;
      bridgeCommand(c);
      return r->send(200, "text/plain", "ok\n");
    }
    c.kind = C_DEBUG;
    c.a = ch == "cfg" ? 0 : ch == "editor" ? 1 : ch == "notify" ? 2 : -1;
    c.b = act == "mute" ? 1 : act == "crash" ? 2 : 0;
    if (act == "crash") c.a = 0;
    if (c.a < 0 || (act != "mute" && act != "reopen" && act != "crash"))
      return r->send(400, "text/plain", "ch=cfg|editor|notify&action=reopen|mute, or action=crash\n");
    bridgeCommand(c);
    r->send(200, "text/plain", "ok\n");
  });
  // Protocol experiments: /api/raw?hex=0800001801... sends one packet and logs the replies.
  server.on("/api/raw", HTTP_GET, [](AsyncWebServerRequest *r) {
    String h = r->hasParam("hex") ? r->getParam("hex")->value() : "";
    size_t n = h.length() / 2;
    if (n < 8 || n > sizeof rawBuf || h.length() % 2) return r->send(400, "text/plain", "hex=16..128 hex digits\n");
    for (size_t i = 0; i < n; i++) rawBuf[i] = strtoul(h.substring(2 * i, 2 * i + 2).c_str(), nullptr, 16);
    Cmd c;
    c.kind = C_RAW;
    c.a = n;
    bridgeCommand(c);
    r->send(200, "text/plain", "ok\n");
  });
  // Dev: /api/req?ch=editor&op=40&args=<msgpack hex> queues one request; /api/reply returns
  // "<id> <status> <reply hex>" once it is done ("<id> pending" before that).
  server.on("/api/req", HTTP_GET, [](AsyncWebServerRequest *r) {
    String h = r->hasParam("args") ? r->getParam("args")->value() : "";
    String ch = r->hasParam("ch") ? r->getParam("ch")->value() : "editor";
    int op = r->hasParam("op") ? r->getParam("op")->value().toInt() : -1;
    size_t n = h.length() / 2;
    if (op < 0 || op > 255 || n > sizeof rawBuf || h.length() % 2) return r->send(400, "text/plain", "op=0..255, args=up to 64 bytes of hex\n");
    if (reqDone != reqId) return r->send(409, "text/plain", "busy\n");
    for (size_t i = 0; i < n; i++) rawBuf[i] = strtoul(h.substring(2 * i, 2 * i + 2).c_str(), nullptr, 16);
    Cmd c;
    c.kind = C_REQ;
    c.a = ch == "cfg" ? 0 : 1;
    c.b = op;
    c.v = n;
    reqPad = r->hasParam("pad") ? r->getParam("pad")->value().toInt() : 0;
    reqId = reqId + 1;
    if (!bridgeCommand(c)) { reqDone = reqId; return r->send(503, "text/plain", "queue full\n"); }
    r->send(200, "text/plain", String(reqId) + "\n");
  });
  // Dev: /api/tune?piece=44&window=512&ack=1000&gap=0&max=256&align=1&each=0 (any subset).
  server.on("/api/tune", HTTP_GET, [](AsyncWebServerRequest *r) {
    auto num = [&](const char *k, uint16_t &v) { if (r->hasParam(k)) v = r->getParam(k)->value().toInt(); };
    auto flag = [&](const char *k, bool &v) { if (r->hasParam(k)) v = r->getParam(k)->value().toInt() != 0; };
    num("piece", hx::tune.piece);
    num("window", hx::tune.window);
    num("ack", hx::tune.ackWait);
    num("gap", hx::tune.gapMs);
    num("max", hx::tune.maxReq);
    flag("align", hx::tune.align);
    flag("each", hx::tune.ackEach);
    flag("verbose", hx::tune.verbose);
    if (hx::tune.piece < 1) hx::tune.piece = 1;
    if (hx::tune.piece > 496) hx::tune.piece = 496;
    char b[160];
    snprintf(b, sizeof b, "piece %u window %u ack %u gap %u max %u align %d each %d\n", hx::tune.piece, hx::tune.window,
             hx::tune.ackWait, hx::tune.gapMs, hx::tune.maxReq, hx::tune.align, hx::tune.ackEach);
    r->send(200, "text/plain", b);
  });
  // Dev: POST a raw preset blob; the next /api/debug?action=echoblob sends it with op 21.
  server.on(
      "/api/blob21", HTTP_POST, [](AsyncWebServerRequest *r) { r->send(200, "text/plain", String((unsigned)upBlobLen) + " B stored\n"); },
      nullptr,
      [](AsyncWebServerRequest *r, uint8_t *data, size_t len, size_t index, size_t total) {
        if (!index) {
          free(upBlob);
          upBlobLen = 0;
          upBlob = (uint8_t *)malloc(total);
        }
        if (upBlob && index + len <= total) memcpy(upBlob + index, data, len);
        if (upBlob && index + len == total) upBlobLen = total;
      });
  server.on("/api/reply", HTTP_GET, [](AsyncWebServerRequest *r) {
    if (reqDone != reqId) return r->send(200, "text/plain", String(reqId) + " pending\n");
    AsyncResponseStream *res = r->beginResponseStream("text/plain");
    res->printf("%u %d ", reqDone, reqStatus);
    static const char hx[] = "0123456789abcdef";
    for (size_t i = 0; i < reqReplyLen; i++) { res->write(hx[reqReply[i] >> 4]); res->write(hx[reqReply[i] & 15]); }
    res->write('\n');
    r->send(res);
  });
#endif
  server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest *r) {
    String s = "{\"status\":" + statusJson() + ",\"presets\":" + presetsJson() + ",\"preset\":" + presetJson() + "}";
    r->send(200, "application/json", s);
  });

  // Stored presets for PC backups: GET /api/stored?pos=N returns the raw blob (X-Preset-Name
  // header). POST /api/stored?pos=N&expect=<name now>&name=<new name> with a blob body writes
  // it back (the old content goes to the undo log first).
  server.on(
      "/api/stored", HTTP_ANY,
      [](AsyncWebServerRequest *r) {
        int pos = r->hasParam("pos") ? r->getParam("pos")->value().toInt() : -1;
        if (pos < 0 || pos >= MAX_PRESETS) return r->send(400, "text/plain", "pos=0..127\n");
        Cmd c;
        int st = 0;
        String msg;
        if (r->method() == HTTP_GET) {
          c.kind = C_PREAD;
          c.a = pos;
          if (!bridgeRun(c, 8000, st, msg) || st < 0) return r->send(503, "text/plain", msg + "\n");
          lock();
          uint8_t *blob = xferBlob;
          size_t len = xferLen;
          xferBlob = nullptr;
          xferLen = 0;
          String name = S.presets[pos];
          unlock();
          if (!blob) return r->send(500, "text/plain", "no blob\n");
          AsyncResponseStream *res = r->beginResponseStream("application/octet-stream", len + 64);
          res->addHeader("X-Preset-Name", name);
          res->write(blob, len);
          free(blob);
          return r->send(res);
        }
        if (r->method() != HTTP_POST) return r->send(405, "text/plain", "GET or POST\n");
        if (!r->_tempObject) return r->send(400, "text/plain", "no blob in the body\n");
        lock();
        free(xferBlob);
        xferBlob = (uint8_t *)r->_tempObject;
        xferLen = r->contentLength();
        r->_tempObject = nullptr;
        unlock();
        c.kind = C_PWRITE;
        c.a = pos;
        strlcpy(c.expect, r->hasParam("expect") ? r->getParam("expect")->value().c_str() : "", sizeof c.expect);
        strlcpy(c.name, r->hasParam("name") ? r->getParam("name")->value().c_str() : "", sizeof c.name);
        bool got = bridgeRun(c, 15000, st, msg);
        r->send(got && st >= 0 ? 200 : 409, "text/plain", msg + "\n");
      },
      nullptr,
      [](AsyncWebServerRequest *r, uint8_t *data, size_t len, size_t index, size_t total) {
        if (total > store::MAX_BLOB) return;
        if (!index) r->_tempObject = malloc(total);
        if (r->_tempObject && index + len <= total) memcpy((uint8_t *)r->_tempObject + index, data, len);
      });
  // POST /api/preview?pos=N with a preset blob as the body: loads preset N if it isn't loaded, then
  // replaces its edit buffer with the blob (op 21). Nothing is saved; selecting another preset drops it.
  server.on(
      "/api/preview", HTTP_POST,
      [](AsyncWebServerRequest *r) {
        if (!r->_tempObject) return r->send(400, "text/plain", "no blob in the body (or over the size limit)\n");
        Cmd c;
        c.kind = C_PREVIEW;
        c.a = r->hasParam("pos") ? r->getParam("pos")->value().toInt() : 13;
        lock();
        free(xferBlob);
        xferBlob = (uint8_t *)r->_tempObject;
        xferLen = r->contentLength();
        r->_tempObject = nullptr;
        unlock();
        int st = 0;
        String msg;
        bool got = bridgeRun(c, 15000, st, msg);
        r->send(got && st >= 0 ? 200 : 409, "text/plain", msg + "\n");
      },
      nullptr,
      [](AsyncWebServerRequest *r, uint8_t *data, size_t len, size_t index, size_t total) {
        if (total > store::MAX_BLOB) return;
        if (!index) r->_tempObject = malloc(total);
        if (r->_tempObject && index + len <= total) memcpy((uint8_t *)r->_tempObject + index, data, len);
      });
  // IRs: GET /api/irs lists them. POST /api/irs?slot=N&name=X&expect=<name now, or empty>
  // [&force=1] with 8192 bytes of float32 samples (48 kHz, little-endian) as the body imports one;
  // POST /api/irs/delete?slot=N&expect=X[&force=1] deletes one. Slots count from 1 here, as on
  // the Stomp. Without force, replacing or deleting an IR that a stored preset uses is refused.
  // (registered before /api/irs, which would also match this path)
  server.on("/api/irs/delete", HTTP_POST, [](AsyncWebServerRequest *r) {
    Cmd c;
    c.kind = C_IRDEL;
    c.a = (r->hasParam("slot") ? r->getParam("slot")->value().toInt() : 0) - 1;
    c.b = r->hasParam("force") && r->getParam("force")->value() == "1" ? 1 : 0;
    strlcpy(c.expect, r->hasParam("expect") ? r->getParam("expect")->value().c_str() : "", sizeof c.expect);
    int st;
    String msg;
    bool got = bridgeRun(c, 60000, st, msg);
    r->send(got && st >= 0 ? 200 : 409, "text/plain", (got ? msg : String("timed out")) + "\n");
  });
  server.on("/api/irs", HTTP_GET, [](AsyncWebServerRequest *r) { r->send(200, "application/json", irsJson(r->hasParam("refresh"))); });
  server.on(
      "/api/irs", HTTP_POST,
      [](AsyncWebServerRequest *r) {
        if (!r->_tempObject || r->contentLength() != store::IR_BYTES)
          return r->send(400, "text/plain", "the body must be 8192 bytes: 2048 float32 samples\n");
        Cmd c;
        c.kind = C_IRPUT;
        c.a = (r->hasParam("slot") ? r->getParam("slot")->value().toInt() : 0) - 1;
        c.b = r->hasParam("force") && r->getParam("force")->value() == "1" ? 1 : 0;
        strlcpy(c.name, r->hasParam("name") ? r->getParam("name")->value().c_str() : "", sizeof c.name);
        strlcpy(c.expect, r->hasParam("expect") ? r->getParam("expect")->value().c_str() : "", sizeof c.expect);
        lock();
        free(xferBlob);
        xferBlob = (uint8_t *)r->_tempObject;
        xferLen = r->contentLength();
        r->_tempObject = nullptr;
        unlock();
        int st;
        String msg;
        bool got = bridgeRun(c, 60000, st, msg);
        r->send(got && st >= 0 ? 200 : 409, "text/plain", (got ? msg : String("timed out")) + "\n");
      },
      nullptr,
      [](AsyncWebServerRequest *r, uint8_t *data, size_t len, size_t index, size_t total) {
        if (total != store::IR_BYTES) return;
        if (!index) r->_tempObject = malloc(total);
        if (r->_tempObject && index + len <= total) memcpy((uint8_t *)r->_tempObject + index, data, len);
      });
  // The undo log, newest first.
  // POST /api/mcp on=0|1: turn the MCP endpoint off or on (kept across restarts).
  server.on("/api/mcp", HTTP_POST, [](AsyncWebServerRequest *r) {
    if (!r->hasParam("on", true)) return r->send(400, "text/plain", "missing on\n");
    bool on = r->getParam("on", true)->value() == "1";
    mcpSetEnabled(on);
    logf("MCP turned %s", on ? "on" : "off");
    r->send(200, "text/plain", on ? "MCP on\n" : "MCP off\n");
    wsBroadcast(statusJson());
  });
  server.on("/api/undo", HTTP_GET, [](AsyncWebServerRequest *r) { r->send(200, "application/json", undoJson()); });
  // Global settings: the writable ones (store's table) with their current values.
  server.on("/api/globals", HTTP_GET, [](AsyncWebServerRequest *r) { r->send(200, "application/json", globalsJson()); });

  // Model catalog: built on the PC from the local HX Edit install (tools/make_catalog.py).
  server.on("/catalog.json", HTTP_GET, [](AsyncWebServerRequest *r) {
    if (!LittleFS.exists(CATALOG)) return r->send(404, "text/plain", "no catalog");
    AsyncWebServerResponse *res = r->beginResponse(LittleFS, CATALOG, "application/json");
    res->addHeader("Content-Encoding", "gzip");
    res->addHeader("Cache-Control", "no-cache");
    r->send(res);
  });
  server.on(
      "/catalog", HTTP_POST,
      [](AsyncWebServerRequest *r) {
        bool ok = LittleFS.exists(CATALOG);
        r->send(ok ? 200 : 500, "text/plain", ok ? "catalog stored\n" : "catalog upload failed\n");
        wsBroadcast(statusJson());
      },
      [](AsyncWebServerRequest *, const String &, size_t index, uint8_t *data, size_t len, bool final) {
        if (!index) uploadFile = LittleFS.open("/catalog.tmp", "w");
        if (uploadFile) uploadFile.write(data, len);
        if (final && uploadFile) {
          uploadFile.close();
          LittleFS.remove(CATALOG);
          LittleFS.rename("/catalog.tmp", CATALOG);
          logf("catalog stored: %u bytes", (unsigned)(index + len));
        }
      });

  server.on(
      "/models", HTTP_POST,
      [](AsyncWebServerRequest *r) {
        models::begin();
        r->send(models::ready() ? 200 : 500, "text/plain",
                models::ready() ? String(models::count()) + " models stored\n" : String("model table upload failed\n"));
      },
      [](AsyncWebServerRequest *, const String &, size_t index, uint8_t *data, size_t len, bool final) {
        if (!index) uploadFile = LittleFS.open("/models.tmp", "w");
        if (uploadFile) uploadFile.write(data, len);
        if (final && uploadFile) {
          uploadFile.close();
          LittleFS.remove(models::PATH);
          LittleFS.rename("/models.tmp", models::PATH);
        }
      });
  // POST /wifi: any of ssid, pass (home Wi-Fi; an empty ssid forgets it), host, apssid, appass.
  // Fields left out keep their value; a field that fails its check rejects the whole form.
  server.on("/wifi", HTTP_POST, [](AsyncWebServerRequest *r) {
    struct F {
      const char *key, *label;
      bool (*ok)(const String &);
    } fs[] = {{"ssid", "Wi-Fi name (up to 32 characters)", net::validSsid},
              {"pass", "Wi-Fi password (up to 63 characters)", net::validPass},
              {"host", "Hostname (1-32 of a-z, 0-9, -)", net::validHost},
              {"apssid", "Access point name (1-32 characters)", net::validApSsid},
              {"appass", "Access point password (8-63 characters)", net::validApPass}};
    for (auto &f : fs)
      if (r->hasParam(f.key, true) && !f.ok(r->getParam(f.key, true)->value()))
        return r->send(400, "text/plain", String("Not saved: ") + f.label + "\n");
    Preferences p;
    p.begin("hx", false);
    for (auto &f : fs)
      if (r->hasParam(f.key, true)) p.putString(f.key, r->getParam(f.key, true)->value());
    p.end();
    r->send(200, "text/plain", "Saved. Restarting; reconnect and reload in 15 s.\n");
    restartAt = millis() + 800;
  });

  // Over-the-air update: curl.exe -F firmware=@firmware.bin http://hx-bridge.local/update
  server.on(
      "/update", HTTP_POST,
      [](AsyncWebServerRequest *r) {
        // OK only when this request's upload was written in full and Update.end() accepted it. A request
        // whose file part never arrived or was cut short used to read as "no error" and restart into the
        // old firmware.
        if (otaWritten) {
          char m[64];
          snprintf(m, sizeof m, "OK, wrote %u bytes, restarting\n", (unsigned)otaWritten);
          r->send(200, "text/plain", m);
          restartAt = millis() + 800;
        } else {
          String m = "update failed: ";
          m += otaError.length() ? otaError : String("no complete firmware file received (field name firmware)");
          r->send(500, "text/plain", m + "\n");
        }
        otaWritten = 0;
        otaError = "";
      },
      [](AsyncWebServerRequest *, const String &, size_t index, uint8_t *data, size_t len, bool final) {
        if (!index) {
          logf("OTA update starting");
          otaWritten = 0;
          otaError = "";
          if (Update.isRunning()) Update.abort();
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) otaError = String("begin: ") + Update.errorString();
        }
        if (Update.isRunning() && Update.write(data, len) != len && !otaError.length())
          otaError = String("write: ") + Update.errorString();
        if (final && Update.isRunning()) {
          if (!otaError.length() && Update.end(true)) otaWritten = index + len;
          else {
            if (!otaError.length()) otaError = String("end: ") + Update.errorString();
            Update.abort();
          }
        }
        if (final) {
          if (otaWritten) logf("OTA update written: %u bytes", (unsigned)otaWritten);
          else logf("OTA update failed: %s", otaError.c_str());
        }
      });

  server.onNotFound([](AsyncWebServerRequest *r) { r->send(404, "text/plain", "not found"); });
  mcpBegin(server);
  server.begin();
}

void webLoop() {
  static uint32_t lastClean = 0, lastStatus = 0;
  if (millis() - lastClean > 1000) {
    lastClean = millis();
    ws.cleanupClients();
  }
  if (millis() - lastStatus > 10000) {  // keeps Wi-Fi info and uptime fresh on the page
    lastStatus = millis();
    wsBroadcast(statusJson());
  }
  if (restartAt && (int32_t)(millis() - restartAt) >= 0) {
    bridgeShutdown(1500);  // close the Stomp's sessions first, or it may ignore us after the restart
    logf("restarting");
    delay(100);
    ESP.restart();
  }
}

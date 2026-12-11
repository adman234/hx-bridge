#include "web.h"

#include <ArduinoJson.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>

#include "bridge.h"
#include "index_html.h"
#include "log.h"
#include "state.h"

using namespace st;

static AsyncWebServer server(80);
static AsyncWebSocket ws("/ws");
static uint32_t restartAt = 0;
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
  d["catalog"] = LittleFS.exists(CATALOG);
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
  for (int i = 0; i < S.nblocks; i++) {
    const Block &b = S.blocks[i];
    JsonObject o = bl.add<JsonObject>();
    o["s"] = b.slot;
    o["m"] = b.model;
    o["on"] = b.on;
    o["b"] = b.pathB;
    o["np"] = b.np;
    JsonArray v = o["v"].to<JsonArray>();
    for (int k = 0; k < b.n; k++) {
      if (b.p[k].t == V_BOOL) v.add(b.p[k].v != 0);
      else if (b.p[k].t == V_INT) v.add((long)b.p[k].v);
      else v.add(b.p[k].v);
    }
  }
  unlock();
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

  ws.onEvent(onWsEvent);
  server.addHandler(&ws);

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *r) {
    AsyncWebServerResponse *res = r->beginResponse(200, "text/html", (const uint8_t *)INDEX_HTML, strlen(INDEX_HTML));
    r->send(res);
  });
  server.on("/log", HTTP_GET, [](AsyncWebServerRequest *r) { r->send(200, "text/plain", logText()); });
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
    reqId = reqId + 1;
    if (!bridgeCommand(c)) { reqDone = reqId; return r->send(503, "text/plain", "queue full\n"); }
    r->send(200, "text/plain", String(reqId) + "\n");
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
  server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest *r) {
    String s = "{\"status\":" + statusJson() + ",\"presets\":" + presetsJson() + ",\"preset\":" + presetJson() + "}";
    r->send(200, "application/json", s);
  });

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

  server.on("/wifi", HTTP_POST, [](AsyncWebServerRequest *r) {
    Preferences p;
    p.begin("hx", false);
    p.putString("ssid", r->hasParam("ssid", true) ? r->getParam("ssid", true)->value() : "");
    p.putString("pass", r->hasParam("pass", true) ? r->getParam("pass", true)->value() : "");
    p.end();
    r->send(200, "text/plain", "Saved. Restarting; reconnect and reload in 15 s.\n");
    restartAt = millis() + 800;
  });

  // Over-the-air update: curl.exe -F firmware=@firmware.bin http://hx-bridge.local/update
  server.on(
      "/update", HTTP_POST,
      [](AsyncWebServerRequest *r) {
        bool ok = !Update.hasError();
        r->send(ok ? 200 : 500, "text/plain", ok ? "OK, restarting\n" : "update failed\n");
        if (ok) restartAt = millis() + 800;
      },
      [](AsyncWebServerRequest *, const String &, size_t index, uint8_t *data, size_t len, bool final) {
        if (!index) {
          logf("OTA update starting");
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) logf("OTA begin failed: %s", Update.errorString());
        }
        if (Update.isRunning() && Update.write(data, len) != len) logf("OTA write failed: %s", Update.errorString());
        if (final) {
          if (Update.end(true)) logf("OTA update written: %u bytes", (unsigned)(index + len));
          else logf("OTA update failed: %s", Update.errorString());
        }
      });

  server.onNotFound([](AsyncWebServerRequest *r) { r->send(404, "text/plain", "not found"); });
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

// The ESP32's side of platform.h: Wi-Fi status, Wi-Fi settings and over-the-air updates.
// (The Windows build has windows/src/platform_win.cpp instead.)
#include <ESPAsyncWebServer.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>

#include "bridge.h"
#include "log.h"
#include "net.h"
#include "platform.h"

static uint32_t restartAt = 0;
static size_t otaWritten = 0;  // bytes of a finished, accepted /update upload (0 = none)
static String otaError;        // why the last /update upload failed

void platformStatus(JsonDocument &d) {
  d["plat"] = "esp32";
  d["sta"] = WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String();
  d["ip"] = WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String();
  d["rssi"] = WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0;
  d["host"] = netHost();
  d["apssid"] = netApSsid();
  d["ap"] = netApOn();
}

void platformRoutes(AsyncWebServer &server) {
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
}

void platformLoop() {
  if (restartAt && (int32_t)(millis() - restartAt) >= 0) {
    bridgeShutdown(1500);  // close the Stomp's sessions first, or it may ignore us after the restart
    logf("restarting");
    delay(100);
    ESP.restart();
  }
}

// ---------------------------------------------------------------- task watchdog
// The default watchdog resets the chip after 5 s. The Stomp then sees a USB reset with its channels
// still open, and in about half of the cases it answers nothing until it is replugged (tested
// 2026-12-24: no close, endpoint, interface or configuration reset wakes it). So a hung task gets
// 15 s to come back, and then the bridge task closes the channels before it restarts. Only if that
// doesn't happen either (the bridge task itself hangs) does the chip reset the hard way, after 30 s.
static const uint32_t WDT_S = 5;
static volatile uint32_t wdtHits = 0, wdtLast = 0;

extern "C" void IRAM_ATTR esp_task_wdt_isr_user_handler(void) {
  uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
  wdtHits = wdtHits && now - wdtLast < WDT_S * 1600 ? wdtHits + 1 : 1;
  wdtLast = now;
  if (wdtHits >= 6) abort();
}

uint32_t hungSeconds() {
  return wdtHits && (uint32_t)(esp_timer_get_time() / 1000) - wdtLast < WDT_S * 1600 ? wdtHits * WDT_S : 0;
}

void watchdogBegin() { esp_task_wdt_init(WDT_S, false); }

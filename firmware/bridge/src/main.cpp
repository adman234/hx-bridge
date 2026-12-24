// HX Stomp bridge, milestone 1.
//
// The XIAO ESP32-S3 is the USB host for the HX Stomp XL (full speed, vendor interface) and
// serves a phone web page that follows the Stomp live over a WebSocket: preset list and
// select, snapshots, the signal chain with block on/off, and parameter knobs.
//
// Wi-Fi: joins the home Wi-Fi and answers at http://<host>.local/ (default hx-bridge). Its own
// access point (default "HX-Bridge", password hxbridge, http://192.168.4.1/) comes on only when
// there is no home Wi-Fi to join or it can't be joined.

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WiFi.h>

#include "bridge.h"
#include "log.h"
#include "crumb.h"
#include "web.h"

// Network settings, in Preferences namespace "hx" (the flash site writes the same keys into the NVS
// partition, so a fresh board comes up configured): ssid/pass = home Wi-Fi, host = mDNS name
// (<host>.local), apssid/appass = the fallback access point. See net.h for the defaults.
#include "net.h"

static net::Settings cfg;
static bool apOn = false;
static uint32_t staLostAt = 0, staUpAt = 0;

static void startAp() {
  if (apOn) return;
  WiFi.mode(cfg.ssid.length() ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAP(cfg.apSsid.c_str(), cfg.apPass.c_str());
  apOn = true;
  logf("access point \"%s\" on: http://%s/", cfg.apSsid.c_str(), WiFi.softAPIP().toString().c_str());
}

static void stopAp() {
  if (!apOn) return;
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apOn = false;
  logf("access point off (home Wi-Fi is up)");
}

bool netApOn() { return apOn; }
const char *netHost() { return cfg.host.c_str(); }
const char *netApSsid() { return cfg.apSsid.c_str(); }

void setup() {
  Serial.begin(115200);
  logInit();
  logf("HX bridge %s %s", __DATE__, __TIME__);
  logf("reset reason %d; last breadcrumb: %s", (int)esp_reset_reason(), crumbText());
  watchdogBegin();

  cfg = net::load();
  WiFi.setHostname(cfg.host.c_str());
  WiFi.setSleep(false);  // lower latency for knob drags
  if (cfg.ssid.length()) {
    WiFi.mode(WIFI_STA);
    // By default it joins the first access point it hears; with several, take the strongest. A bad
    // pick lasted until the next restart: pings over 100 ms and a web page that hardly answered.
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    WiFi.begin(cfg.ssid.c_str(), cfg.pass.c_str());
    logf("joining home Wi-Fi \"%s\"", cfg.ssid.c_str());
    staLostAt = millis();
  } else {
    startAp();  // nothing to join: the access point is the only way in
  }
  MDNS.begin(cfg.host.c_str());
  MDNS.addService("http", "tcp", 80);

  webBegin();
  bridgeBegin();
}

void loop() {
  webLoop();
  static bool wasUp = false;
  bool up = WiFi.status() == WL_CONNECTED;
  uint32_t now = millis();
  if (up != wasUp) {
    wasUp = up;
    if (up) {
      staUpAt = now;
      logf("home Wi-Fi connected: http://%s.local/  (%s), access point %s, channel %d, %d dBm", cfg.host.c_str(), WiFi.localIP().toString().c_str(),
           WiFi.BSSIDstr().c_str(), (int)WiFi.channel(), (int)WiFi.RSSI());
    } else {
      staLostAt = now;
      logf("home Wi-Fi disconnected");
    }
  }
  // The access point comes on when the home Wi-Fi can't be joined for 20 s, and goes off again
  // once home Wi-Fi has been up for a minute and nobody is connected to the access point.
  if (cfg.ssid.length()) {
    if (!up && !apOn && now - staLostAt > 20000) startAp();
    if (up && apOn && now - staUpAt > 60000 && WiFi.softAPgetStationNum() == 0) stopAp();
  }
  delay(5);
}

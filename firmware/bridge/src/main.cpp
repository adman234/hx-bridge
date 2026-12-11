// HX Stomp bridge, milestone 1.
//
// The XIAO ESP32-S3 is the USB host for the HX Stomp XL (full speed, vendor interface) and
// serves a phone web page that follows the Stomp live over a WebSocket: preset list and
// select, snapshots, the signal chain with block on/off, and parameter knobs.
//
// Wi-Fi: its own access point "HX-Bridge" (password hxbridge, http://192.168.4.1/) is always
// on; it also joins the home Wi-Fi saved from the page and answers at http://hx-bridge.local/.

#include <Arduino.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>

#include "bridge.h"
#include "log.h"
#include "crumb.h"
#include "web.h"

static const char *AP_SSID = "HX-Bridge";
static const char *AP_PASS = "hxbridge";
static const char *HOSTNAME = "hx-bridge";

void setup() {
  Serial.begin(115200);
  logInit();
  logf("HX bridge %s %s", __DATE__, __TIME__);
  logf("reset reason %d; last breadcrumb: %s", (int)esp_reset_reason(), crumbText());

  Preferences prefs;  // same namespace and keys as fs-test, so the saved home Wi-Fi carries over
  prefs.begin("hx", true);
  String ssid = prefs.getString("ssid", ""), pass = prefs.getString("pass", "");
  prefs.end();
  WiFi.mode(WIFI_AP_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.softAP(AP_SSID, AP_PASS);
  WiFi.setSleep(false);  // lower latency for knob drags
  logf("Wi-Fi \"%s\" up, http://%s/", AP_SSID, WiFi.softAPIP().toString().c_str());
  if (ssid.length()) {
    WiFi.begin(ssid.c_str(), pass.c_str());
    logf("joining home Wi-Fi \"%s\"", ssid.c_str());
  }
  MDNS.begin(HOSTNAME);
  MDNS.addService("http", "tcp", 80);

  webBegin();
  bridgeBegin();
}

void loop() {
  webLoop();
  static bool wasUp = false;
  bool up = WiFi.status() == WL_CONNECTED;
  if (up != wasUp) {
    wasUp = up;
    if (up) logf("home Wi-Fi connected: http://%s.local/  (%s)", HOSTNAME, WiFi.localIP().toString().c_str());
    else logf("home Wi-Fi disconnected");
  }
  delay(5);
}

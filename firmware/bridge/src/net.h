#pragma once
// Network settings (Preferences namespace "hx"). The flash site writes the same keys into the NVS
// partition before the first boot; the device page changes them later.
#include <Arduino.h>
#include <Preferences.h>

namespace net {

static const char *DEF_HOST = "hx-bridge";
static const char *DEF_AP_SSID = "HX-Bridge";
static const char *DEF_AP_PASS = "hxbridge";

struct Settings {
  String ssid, pass, host, apSsid, apPass;
};

// mDNS / DHCP name: 1-32 of a-z, 0-9 and '-', not starting or ending with '-'.
inline bool validHost(const String &h) {
  if (h.length() < 1 || h.length() > 32 || h[0] == '-' || h[h.length() - 1] == '-') return false;
  for (char c : h)
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
  return true;
}
inline bool validApSsid(const String &s) { return s.length() >= 1 && s.length() <= 32; }
inline bool validApPass(const String &s) { return s.length() >= 8 && s.length() <= 63; }  // WPA2
inline bool validSsid(const String &s) { return s.length() <= 32; }                         // empty = none
inline bool validPass(const String &s) { return s.length() <= 63; }

// Stored values that fail these checks fall back to the defaults, so a bad value can't lock the
// device out of its own access point.
inline Settings load() {
  Preferences p;
  p.begin("hx", true);
  Settings s{p.getString("ssid", ""), p.getString("pass", ""), p.getString("host", DEF_HOST), p.getString("apssid", DEF_AP_SSID),
             p.getString("appass", DEF_AP_PASS)};
  p.end();
  if (!validHost(s.host)) s.host = DEF_HOST;
  if (!validApSsid(s.apSsid)) s.apSsid = DEF_AP_SSID;
  if (!validApPass(s.apPass)) s.apPass = DEF_AP_PASS;
  return s;
}

}  // namespace net

// main.cpp
bool netApOn();
const char *netHost();
const char *netApSsid();

// The Windows side of platform.h, plus settings, access checks and the Start with Windows switch.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <iphlpapi.h>
#include <tlhelp32.h>

#include <atomic>
#include <mutex>
#include <string>

#include <ESPAsyncWebServer.h>
#include <Preferences.h>

#include "bridge.h"
#include "claude_setup.h"
#include "instance.h"
#include "log.h"
#include "platform.h"
#include "platform_win.h"
#include "web.h"

namespace win {

static const int DEFAULT_PORT = 8099;
static int gPortOverride = 0;
static std::atomic<bool> gRestart{false};
static std::mutex setMux;

int portOverride() { return gPortOverride; }
void setPortOverride(int p) { gPortOverride = p; }

static std::string randomToken() {
  uint8_t b[16];
  BCryptGenRandom(nullptr, b, sizeof b, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
  char s[33];
  for (int i = 0; i < 16; i++) snprintf(s + 2 * i, 3, "%02x", b[i]);
  return s;
}

Listen listen() {
  std::lock_guard<std::mutex> l(setMux);
  Preferences p;
  p.begin("win", false);
  Listen L;
  L.port = gPortOverride ? gPortOverride : (int)p.getUInt("port", DEFAULT_PORT);
  if (L.port < 1 || L.port > 65535) L.port = DEFAULT_PORT;
  L.lan = p.getBool("lan", false);
  L.token = p.getString("token", "").c_str();
  if (L.token.size() < 16) {
    L.token = randomToken();
    p.putString("token", L.token.c_str());
  }
  return L;
}

void setLan(bool on) {
  {
    std::lock_guard<std::mutex> l(setMux);
    Preferences p;
    p.begin("win", false);
    p.putBool("lan", on);
  }
  gRestart = true;
}

void newToken() {
  std::lock_guard<std::mutex> l(setMux);
  Preferences p;
  p.begin("win", false);
  p.putString("token", randomToken().c_str());
}

bool restartPending() { return gRestart; }
void clearRestartPending() { gRestart = false; }

bool autoRelease() {
  Preferences p;
  p.begin("win", true);
  return p.getBool("autorel", true);
}
void setAutoRelease(bool on) {
  Preferences p;
  p.begin("win", false);
  p.putBool("autorel", on);
}

std::string lanAddress() {
  // The address of the interface Windows would use for the internet (or any route): the one other
  // devices on the home network see.
  DWORD idx = 0;
  sockaddr_in dst{};
  dst.sin_family = AF_INET;
  dst.sin_addr.s_addr = htonl(0x08080808);
  if (GetBestInterfaceEx((sockaddr *)&dst, &idx) != NO_ERROR) idx = 0;
  ULONG len = 16 * 1024;
  std::string best, any;
  for (int tries = 0; tries < 3; tries++) {
    std::string buf(len, '\0');
    auto *aa = (IP_ADAPTER_ADDRESSES *)&buf[0];
    ULONG r = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr, aa, &len);
    if (r == ERROR_BUFFER_OVERFLOW) continue;
    if (r != NO_ERROR) return "";
    for (auto *a = aa; a; a = a->Next) {
      if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
      for (auto *u = a->FirstUnicastAddress; u; u = u->Next) {
        char s[INET_ADDRSTRLEN] = "";
        inet_ntop(AF_INET, &((sockaddr_in *)u->Address.lpSockaddr)->sin_addr, s, sizeof s);
        if (!strncmp(s, "169.254.", 8)) continue;
        if (a->IfIndex == idx && best.empty()) best = s;
        if (any.empty()) any = s;
      }
    }
    break;
  }
  return best.empty() ? any : best;
}

std::string localUrl() { return "http://127.0.0.1:" + std::to_string(listen().port) + "/"; }

std::string lanUrl() {
  Listen L = listen();
  std::string ip = lanAddress();
  if (!L.lan || ip.empty()) return "";
  return "http://" + ip + ":" + std::to_string(L.port) + "/?t=" + L.token;
}

// ---------------------------------------------------------------- access checks

static bool isIpv4(const std::string &h) {
  int parts = 0, digits = 0;
  for (char c : h) {
    if (c == '.') {
      if (!digits) return false;
      parts++;
      digits = 0;
    } else if (c >= '0' && c <= '9') {
      if (++digits > 3) return false;
    } else {
      return false;
    }
  }
  return parts == 3 && digits;
}

static std::string lower(std::string s) {
  for (auto &c : s) c = (char)tolower((unsigned char)c);
  return s;
}

static std::string computerName(COMPUTER_NAME_FORMAT f) {
  char b[256];
  DWORD n = sizeof b;
  return GetComputerNameExA(f, b, &n) ? lower(b) : "";
}

// Only names that can't be an attacker's DNS name pointing at this PC (DNS rebinding): localhost,
// IP literals and this computer's own names.
static bool allowedHost(const char *hostHeader) {
  std::string h = lower(hostHeader);
  if (!h.empty() && h[0] == '[') return h.find(']') != std::string::npos;  // IPv6 literal
  size_t colon = h.find(':');
  if (colon != std::string::npos) h = h.substr(0, colon);
  if (h == "localhost" || isIpv4(h)) return true;
  static const std::string name = computerName(ComputerNameDnsHostname), fqdn = computerName(ComputerNameDnsFullyQualified);
  return !name.empty() && (h == name || h == name + ".local" || h == fqdn);
}

static bool loopback(const char *remote) {
  if (!remote) return false;
  return !strncmp(remote, "127.", 4) || !strcmp(remote, "::1") || !strncmp(remote, "::ffff:127.", 11);
}

static bool sameToken(const std::string &a, const std::string &b) {
  if (a.size() != b.size() || a.empty()) return false;
  unsigned char d = 0;
  for (size_t i = 0; i < a.size(); i++) d |= (unsigned char)(a[i] ^ b[i]);
  return d == 0;
}

static std::string cookieValue(const char *cookies, const char *name) {
  if (!cookies) return "";
  std::string c = cookies, k = std::string(name) + "=";
  size_t p = 0;
  while ((p = c.find(k, p)) != std::string::npos) {
    if (p == 0 || c[p - 1] == ' ' || c[p - 1] == ';') {
      size_t e = c.find(';', p);
      return c.substr(p + k.size(), e == std::string::npos ? std::string::npos : e - p - k.size());
    }
    p += k.size();
  }
  return "";
}

static std::string queryValue(const char *q, const char *name) {
  if (!q) return "";
  std::string s = std::string("&") + q, k = std::string("&") + name + "=";
  size_t p = s.find(k);
  if (p == std::string::npos) return "";
  size_t e = s.find('&', p + 1);
  return s.substr(p + k.size(), e == std::string::npos ? std::string::npos : e - p - k.size());
}

int checkAccess(const Access &a, std::string &why, bool &setCookie) {
  setCookie = false;
  if (!a.host || !allowedHost(a.host)) {
    why = "This bridge only answers to its IP address, localhost or this computer's name.\n";
    return 403;
  }
  // Browsers say where a request comes from: a page on another site may not use the bridge.
  if (a.origin && _stricmp(a.origin, (std::string("http://") + a.host).c_str()) != 0) {
    why = "Requests from other web pages are refused.\n";
    return 403;
  }
  if (a.secFetchSite && !strcmp(a.secFetchSite, "cross-site")) {
    why = "Requests from other web pages are refused.\n";
    return 403;
  }
  if (loopback(a.remote)) return 0;  // programs on this PC
  Listen L = listen();
  if (!L.lan) {
    why = "LAN access is off.\n";
    return 403;
  }
  std::string auth = a.authorization ? a.authorization : "";
  if (!_strnicmp(auth.c_str(), "Bearer ", 7) && sameToken(auth.substr(7), L.token)) return 0;
  if (sameToken(cookieValue(a.cookie, "hxt"), L.token)) return 0;
  if (sameToken(queryValue(a.query, "t"), L.token)) {
    setCookie = true;
    return 0;
  }
  why =
      "<!doctype html><meta name=viewport content=\"width=device-width\"><title>HX Bridge</title>"
      "<body style=\"font:16px system-ui;margin:2em;background:#111;color:#ddd\"><h2>HX Bridge needs its access link</h2>"
      "<p>On the PC, open the bridge's page (HX Bridge, Open editor page), then Settings, This PC. Open the LAN link shown there "
      "on this device once; it is remembered after that.</p><p>MCP clients send the token as <code>Authorization: Bearer "
      "&lt;token&gt;</code>.</p>";
  return 401;
}

// ---------------------------------------------------------------- HX Edit, Start with Windows

bool hxEditRunning() {
  static uint32_t at = 0;
  static bool last = false;
  static std::mutex m;
  std::lock_guard<std::mutex> l(m);
  if (at && millis() - at < 1000) return last;
  at = millis();
  last = false;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return false;
  PROCESSENTRY32W pe{sizeof pe};
  for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
    if (!_wcsicmp(pe.szExeFile, L"HX Edit.exe")) {
      last = true;
      break;
    }
  CloseHandle(snap);
  return last;
}

static const wchar_t *RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t *RUN_VALUE = L"HX Bridge";

bool autostart() {
  DWORD n = 0;
  return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ, nullptr, nullptr, &n) == ERROR_SUCCESS;
}

bool setAutostart(bool on, std::string &message) {
  if (!on) {
    RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE);
    return true;
  }
  std::wstring exe = claude::install(message);  // Windows starts the installed copy, not the download
  if (exe.empty()) return false;
  std::wstring cmd = L"\"" + exe + L"\" --background" + inst::selectArgs;
  return !RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
}

}  // namespace win

// ---------------------------------------------------------------- platform.h

void platformStatus(JsonDocument &d) {
  win::Listen L = win::listen();
  d["plat"] = "win";
  d["port"] = L.port;
  d["lan"] = L.lan;
  if (L.lan) {  // every page that gets this status is on this PC or already has the token
    d["ip"] = win::lanAddress();
    d["lanurl"] = win::lanUrl();
    d["token"] = L.token;
  }
  d["present"] = usbh::present();
  d["busy"] = usbh::busy();
  d["released"] = usbh::released();
  d["hxedit"] = win::hxEditRunning();
  d["autorel"] = win::autoRelease();
  d["autostart"] = win::autostart();
  d["data"] = win::dataDir();
  std::wstring exe = claude::installedPath();
  if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
    wchar_t own[MAX_PATH];
    GetModuleFileNameW(nullptr, own, MAX_PATH);
    exe = own;
  }
  d["exe"] = win::narrow(exe);
}

static bool postFlag(AsyncWebServerRequest *r, const char *k, bool &v) {
  if (!r->hasParam(k, true)) return false;
  v = r->getParam(k, true)->value() == "1";
  return true;
}

void platformRoutes(AsyncWebServer &server) {
  // POST /api/usb action=release|take: hand the Stomp to HX Edit, or take it back.
  server.on("/api/usb", HTTP_POST, [](AsyncWebServerRequest *r) {
    String act = r->hasParam("action", true) ? r->getParam("action", true)->value() : String();
    if (act == "release") {
      usbh::requestRelease();
      r->send(200, "text/plain", "Released: HX Edit can use the Stomp now.\n");
    } else if (act == "take") {
      usbh::takeBack();
      r->send(200, "text/plain", "Taking the Stomp back.\n");
    } else {
      return r->send(400, "text/plain", "action=release|take\n");
    }
    wsBroadcast(statusJson());
  });
  // POST /api/pc: lan=0|1 (LAN access; the server restarts on the new address), newtoken=1,
  // autostart=0|1 (keep running, start with Windows), autorel=0|1 (hand the Stomp to HX Edit when it starts).
  server.on("/api/pc", HTTP_POST, [](AsyncWebServerRequest *r) {
    bool v;
    String msg;
    if (postFlag(r, "autostart", v)) {
      std::string why;
      if (!win::setAutostart(v, why)) return r->send(500, "text/plain", String(why) + "\n");
      msg += v ? "Keeps running and starts with Windows.\n" : "Runs only while something uses it.\n";
    }
    if (postFlag(r, "autorel", v)) {
      win::setAutoRelease(v);
      msg += v ? "Hands the Stomp to HX Edit when it starts.\n" : "Keeps the Stomp when HX Edit starts.\n";
    }
    if (postFlag(r, "newtoken", v) && v) {
      win::newToken();
      msg += "New access link made; other devices need the new one.\n";
    }
    if (postFlag(r, "lan", v)) {
      win::setLan(v);
      logf("LAN access turned %s", v ? "on" : "off");
      msg += v ? "LAN access on.\n" : "LAN access off: only this PC can use the bridge.\n";
    }
    if (!msg.length()) return r->send(400, "text/plain", "lan, newtoken, autostart or autorel\n");
    r->send(200, "text/plain", msg);
    wsBroadcast(statusJson());
  });
}

void platformLoop() {
  // LAN access changed: listen on the new address (pages reconnect by themselves).
  if (win::restartPending()) {
    win::clearRestartPending();
    delay(300);  // let the response that asked for it go out
    webServerStart();
  }
  // HX Edit starting or quitting, the Stomp being taken by another program: tell the pages, and
  // hand the Stomp over when HX Edit starts (and take it back when it quits) if that is turned on.
  static bool lastHx = false, lastBusy = false, lastRel = false, lastPresent = false, autoReleased = false;
  static uint32_t lastCheck = 0;
  if (millis() - lastCheck < 500) return;
  lastCheck = millis();
  bool hx = win::hxEditRunning(), busy = usbh::busy(), rel = usbh::released(), present = usbh::present();
  if (hx != lastHx && win::autoRelease()) {
    if (hx && !rel) {
      logf("HX Edit started: handing it the Stomp");
      usbh::requestRelease();
      autoReleased = true;
    } else if (!hx && autoReleased) {
      logf("HX Edit quit: taking the Stomp back");
      usbh::takeBack();
      autoReleased = false;
    }
  }
  if (hx != lastHx || busy != lastBusy || rel != lastRel || present != lastPresent) wsBroadcast(statusJson());
  lastHx = hx, lastBusy = busy, lastRel = rel, lastPresent = present;
}

#include "update.h"

#include <windows.h>
#include <winhttp.h>

#include <ArduinoJson.h>

#include <mutex>
#include <thread>

#include "log.h"
#include "platform_win.h"

#ifndef HX_VERSION
#define HX_VERSION "dev"
#endif
#ifndef HX_UPDATE_URL  // tests build with their own server
#define HX_UPDATE_URL "https://api.github.com/repos/adman234/hx-bridge/releases?per_page=50"
#endif

namespace update {

static std::mutex mux;
static Status now;

Status status() {
  std::lock_guard<std::mutex> l(mux);
  return now;
}

static bool parse(const std::string &v, int (&n)[3], bool &pre) {
  int len = 0;
  if (sscanf_s(v.c_str(), "%d.%d.%d%n", &n[0], &n[1], &n[2], &len) != 3) return false;
  pre = v[len] == '-';
  return pre || !v[len];
}

bool newer(const std::string &a, const std::string &b) {
  int x[3], y[3];
  bool px, py;
  if (!parse(a, x, px)) return false;
  if (!parse(b, y, py)) return true;  // a development build
  for (int i = 0; i < 3; i++)
    if (x[i] != y[i]) return x[i] > y[i];
  return py && !px;  // 1.0.0 comes after 1.0.0-rc1
}

static bool get(std::string &body) {
  std::wstring url = win::widen(HX_UPDATE_URL);
  wchar_t host[256] = L"", path[1024] = L"";
  URL_COMPONENTS u{sizeof u};
  u.lpszHostName = host;
  u.dwHostNameLength = 256;
  u.lpszUrlPath = path;
  u.dwUrlPathLength = 1024;
  if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u)) return false;
  bool ok = false;
  HINTERNET s = WinHttpOpen(L"hx-bridge", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
  HINTERNET c = s ? WinHttpConnect(s, host, u.nPort, 0) : nullptr;
  HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, nullptr, nullptr, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : nullptr;
  if (r) {
    WinHttpSetTimeouts(r, 10000, 10000, 10000, 15000);
    DWORD code = 0, n = sizeof code;
    ok = WinHttpSendRequest(r, L"Accept: application/vnd.github+json", (DWORD)-1, nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr) &&
         WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &code, &n, nullptr) && code == 200;
    char buf[16384];
    while (ok && (ok = WinHttpReadData(r, buf, sizeof buf, &n)) && n && body.size() < 4 * 1024 * 1024) body.append(buf, n);
    if (!ok) logf("update: the check failed (HTTP %lu, error %lu)", code, GetLastError());
  }
  for (HINTERNET h : {r, c, s})
    if (h) WinHttpCloseHandle(h);
  return ok;
}

static Status ask() {
  std::string body, best;
  if (!get(body)) return {State::Failed, ""};
  JsonDocument filter, d;
  for (const char *k : {"tag_name", "draft", "prerelease"}) filter[0][k] = true;
  if (deserializeJson(d, body, DeserializationOption::Filter(filter))) return {State::Failed, ""};
  for (JsonObjectConst r : d.as<JsonArrayConst>()) {
    std::string tag = r["tag_name"] | "";
    if ((r["draft"] | false) || (r["prerelease"] | false) || tag.compare(0, 5, "win-v")) continue;
    int n[3];
    bool pre;
    std::string v = tag.substr(5);
    if (parse(v, n, pre) && !pre && (best.empty() || newer(v, best))) best = v;
  }
  if (best.empty()) return {State::NoRelease, ""};
  return {newer(best, HX_VERSION) ? State::Available : State::UpToDate, best};
}

void check() {
  {
    std::lock_guard<std::mutex> l(mux);
    if (now.state == State::Checking) return;
    now.state = State::Checking;
  }
  std::thread([] {
    Status s = ask();
    if (s.state == State::Available) logf("update: version %s is available", s.version.c_str());
    std::lock_guard<std::mutex> l(mux);
    now = s;
  }).detach();
}

std::string pageUrl() { return "https://github.com/adman234/hx-bridge/releases/tag/win-v" + status().version; }

}  // namespace update

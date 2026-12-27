// hx-bridge.exe --stdio: what Claude starts. An MCP server on stdin/stdout that passes each message on
// to the bridge's /mcp and starts the bridge first if it isn't running.
//
// It never writes to the log file (the bridge owns it) and never sends a message twice: a tool call
// may have changed the Stomp even if its answer got lost.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <ArduinoJson.h>

#include <string>

#include "instance.h"
#include "platform_win.h"

static HWND gServer = nullptr;
static int gPort = 0;

static bool attach() {
  HWND h = inst::findServer();
  if (h && h == gServer && gPort) return true;
  gServer = nullptr;
  gPort = 0;
  DWORD_PTR port = 0;
  if (!inst::ask(h, inst::MSG_CLIENT, GetCurrentProcessId(), port) || !port) return false;
  gServer = h;
  gPort = (int)port;
  return true;
}

static bool ensureBridge() {
  if (attach()) return true;
  // Up to 25 s: a bridge that is just quitting has to finish first, and a new one may import names.
  ULONGLONG t0 = GetTickCount64(), launched = 0;
  while (GetTickCount64() - t0 < 25000) {
    if (!inst::findServer() && (!launched || GetTickCount64() - launched > 8000)) {
      launched = GetTickCount64();
      inst::launchBackground();
    }
    Sleep(150);
    if (attach()) return true;
  }
  return false;
}

static void waitForStomp() {  // a bridge that has just started needs a few seconds to read the Stomp
  for (int i = 0; i < 100; i++) {
    DWORD_PTR live = 0;
    if (!inst::ask(gServer, inst::MSG_LIVE, 0, live) || live != inst::CONNECTING) return;
    Sleep(100);
  }
}

// POST /mcp. Returns the HTTP status, 0 if the bridge could not be reached (nothing was sent), or -1
// if the connection broke after sending.
static int post(const std::string &body, std::string &reply) {
  SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (s == INVALID_SOCKET) return 0;
  DWORD timeout = 120000;
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof timeout);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((u_short)gPort);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(s, (sockaddr *)&a, sizeof a)) {
    closesocket(s);
    return 0;
  }
  std::string req = "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(gPort) +
                    "\r\nContent-Type: application/json\r\nAccept: application/json\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) +
                    "\r\n\r\n" + body;
  bool ok = true;
  for (size_t p = 0; ok && p < req.size();) {
    int n = send(s, req.data() + p, (int)(req.size() - p), 0);
    if (n <= 0) ok = false;
    else p += n;
  }
  std::string in;
  char buf[16384];
  int n = 0;
  while (ok && (n = recv(s, buf, sizeof buf, 0)) > 0) in.append(buf, n);
  closesocket(s);
  size_t he = in.find("\r\n\r\n");
  if (!ok || he == std::string::npos || in.compare(0, 7, "HTTP/1.")) return -1;
  size_t cl = in.find("Content-Length: ");
  reply = in.substr(he + 4);
  if (cl != std::string::npos && cl < he && reply.size() < (size_t)atoll(in.c_str() + cl + 16)) return -1;
  return atoi(in.c_str() + 9);
}

static void writeLine(std::string s) {
  s += '\n';
  HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
  for (size_t p = 0; p < s.size();) {
    DWORD n = 0;
    if (!WriteFile(out, s.data() + p, (DWORD)(s.size() - p), &n, nullptr) || !n) ExitProcess(0);  // Claude is gone
    p += n;
  }
}

static void handleLine(const std::string &line) {
  JsonDocument in;
  bool parsed = !deserializeJson(in, line);
  JsonVariantConst id = in["id"];
  auto fail = [&](int code, const std::string &msg) {
    if (parsed && id.isNull()) return;  // a notification gets no answer
    JsonDocument d;
    d["jsonrpc"] = "2.0";
    d["id"] = id;
    d["error"]["code"] = code;
    d["error"]["message"] = msg;
    std::string s;
    serializeJson(d, s);
    writeLine(s);
  };
  if (!parsed) return fail(-32700, "parse error");

  std::string reply;
  int status = 0;
  for (int tries = 0; !status && tries < 2; tries++) {
    if (!ensureBridge()) break;
    if (in["method"] == "tools/call") waitForStomp();
    status = post(line, reply);
    if (!status) gServer = nullptr;  // it quit in between: start it again
  }
  if (!status)
    return fail(-32000, "HX Bridge could not start. Open HX Bridge on the PC to see why (another program may be using its port).");
  if (status < 0) return fail(-32000, "HX Bridge stopped before it answered. Check the Stomp's state (get_preset) before trying again.");
  if (status == 202) return;
  if (status != 200) return fail(-32000, reply.empty() ? "HX Bridge refused the request" : reply);
  writeLine(reply);
}

int runStdio() {
  WSADATA wd;
  WSAStartup(MAKEWORD(2, 2), &wd);
  HANDLE inp = GetStdHandle(STD_INPUT_HANDLE);
  std::string buf;
  char chunk[8192];
  for (DWORD n = 0; ReadFile(inp, chunk, sizeof chunk, &n, nullptr) && n;) {
    buf.append(chunk, n);
    for (size_t e; (e = buf.find('\n')) != std::string::npos;) {
      std::string line = buf.substr(0, e);
      buf.erase(0, e + 1);
      if (line.find_first_not_of(" \t\r") != std::string::npos) handleLine(line);
    }
  }
  return 0;
}

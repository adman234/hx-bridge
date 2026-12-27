// The ESPAsyncWebServer API (compat/ESPAsyncWebServer.h) on civetweb: HTTP requests and the /ws
// WebSocket, with the access checks from platform_win.cpp in front of both.
#include <civetweb.h>
#include <windows.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "ESPAsyncWebServer.h"
#include "log.h"
#include "platform_win.h"

struct WebConn {
  mg_connection *mc;
  String url;
  uint32_t method = 0;
  std::string body;
  std::vector<AsyncWebParameter> params;
  struct Part {
    String name, filename;
    std::string data;
  };
  std::vector<Part> files;
  bool setCookie = false;
};

static AsyncWebServer *gServer = nullptr;
static mg_context *gCtx = nullptr;
static std::mutex ctxMux;
static const size_t MAX_BODY = 8 * 1024 * 1024;

// ---------------------------------------------------------------- helpers

static std::string urlDecode(const std::string &s, bool form) {
  std::string o;
  for (size_t i = 0; i < s.size(); i++) {
    char c = s[i];
    if (c == '+' && form) o += ' ';
    else if (c == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
      o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
      i += 2;
    } else o += c;
  }
  return o;
}

static void parseForm(const std::string &q, bool post, std::vector<AsyncWebParameter> &out) {
  size_t p = 0;
  while (p <= q.size()) {
    size_t amp = q.find('&', p);
    if (amp == std::string::npos) amp = q.size();
    std::string kv = q.substr(p, amp - p);
    if (!kv.empty()) {
      size_t eq = kv.find('=');
      std::string k = urlDecode(kv.substr(0, eq), true), v = eq == std::string::npos ? "" : urlDecode(kv.substr(eq + 1), true);
      out.emplace_back(String(k), String(v), post);
    }
    p = amp + 1;
  }
}

static std::string headerParam(const std::string &h, const char *key) {
  std::string k = std::string(key) + "=";
  size_t p = 0;
  while ((p = h.find(k, p)) != std::string::npos) {
    if (p == 0 || h[p - 1] == ' ' || h[p - 1] == ';') break;
    p += k.size();
  }
  if (p == std::string::npos) return {};
  p += k.size();
  if (p < h.size() && h[p] == '"') {
    size_t e = h.find('"', p + 1);
    return h.substr(p + 1, e == std::string::npos ? std::string::npos : e - p - 1);
  }
  size_t e = h.find(';', p);
  return h.substr(p, e == std::string::npos ? std::string::npos : e - p);
}

static void parseMultipart(WebConn &c, const std::string &contentType) {
  std::string b = headerParam(contentType, "boundary");
  if (b.empty()) return;
  std::string delim = "--" + b;
  const std::string &s = c.body;
  size_t p = s.find(delim);
  while (p != std::string::npos) {
    p += delim.size();
    if (s.compare(p, 2, "--") == 0) break;
    if (s.compare(p, 2, "\r\n") == 0) p += 2;
    size_t he = s.find("\r\n\r\n", p);
    if (he == std::string::npos) break;
    std::string headers = s.substr(p, he - p);
    size_t de = s.find("\r\n" + delim, he + 4);
    if (de == std::string::npos) break;
    std::string data = s.substr(he + 4, de - he - 4);
    std::string disp;
    size_t hp = 0;
    while (hp < headers.size()) {
      size_t le = headers.find("\r\n", hp);
      std::string line = headers.substr(hp, le == std::string::npos ? std::string::npos : le - hp);
      if (_strnicmp(line.c_str(), "content-disposition:", 20) == 0) disp = line.substr(20);
      if (le == std::string::npos) break;
      hp = le + 2;
    }
    std::string name = headerParam(disp, "name"), file = headerParam(disp, "filename");
    if (disp.find("filename=") != std::string::npos) c.files.push_back({String(name), String(file), data});
    else c.params.emplace_back(String(name), String(data), true);
    p = de + 2;
  }
}

static void writeResponse(WebConn *c, int code, const String &type, const std::string &body,
                          const std::vector<std::pair<String, String>> &headers) {
  std::string h = "HTTP/1.1 " + std::to_string(code) + " " + mg_get_response_code_text(c->mc, code) + "\r\n";
  if (type.length()) h += std::string("Content-Type: ") + type.c_str() + "\r\n";
  h += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  h += "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n";
  bool cacheSet = false;
  for (auto &kv : headers) {
    if (kv.first.equalsIgnoreCase("Cache-Control")) cacheSet = true;
    h += std::string(kv.first.c_str()) + ": " + kv.second.c_str() + "\r\n";
  }
  if (cacheSet) {  // the handler's own Cache-Control wins
    size_t p = h.find("Cache-Control: no-store\r\n");
    h.erase(p, 25);
  }
  if (c->setCookie)
    h += "Set-Cookie: hxt=" + win::listen().token + "; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict\r\n";
  h += "\r\n";
  mg_write(c->mc, h.data(), h.size());
  if (c->method != HTTP_HEAD && !body.empty()) mg_write(c->mc, body.data(), body.size());
}

static void sendSimple(mg_connection *mc, int code, const char *type, const std::string &body) {
  WebConn c;
  c.mc = mc;
  writeResponse(&c, code, type, body, {});
}

static uint32_t methodOf(const char *m) {
  if (!strcmp(m, "GET")) return HTTP_GET;
  if (!strcmp(m, "POST")) return HTTP_POST;
  if (!strcmp(m, "DELETE")) return HTTP_DELETE;
  if (!strcmp(m, "PUT")) return HTTP_PUT;
  if (!strcmp(m, "PATCH")) return HTTP_PATCH;
  if (!strcmp(m, "HEAD")) return HTTP_HEAD;
  if (!strcmp(m, "OPTIONS")) return HTTP_OPTIONS;
  return 0;
}

static int checkConn(const mg_connection *mc, std::string &why, bool &setCookie) {
  const mg_request_info *ri = mg_get_request_info(mc);
  win::Access a{mg_get_header(mc, "Host"),          mg_get_header(mc, "Origin"), ri->remote_addr,
                mg_get_header(mc, "Authorization"), mg_get_header(mc, "Cookie"), ri->query_string,
                mg_get_header(mc, "Sec-Fetch-Site")};
  return win::checkAccess(a, why, setCookie);
}

// ---------------------------------------------------------------- requests

static int onRequest(mg_connection *mc) {
  const mg_request_info *ri = mg_get_request_info(mc);
  const char *up = mg_get_header(mc, "Upgrade");
  if (up && !_stricmp(up, "websocket")) return 0;  // the WebSocket handler checks access itself

  std::string why;
  bool setCookie = false;
  int refuse = checkConn(mc, why, setCookie);
  if (refuse) {
    sendSimple(mc, refuse, refuse == 401 ? "text/html; charset=utf-8" : "text/plain", why);
    return refuse;
  }
  WebConn c;
  c.mc = mc;
  c.url = ri->local_uri ? ri->local_uri : "/";
  c.method = methodOf(ri->request_method);
  c.setCookie = setCookie;
  if (setCookie && c.method == HTTP_GET && c.url == "/") {  // the access link: keep the token, drop it from the address bar
    WebConn r;
    r.mc = mc;
    r.setCookie = true;
    writeResponse(&r, 302, "text/plain", "", {{"Location", "/"}});
    return 302;
  }
  if (ri->content_length > (long long)MAX_BODY) {
    sendSimple(mc, 413, "text/plain", "body too large\n");
    return 413;
  }
  if (ri->content_length > 0) c.body.reserve((size_t)ri->content_length);
  char buf[16384];
  for (int n; (n = mg_read(mc, buf, sizeof buf)) > 0;) {
    c.body.append(buf, n);
    if (c.body.size() > MAX_BODY) {
      sendSimple(mc, 413, "text/plain", "body too large\n");
      return 413;
    }
  }
  if (ri->query_string) parseForm(ri->query_string, false, c.params);
  const char *ct = mg_get_header(mc, "Content-Type");
  std::string ctype = ct ? ct : "";
  bool form = false;
  if (!_strnicmp(ctype.c_str(), "application/x-www-form-urlencoded", 33)) {
    parseForm(c.body, true, c.params);
    form = true;
  } else if (!_strnicmp(ctype.c_str(), "multipart/form-data", 19)) {
    parseMultipart(c, ctype);
    form = true;
  }

  AsyncWebServerRequest req(&c);
  AsyncWebHandler *h = nullptr;
  for (AsyncWebHandler *x : gServer->handlers_)
    if (x->canHandle(&req)) {
      h = x;
      break;
    }
  if (!h) {
    if (gServer->notFound_) gServer->notFound_(&req);
  } else {
    for (auto &f : c.files) h->handleUpload(&req, f.filename, 0, (uint8_t *)f.data.data(), f.data.size(), true);
    if (!form && !c.body.empty()) h->handleBody(&req, (uint8_t *)c.body.data(), c.body.size(), 0, c.body.size());
    h->handleRequest(&req);
  }
  if (!req.sent()) req.send(500, "text/plain", "no response\n");
  return 200;
}

// ---------------------------------------------------------------- AsyncWebServerRequest

const String &AsyncWebServerRequest::url() const { return c_->url; }
WebRequestMethodComposite AsyncWebServerRequest::method() const { return c_->method; }
size_t AsyncWebServerRequest::contentLength() const { return c_->body.size(); }

bool AsyncWebServerRequest::hasParam(const String &name, bool post, bool file) const { return getParam(name, post, file) != nullptr; }

const AsyncWebParameter *AsyncWebServerRequest::getParam(const String &name, bool post, bool file) const {
  for (auto &p : c_->params)
    if (p.isPost() == post && p.isFile() == file && p.name() == name) return &p;
  return nullptr;
}

bool AsyncWebServerRequest::hasHeader(const char *name) const { return mg_get_header(c_->mc, name) != nullptr; }
String AsyncWebServerRequest::header(const char *name) const { return String(mg_get_header(c_->mc, name)); }

void AsyncWebServerRequest::send(int code, const String &type, const String &content) {
  if (sent_) return;
  sent_ = true;
  writeResponse(c_, code, type.length() ? type : String(content.length() ? "text/plain" : ""), content.std(), {});
}

void AsyncWebServerRequest::send(AsyncWebServerResponse *r) {
  if (!sent_) {
    sent_ = true;
    writeResponse(c_, r->code, r->type, r->body, r->headers);
  }
  delete r;
}

AsyncWebServerResponse *AsyncWebServerRequest::beginResponse(int code, const String &type, const uint8_t *data, size_t len) {
  auto *r = new AsyncWebServerResponse;
  r->code = code;
  r->type = type;
  r->body.assign((const char *)data, len);
  return r;
}

AsyncWebServerResponse *AsyncWebServerRequest::beginResponse(int code, const String &type, const String &content) {
  return beginResponse(code, type, (const uint8_t *)content.c_str(), content.length());
}

AsyncWebServerResponse *AsyncWebServerRequest::beginResponse(FS &fs, const String &path, const String &type) {
  auto *r = new AsyncWebServerResponse;
  r->type = type;
  File f = fs.open(path.c_str(), "r");
  if (!f) {
    r->code = 404;
    r->type = "text/plain";
    r->body = "not found\n";
    return r;
  }
  r->body.resize(f.size());
  r->body.resize(f.read((uint8_t *)&r->body[0], r->body.size()));
  return r;
}

AsyncResponseStream *AsyncWebServerRequest::beginResponseStream(const String &type, size_t cap) {
  auto *r = new AsyncResponseStream;
  r->type = type;
  r->body.reserve(cap);
  return r;
}

size_t AsyncResponseStream::printf(const char *fmt, ...) {
  char b[512];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  if (n < 0) return 0;
  body.append(b, std::min<size_t>(n, sizeof b - 1));
  return n;
}

bool AsyncCallbackWebHandler::canHandle(AsyncWebServerRequest *r) const {
  if (!(m_ & r->method())) return false;
  const String &u = r->url();
  // as ESPAsyncWebServer: the exact path, or anything below it
  return u == uri_ || u.startsWith(uri_ + "/");
}

// ---------------------------------------------------------------- WebSocket

static std::mutex wsMux;
static std::vector<AsyncWebSocketClient *> wsClients;
static std::atomic<uint32_t> wsNextId{1};

static void wsWrite(mg_connection *mc, const String &msg) {
  mg_lock_connection(mc);
  mg_websocket_write(mc, MG_WEBSOCKET_OPCODE_TEXT, msg.c_str(), msg.length());
  mg_unlock_connection(mc);
}

void AsyncWebSocketClient::text(const String &msg) { wsWrite((mg_connection *)conn_, msg); }

bool webPagesOpen() {
  std::lock_guard<std::mutex> l(wsMux);
  return !wsClients.empty();
}

size_t AsyncWebSocket::count() const {
  std::lock_guard<std::mutex> l(wsMux);
  return wsClients.size();
}

void AsyncWebSocket::textAll(const String &msg) {
  std::lock_guard<std::mutex> l(wsMux);
  for (auto *c : wsClients) wsWrite((mg_connection *)c->conn(), msg);
}

static int wsConnect(const mg_connection *mc, void *) {
  std::string why;
  bool setCookie = false;
  int refuse = checkConn(mc, why, setCookie);
  if (refuse) logf("web: WebSocket refused (%d): %s", refuse, why.c_str());
  return refuse ? 1 : 0;
}

static void wsReady(mg_connection *mc, void *) {
  AsyncWebSocket *ws = gServer->ws_;
  auto *client = new AsyncWebSocketClient(ws, mc, wsNextId++);
  mg_set_user_connection_data(mc, client);
  {
    std::lock_guard<std::mutex> l(wsMux);
    wsClients.push_back(client);
  }
  // The full state follows; a broadcast that gets in first is a full snapshot too.
  if (ws->handler_) ws->handler_(ws, client, WS_EVT_CONNECT, nullptr, nullptr, 0);
}

static int wsData(mg_connection *mc, int bits, char *data, size_t len, void *) {
  int op = bits & 0x0F;
  if (op == MG_WEBSOCKET_OPCODE_CONNECTION_CLOSE) return 0;
  auto *client = (AsyncWebSocketClient *)mg_get_user_connection_data(mc);
  AsyncWebSocket *ws = gServer->ws_;
  if (client && ws->handler_ && (op == MG_WEBSOCKET_OPCODE_TEXT || op == MG_WEBSOCKET_OPCODE_BINARY)) {
    AwsFrameInfo info{};
    info.final = (bits & 0x80) ? 1 : 0;
    info.opcode = info.message_opcode = (uint8_t)op;
    info.len = len;
    ws->handler_(ws, client, WS_EVT_DATA, &info, (uint8_t *)data, len);
  }
  return 1;
}

static void wsClose(const mg_connection *mc, void *) {
  auto *client = (AsyncWebSocketClient *)mg_get_user_connection_data(mc);
  if (!client) return;
  {
    std::lock_guard<std::mutex> l(wsMux);
    wsClients.erase(std::remove(wsClients.begin(), wsClients.end(), client), wsClients.end());
  }
  AsyncWebSocket *ws = gServer->ws_;
  if (ws->handler_) ws->handler_(ws, client, WS_EVT_DISCONNECT, nullptr, nullptr, 0);
  delete client;
}

// ---------------------------------------------------------------- AsyncWebServer

AsyncCallbackWebHandler &AsyncWebServer::on(const char *uri, WebRequestMethodComposite m, ArRequestHandlerFunction fn,
                                            ArUploadHandlerFunction up, ArBodyHandlerFunction body) {
  auto *h = new AsyncCallbackWebHandler(uri, m, fn, up, body);
  handlers_.push_back(h);
  return *h;
}

AsyncWebHandler &AsyncWebServer::addHandler(AsyncWebHandler *h) {
  if (auto *ws = dynamic_cast<AsyncWebSocket *>(h)) ws_ = ws;
  else handlers_.push_back(h);
  return *h;
}

static int onLog(const mg_connection *, const char *message) {
  logf("web: %s", message);
  return 1;
}

void AsyncWebServer::begin() {
  gServer = this;
  mg_init_library(0);
  webServerStart();
}

void AsyncWebServer::end() { webServerStop(); }

void webServerStop() {
  std::lock_guard<std::mutex> l(ctxMux);
  if (gCtx) mg_stop(gCtx);
  gCtx = nullptr;
}

void webServerStart() {
  webServerStop();
  std::lock_guard<std::mutex> l(ctxMux);
  win::Listen L = win::listen();
  std::string ports = (L.lan ? "0.0.0.0:" : "127.0.0.1:") + std::to_string(L.port);
  const char *opts[] = {"listening_ports", ports.c_str(), "num_threads", "24", "request_timeout_ms", "120000", "enable_keep_alive", "no",
                        "websocket_timeout_ms", "30000", "enable_websocket_ping_pong", "yes", nullptr};
  mg_callbacks cb{};
  cb.begin_request = onRequest;
  cb.log_message = onLog;
  gCtx = mg_start(&cb, nullptr, opts);
  if (!gCtx) {
    logf("web: could not listen on %s (is another HX Bridge running, or the port taken?)", ports.c_str());
    return;
  }
  if (gServer && gServer->ws_)
    mg_set_websocket_handler(gCtx, gServer->ws_->url().c_str(), wsConnect, wsReady, wsData, wsClose, nullptr);
  logf("web: listening on %s%s", ports.c_str(), L.lan ? " (LAN access on; other computers need the token)" : "");
}

bool webServerRunning() {
  std::lock_guard<std::mutex> l(ctxMux);
  return gCtx != nullptr;
}

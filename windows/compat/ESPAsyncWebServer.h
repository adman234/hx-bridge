#pragma once
// The part of ESPAsyncWebServer's API that firmware/bridge/src/web.cpp and mcp.cpp use, served by
// civetweb on Windows (windows/src/webserver.cpp). Requests run on civetweb's worker threads, so a
// handler may block (bridgeRun) the way it does on the ESP32's web task. Bodies are read whole
// before the handlers run: body and upload handlers get one call with everything.
#include <functional>
#include <memory>
#include <vector>

#include "Arduino.h"
#include "LittleFS.h"

enum WebRequestMethod : uint32_t {
  HTTP_GET = 1,
  HTTP_POST = 2,
  HTTP_DELETE = 4,
  HTTP_PUT = 8,
  HTTP_PATCH = 16,
  HTTP_HEAD = 32,
  HTTP_OPTIONS = 64,
  HTTP_ANY = 127,
};
typedef uint32_t WebRequestMethodComposite;

class AsyncWebParameter {
public:
  AsyncWebParameter(const String &n, const String &v, bool post, bool file = false) : n_(n), v_(v), post_(post), file_(file) {}
  const String &name() const { return n_; }
  const String &value() const { return v_; }
  bool isPost() const { return post_; }
  bool isFile() const { return file_; }

private:
  String n_, v_;
  bool post_, file_;
};

class AsyncWebServerResponse {
public:
  virtual ~AsyncWebServerResponse() = default;
  void addHeader(const String &name, const String &value) { headers.push_back({name, value}); }
  int code = 200;
  String type;
  std::string body;
  std::vector<std::pair<String, String>> headers;
};

class AsyncResponseStream : public AsyncWebServerResponse {
public:
  size_t write(uint8_t c) { return body.push_back((char)c), 1; }
  size_t write(const uint8_t *d, size_t n) { return body.append((const char *)d, n), n; }
  size_t print(const String &s) { return body.append(s.c_str(), s.length()), s.length(); }
  size_t printf(const char *fmt, ...);
};

struct WebConn;  // the civetweb connection and what was read from it

class AsyncWebServerRequest {
public:
  explicit AsyncWebServerRequest(WebConn *c) : c_(c) {}
  ~AsyncWebServerRequest() { free(_tempObject); }
  void *_tempObject = nullptr;

  const String &url() const;
  WebRequestMethodComposite method() const;
  size_t contentLength() const;
  bool hasParam(const String &name, bool post = false, bool file = false) const;
  const AsyncWebParameter *getParam(const String &name, bool post = false, bool file = false) const;
  bool hasHeader(const char *name) const;
  String header(const char *name) const;

  void send(int code, const String &type = String(), const String &content = String());
  void send(AsyncWebServerResponse *r);
  AsyncWebServerResponse *beginResponse(int code, const String &type, const uint8_t *data, size_t len);
  AsyncWebServerResponse *beginResponse(int code, const String &type, const String &content);
  AsyncWebServerResponse *beginResponse(FS &fs, const String &path, const String &type);
  AsyncResponseStream *beginResponseStream(const String &type, size_t cap = 1460);

  bool sent() const { return sent_; }
  WebConn *conn() const { return c_; }

private:
  WebConn *c_;
  bool sent_ = false;
};

typedef std::function<void(AsyncWebServerRequest *)> ArRequestHandlerFunction;
typedef std::function<void(AsyncWebServerRequest *, const String &filename, size_t index, uint8_t *data, size_t len, bool final)>
    ArUploadHandlerFunction;
typedef std::function<void(AsyncWebServerRequest *, uint8_t *data, size_t len, size_t index, size_t total)> ArBodyHandlerFunction;

class AsyncWebHandler {
public:
  virtual ~AsyncWebHandler() = default;
  virtual bool canHandle(AsyncWebServerRequest *) const { return false; }
  virtual void handleRequest(AsyncWebServerRequest *) {}
  virtual void handleUpload(AsyncWebServerRequest *, const String &, size_t, uint8_t *, size_t, bool) {}
  virtual void handleBody(AsyncWebServerRequest *, uint8_t *, size_t, size_t, size_t) {}
  virtual bool isRequestHandlerTrivial() const { return true; }
};

class AsyncCallbackWebHandler : public AsyncWebHandler {
public:
  AsyncCallbackWebHandler(const String &uri, WebRequestMethodComposite m, ArRequestHandlerFunction fn, ArUploadHandlerFunction up,
                          ArBodyHandlerFunction body)
      : uri_(uri), m_(m), fn_(fn), up_(up), body_(body) {}
  bool canHandle(AsyncWebServerRequest *r) const override;
  void handleRequest(AsyncWebServerRequest *r) override {
    if (fn_) fn_(r);
  }
  void handleUpload(AsyncWebServerRequest *r, const String &f, size_t i, uint8_t *d, size_t n, bool fin) override {
    if (up_) up_(r, f, i, d, n, fin);
  }
  void handleBody(AsyncWebServerRequest *r, uint8_t *d, size_t n, size_t i, size_t t) override {
    if (body_) body_(r, d, n, i, t);
  }

private:
  String uri_;
  WebRequestMethodComposite m_;
  ArRequestHandlerFunction fn_;
  ArUploadHandlerFunction up_;
  ArBodyHandlerFunction body_;
};

// ---------------------------------------------------------------- WebSocket

enum AwsEventType { WS_EVT_CONNECT, WS_EVT_DISCONNECT, WS_EVT_PONG, WS_EVT_ERROR, WS_EVT_DATA };
enum AwsFrameType { WS_CONTINUATION = 0, WS_TEXT = 1, WS_BINARY = 2, WS_DISCONNECT = 8, WS_PING = 9, WS_PONG = 10 };
struct AwsFrameInfo {
  uint8_t message_opcode;
  uint32_t num;
  uint8_t final;
  uint8_t masked;
  uint8_t opcode;
  uint64_t len;
  uint8_t mask[4];
  uint64_t index;
};

class AsyncWebSocket;
class AsyncWebSocketClient {
public:
  AsyncWebSocketClient(AsyncWebSocket *s, void *conn, uint32_t id) : server_(s), conn_(conn), id_(id) {}
  void text(const String &msg);
  uint32_t id() const { return id_; }
  void *conn() const { return conn_; }

private:
  AsyncWebSocket *server_;
  void *conn_;
  uint32_t id_;
};

typedef std::function<void(AsyncWebSocket *, AsyncWebSocketClient *, AwsEventType, void *, uint8_t *, size_t)> AwsEventHandler;

class AsyncWebSocket : public AsyncWebHandler {
public:
  explicit AsyncWebSocket(const String &url) : url_(url) {}
  void onEvent(AwsEventHandler h) { handler_ = h; }
  size_t count() const;
  void textAll(const String &msg);
  void cleanupClients(uint16_t = 8) {}
  const String &url() const { return url_; }

  // called by the server (windows/src/webserver.cpp)
  AwsEventHandler handler_;

private:
  String url_;
};

// ---------------------------------------------------------------- server

class AsyncWebServer {
public:
  explicit AsyncWebServer(uint16_t port) : port_(port) {}
  AsyncCallbackWebHandler &on(const char *uri, WebRequestMethodComposite m, ArRequestHandlerFunction fn,
                              ArUploadHandlerFunction up = nullptr, ArBodyHandlerFunction body = nullptr);
  AsyncCallbackWebHandler &on(const char *uri, ArRequestHandlerFunction fn) { return on(uri, HTTP_ANY, fn); }
  AsyncWebHandler &addHandler(AsyncWebHandler *h);
  void onNotFound(ArRequestHandlerFunction fn) { notFound_ = fn; }
  // Listens on the address and port in the Windows settings (platform_win.h); the port given to
  // the constructor (80 for the ESP32) is not used.
  void begin();
  void end();

  // used by windows/src/webserver.cpp
  std::vector<AsyncWebHandler *> handlers_;
  ArRequestHandlerFunction notFound_;
  AsyncWebSocket *ws_ = nullptr;

private:
  uint16_t port_;
};

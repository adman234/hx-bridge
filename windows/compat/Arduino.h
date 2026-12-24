#pragma once
// Windows stand-ins for the parts of the Arduino core (and FreeRTOS) that the shared bridge code
// in firmware/bridge/src uses: String, millis/delay, queues, mutexes and tasks, a few ESP calls.
// Only what that code needs; the ESP32 build never sees this folder.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#define __attribute__(x)

using std::max;
using std::min;

// ---------------------------------------------------------------- time

uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
inline void yield() { delay(0); }

// ---------------------------------------------------------------- C string helpers

inline size_t strlcpy(char *dst, const char *src, size_t cap) {
  size_t n = strlen(src);
  if (cap) {
    size_t k = n < cap - 1 ? n : cap - 1;
    memcpy(dst, src, k);
    dst[k] = 0;
  }
  return n;
}
inline size_t strlcat(char *dst, const char *src, size_t cap) {
  size_t d = strnlen(dst, cap);
  if (d == cap) return cap + strlen(src);
  return d + strlcpy(dst + d, src, cap - d);
}
#define strcasecmp _stricmp
#define strncasecmp _strnicmp

// ---------------------------------------------------------------- String

class String {
public:
  String() = default;
  String(const char *s) : s_(s ? s : "") {}
  String(const char *s, size_t n) : s_(s, n) {}
  String(const std::string &s) : s_(s) {}
  String(std::string &&s) : s_(std::move(s)) {}
  explicit String(char c) : s_(1, c) {}
  String(int v, unsigned char base = 10) : s_(num((long long)v, base)) {}
  String(unsigned v, unsigned char base = 10) : s_(num((unsigned long long)v, base)) {}
  String(long v, unsigned char base = 10) : s_(num((long long)v, base)) {}
  String(unsigned long v, unsigned char base = 10) : s_(num((unsigned long long)v, base)) {}
  String(long long v, unsigned char base = 10) : s_(num(v, base)) {}
  String(unsigned long long v, unsigned char base = 10) : s_(num(v, base)) {}
  String(float v, unsigned char decimals = 2) : s_(fix(v, decimals)) {}
  String(double v, unsigned char decimals = 2) : s_(fix(v, decimals)) {}

  String &operator=(const char *s) {
    if (s) s_ = s;
    else s_.clear();
    return *this;
  }

  const char *c_str() const { return s_.c_str(); }
  unsigned length() const { return (unsigned)s_.size(); }
  bool isEmpty() const { return s_.empty(); }
  void reserve(size_t n) { s_.reserve(n); }
  const std::string &std() const { return s_; }

  bool concat(const char *s) {
    if (s) s_ += s;
    return true;
  }
  bool concat(const char *s, size_t n) {
    if (s) s_.append(s, n);
    return true;
  }
  bool concat(const String &s) {
    s_ += s.s_;
    return true;
  }
  bool concat(char c) {
    s_ += c;
    return true;
  }
  String &operator+=(const String &s) { return s_ += s.s_, *this; }
  String &operator+=(const char *s) { return concat(s), *this; }
  String &operator+=(char c) { return s_ += c, *this; }
  String &operator+=(int v) { return s_ += num((long long)v, 10), *this; }
  String &operator+=(unsigned v) { return s_ += num((unsigned long long)v, 10), *this; }
  String &operator+=(long v) { return s_ += num((long long)v, 10), *this; }
  String &operator+=(unsigned long v) { return s_ += num((unsigned long long)v, 10), *this; }
  String &operator+=(float v) { return s_ += fix(v, 2), *this; }
  String &operator+=(double v) { return s_ += fix(v, 2), *this; }

  char operator[](unsigned i) const { return i < s_.size() ? s_[i] : 0; }
  char &operator[](unsigned i) { return s_[i]; }
  char charAt(unsigned i) const { return (*this)[i]; }

  bool operator==(const String &o) const { return s_ == o.s_; }
  bool operator==(const char *o) const { return s_ == (o ? o : ""); }
  bool operator!=(const String &o) const { return s_ != o.s_; }
  bool operator!=(const char *o) const { return !(*this == o); }
  bool operator<(const String &o) const { return s_ < o.s_; }
  bool equals(const String &o) const { return s_ == o.s_; }
  bool equalsIgnoreCase(const String &o) const { return _stricmp(c_str(), o.c_str()) == 0; }
  bool startsWith(const String &p) const { return s_.compare(0, p.s_.size(), p.s_) == 0; }
  bool endsWith(const String &p) const {
    return s_.size() >= p.s_.size() && s_.compare(s_.size() - p.s_.size(), p.s_.size(), p.s_) == 0;
  }

  int indexOf(char c, unsigned from = 0) const { return pos(s_.find(c, from)); }
  int indexOf(const String &t, unsigned from = 0) const { return pos(s_.find(t.s_, from)); }
  int lastIndexOf(char c) const { return pos(s_.rfind(c)); }
  int lastIndexOf(const String &t) const { return pos(s_.rfind(t.s_)); }
  String substring(unsigned from) const { return from < s_.size() ? String(s_.substr(from)) : String(); }
  String substring(unsigned from, unsigned to) const {
    if (from > to) std::swap(from, to);
    if (from >= s_.size()) return String();
    return String(s_.substr(from, std::min<size_t>(to, s_.size()) - from));
  }
  void remove(unsigned from) {
    if (from < s_.size()) s_.erase(from);
  }
  void remove(unsigned from, unsigned n) {
    if (from < s_.size()) s_.erase(from, n);
  }
  void replace(const String &a, const String &b) {
    if (a.s_.empty()) return;
    for (size_t p = 0; (p = s_.find(a.s_, p)) != std::string::npos; p += b.s_.size()) s_.replace(p, a.s_.size(), b.s_);
  }
  void replace(char a, char b) { std::replace(s_.begin(), s_.end(), a, b); }
  void toLowerCase() {
    for (auto &c : s_) c = (char)tolower((unsigned char)c);
  }
  void toUpperCase() {
    for (auto &c : s_) c = (char)toupper((unsigned char)c);
  }
  void trim() {
    size_t a = s_.find_first_not_of(" \t\r\n"), b = s_.find_last_not_of(" \t\r\n");
    s_ = a == std::string::npos ? std::string() : s_.substr(a, b - a + 1);
  }
  long toInt() const { return strtol(c_str(), nullptr, 10); }
  float toFloat() const { return (float)atof(c_str()); }
  double toDouble() const { return atof(c_str()); }

private:
  std::string s_;
  static int pos(size_t p) { return p == std::string::npos ? -1 : (int)p; }
  static std::string num(long long v, unsigned char base) {
    if (base == 10) return std::to_string(v);
    return v < 0 ? "-" + num((unsigned long long)-v, base) : num((unsigned long long)v, base);
  }
  static std::string num(unsigned long long v, unsigned char base) {
    if (base < 2 || base > 36) base = 10;
    std::string r;
    do {
      int d = (int)(v % base);
      r += (char)(d < 10 ? '0' + d : 'a' + d - 10);
      v /= base;
    } while (v);
    return std::string(r.rbegin(), r.rend());
  }
  static std::string fix(double v, unsigned char decimals) {
    char b[64];
    snprintf(b, sizeof b, "%.*f", (int)decimals, v);
    return b;
  }
};

inline String operator+(const String &a, const String &b) {
  String r(a);
  r += b;
  return r;
}
inline String operator+(const String &a, const char *b) {
  String r(a);
  r += b;
  return r;
}
inline String operator+(const char *a, const String &b) {
  String r(a);
  r += b;
  return r;
}
inline String operator+(const String &a, char c) {
  String r(a);
  r += c;
  return r;
}
inline String operator+(const String &a, int v) { return a + String(v); }
inline String operator+(const String &a, unsigned v) { return a + String(v); }
inline String operator+(const String &a, long v) { return a + String(v); }
inline String operator+(const String &a, unsigned long v) { return a + String(v); }
inline String operator+(const String &a, float v) { return a + String(v); }
inline String operator+(const String &a, double v) { return a + String(v); }
inline bool operator==(const char *a, const String &b) { return b == a; }

// ---------------------------------------------------------------- Serial and ESP

// Serial: log.cpp sends every log line here; the Windows build appends them to hx-bridge.log in the
// data folder (and to the console when there is one).
struct SerialStub {
  void begin(unsigned long) {}
  void println(const char *line);
  void println(const String &s) { println(s.c_str()); }
};
extern SerialStub Serial;

struct EspStub {
  void restart();  // the Windows build starts itself again
  uint32_t getFreeHeap() { return 0; }
};
extern EspStub ESP;

// ---------------------------------------------------------------- FreeRTOS

typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef unsigned UBaseType_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define portMAX_DELAY 0xFFFFFFFFu
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))

struct RtosSem;
struct RtosQueue;
typedef RtosSem *SemaphoreHandle_t;
typedef RtosQueue *QueueHandle_t;
typedef void *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);

SemaphoreHandle_t xSemaphoreCreateMutex();
SemaphoreHandle_t xSemaphoreCreateBinary();
BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks);
BaseType_t xSemaphoreGive(SemaphoreHandle_t s);
QueueHandle_t xQueueCreate(UBaseType_t length, UBaseType_t itemSize);
BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t ticks);
BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t ticks);
BaseType_t xQueueReset(QueueHandle_t q);
BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *name, uint32_t stack, void *arg, UBaseType_t prio,
                                   TaskHandle_t *handle, BaseType_t core);

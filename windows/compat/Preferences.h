#pragma once
// Preferences (ESP32 NVS) on Windows: one settings file, %APPDATA%\hx-bridge\settings.ini, with
// "namespace.key=value" lines. Writes go to the file at once.
#include "Arduino.h"

class Preferences {
public:
  bool begin(const char *ns, bool readOnly = false);
  void end() {}
  String getString(const char *key, const String &def = String());
  size_t putString(const char *key, const String &v);
  bool getBool(const char *key, bool def = false);
  size_t putBool(const char *key, bool v);
  int32_t getInt(const char *key, int32_t def = 0);
  size_t putInt(const char *key, int32_t v);
  uint32_t getUInt(const char *key, uint32_t def = 0);
  size_t putUInt(const char *key, uint32_t v);
  bool isKey(const char *key);
  bool remove(const char *key);

private:
  String ns_;
  bool ro_ = false;
};

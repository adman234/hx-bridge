#pragma once
// LittleFS on Windows: the same paths ("/undo/00000012.bin", "/models.tsv") under the data folder,
// %APPDATA%\hx-bridge (see platform_win.h). Only the calls the shared code makes.
#include <memory>
#include <vector>

#include "Arduino.h"

class File {
public:
  File() = default;
  explicit operator bool() const { return (bool)d_; }
  size_t read(uint8_t *buf, size_t n);
  int read();
  size_t write(const uint8_t *buf, size_t n);
  size_t write(uint8_t c) { return write(&c, 1); }
  bool seek(uint32_t pos);
  size_t size() const;
  size_t position() const;
  int available();
  const char *name() const;
  bool isDirectory() const;
  File openNextFile();
  void close() { d_.reset(); }

  struct Data;
  explicit File(std::shared_ptr<Data> d) : d_(std::move(d)) {}

private:
  std::shared_ptr<Data> d_;
};

class FS {
public:
  bool begin(bool formatOnFail = false);
  File open(const char *path, const char *mode = "r");
  File open(const String &path, const char *mode = "r") { return open(path.c_str(), mode); }
  bool exists(const char *path);
  bool exists(const String &path) { return exists(path.c_str()); }
  bool remove(const char *path);
  bool remove(const String &path) { return remove(path.c_str()); }
  bool rename(const char *from, const char *to);
  bool mkdir(const char *path);
  size_t totalBytes();
  size_t usedBytes();
};

extern FS LittleFS;

// The full Windows path of a LittleFS path (UTF-8).
std::string fsPath(const char *path);

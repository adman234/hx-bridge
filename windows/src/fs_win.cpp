// LittleFS, Preferences and the log file on Windows, all in the data folder (%APPDATA%\hx-bridge).
#include <windows.h>

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "LittleFS.h"
#include "Preferences.h"
#include "platform_win.h"

FS LittleFS;

namespace win {

static std::string gDataDir;

const std::string &dataDir() { return gDataDir; }
void setDataDir(const std::string &dir) {
  gDataDir = dir;
  while (!gDataDir.empty() && (gDataDir.back() == '\\' || gDataDir.back() == '/')) gDataDir.pop_back();
  CreateDirectoryW(widen(gDataDir).c_str(), nullptr);
}

std::wstring widen(const std::string &s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
  return w;
}

std::string narrow(const std::wstring &w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
  return s;
}

}  // namespace win

std::string fsPath(const char *path) {
  std::string p = win::dataDir();
  if (!path || !*path || *path != '/') p += '\\';
  for (const char *c = path; c && *c; c++) p += *c == '/' ? '\\' : *c;
  while (p.size() > win::dataDir().size() + 1 && p.back() == '\\') p.pop_back();
  return p;
}

// ---------------------------------------------------------------- File

struct File::Data {
  FILE *fp = nullptr;
  std::string name;  // base name, as LittleFS reports it
  bool dir = false;
  std::string fsDir;  // directory: its LittleFS path
  std::vector<std::string> entries;
  size_t next = 0;
  ~Data() {
    if (fp) fclose(fp);
  }
};

static std::string baseName(const char *path) {
  const char *s = strrchr(path, '/');
  return s ? s + 1 : path;
}

size_t File::read(uint8_t *buf, size_t n) { return d_ && d_->fp ? fread(buf, 1, n, d_->fp) : 0; }
int File::read() {
  uint8_t c;
  return read(&c, 1) == 1 ? c : -1;
}
size_t File::write(const uint8_t *buf, size_t n) { return d_ && d_->fp ? fwrite(buf, 1, n, d_->fp) : 0; }
bool File::seek(uint32_t pos) { return d_ && d_->fp && fseek(d_->fp, (long)pos, SEEK_SET) == 0; }
size_t File::position() const { return d_ && d_->fp ? (size_t)ftell(d_->fp) : 0; }
size_t File::size() const {
  if (!d_ || !d_->fp) return 0;
  long cur = ftell(d_->fp);
  fseek(d_->fp, 0, SEEK_END);
  long n = ftell(d_->fp);
  fseek(d_->fp, cur, SEEK_SET);
  return (size_t)n;
}
int File::available() { return (int)(size() - position()); }
const char *File::name() const { return d_ ? d_->name.c_str() : ""; }
bool File::isDirectory() const { return d_ && d_->dir; }

File File::openNextFile() {
  if (!d_ || !d_->dir) return File();
  while (d_->next < d_->entries.size()) {
    std::string p = d_->fsDir + "/" + d_->entries[d_->next++];
    File f = LittleFS.open(p.c_str(), "r");
    if (f) return f;
  }
  return File();
}

// ---------------------------------------------------------------- FS

bool FS::begin(bool) { return !win::dataDir().empty(); }

File FS::open(const char *path, const char *mode) {
  std::wstring wp = win::widen(fsPath(path));
  DWORD attr = GetFileAttributesW(wp.c_str());
  auto d = std::make_shared<File::Data>();
  d->name = baseName(path);
  if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
    d->dir = true;
    d->fsDir = path;
    while (d->fsDir.size() > 1 && d->fsDir.back() == '/') d->fsDir.pop_back();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((wp + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
      do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) d->entries.push_back(win::narrow(fd.cFileName));
      } while (FindNextFileW(h, &fd));
      FindClose(h);
    }
    return File(d);
  }
  const wchar_t *m = L"rb";
  if (!strcmp(mode, "w")) m = L"wb";
  else if (!strcmp(mode, "r+")) m = L"r+b";
  else if (!strcmp(mode, "a")) m = L"ab";
  d->fp = _wfsopen(wp.c_str(), m, _SH_DENYNO);
  if (!d->fp) return File();
  return File(d);
}

bool FS::exists(const char *path) { return GetFileAttributesW(win::widen(fsPath(path)).c_str()) != INVALID_FILE_ATTRIBUTES; }
bool FS::remove(const char *path) { return DeleteFileW(win::widen(fsPath(path)).c_str()) != 0; }
bool FS::rename(const char *from, const char *to) {
  return MoveFileExW(win::widen(fsPath(from)).c_str(), win::widen(fsPath(to)).c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}
bool FS::mkdir(const char *path) { return CreateDirectoryW(win::widen(fsPath(path)).c_str(), nullptr) != 0; }

// The undo log prunes when free space runs low; on a PC, report the disk's free space.
size_t FS::totalBytes() {
  ULARGE_INTEGER freeBytes{};
  GetDiskFreeSpaceExW(win::widen(win::dataDir()).c_str(), &freeBytes, nullptr, nullptr);
  return (size_t)freeBytes.QuadPart;
}
size_t FS::usedBytes() { return 0; }

// ---------------------------------------------------------------- Preferences

static std::mutex prefMux;

static std::string prefFile() { return win::dataDir() + "\\settings.ini"; }

static std::map<std::string, std::string> prefLoad() {
  std::map<std::string, std::string> m;
  FILE *f = _wfsopen(win::widen(prefFile()).c_str(), L"rb", _SH_DENYNO);
  if (!f) return m;
  char line[1024];
  while (fgets(line, sizeof line, f)) {
    std::string l = line;
    while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
    size_t eq = l.find('=');
    if (eq == std::string::npos || l[0] == '#') continue;
    std::string v;
    for (size_t i = eq + 1; i < l.size(); i++) {
      if (l[i] == '\\' && i + 1 < l.size()) {
        char c = l[++i];
        v += c == 'n' ? '\n' : c == 'r' ? '\r' : c;
      } else {
        v += l[i];
      }
    }
    m[l.substr(0, eq)] = v;
  }
  fclose(f);
  return m;
}

static bool prefSave(const std::map<std::string, std::string> &m) {
  std::string tmp = prefFile() + ".tmp";
  FILE *f = _wfsopen(win::widen(tmp).c_str(), L"wb", _SH_DENYWR);
  if (!f) return false;
  fputs("# HX Bridge settings (namespace.key=value). Quit HX Bridge before editing.\n", f);
  for (auto &kv : m) {
    std::string v;
    for (char c : kv.second) v += c == '\n' ? "\\n" : c == '\r' ? "\\r" : c == '\\' ? "\\\\" : std::string(1, c);
    fprintf(f, "%s=%s\n", kv.first.c_str(), v.c_str());
  }
  bool ok = fclose(f) == 0;
  return ok && MoveFileExW(win::widen(tmp).c_str(), win::widen(prefFile()).c_str(), MOVEFILE_REPLACE_EXISTING);
}

bool Preferences::begin(const char *ns, bool readOnly) {
  ns_ = ns;
  ro_ = readOnly;
  return true;
}

static bool prefGet(const String &ns, const char *key, std::string &out) {
  std::lock_guard<std::mutex> l(prefMux);
  auto m = prefLoad();
  auto it = m.find(std::string(ns.c_str()) + "." + key);
  if (it == m.end()) return false;
  out = it->second;
  return true;
}

static size_t prefPut(const String &ns, bool ro, const char *key, const std::string &v) {
  if (ro) return 0;
  std::lock_guard<std::mutex> l(prefMux);
  auto m = prefLoad();
  m[std::string(ns.c_str()) + "." + key] = v;
  return prefSave(m) ? v.size() + 1 : 0;
}

String Preferences::getString(const char *key, const String &def) {
  std::string v;
  return prefGet(ns_, key, v) ? String(v) : def;
}
size_t Preferences::putString(const char *key, const String &v) { return prefPut(ns_, ro_, key, v.c_str()); }
bool Preferences::getBool(const char *key, bool def) {
  std::string v;
  return prefGet(ns_, key, v) ? v == "1" || v == "true" : def;
}
size_t Preferences::putBool(const char *key, bool v) { return prefPut(ns_, ro_, key, v ? "1" : "0"); }
int32_t Preferences::getInt(const char *key, int32_t def) {
  std::string v;
  return prefGet(ns_, key, v) ? (int32_t)strtol(v.c_str(), nullptr, 10) : def;
}
size_t Preferences::putInt(const char *key, int32_t v) { return prefPut(ns_, ro_, key, std::to_string(v)); }
uint32_t Preferences::getUInt(const char *key, uint32_t def) {
  std::string v;
  return prefGet(ns_, key, v) ? (uint32_t)strtoul(v.c_str(), nullptr, 10) : def;
}
size_t Preferences::putUInt(const char *key, uint32_t v) { return prefPut(ns_, ro_, key, std::to_string(v)); }
bool Preferences::isKey(const char *key) {
  std::string v;
  return prefGet(ns_, key, v);
}
bool Preferences::remove(const char *key) {
  if (ro_) return false;
  std::lock_guard<std::mutex> l(prefMux);
  auto m = prefLoad();
  if (!m.erase(std::string(ns_.c_str()) + "." + key)) return false;
  return prefSave(m);
}

// ---------------------------------------------------------------- log file

static std::mutex logFileMux;
static FILE *logFile = nullptr;

void SerialStub::println(const char *line) {
  std::lock_guard<std::mutex> l(logFileMux);
  if (!logFile && !win::dataDir().empty()) {
    std::wstring p = win::widen(win::dataDir() + "\\hx-bridge.log");
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &fa) && fa.nFileSizeLow > 2 * 1024 * 1024)
      MoveFileExW(p.c_str(), (p + L".old").c_str(), MOVEFILE_REPLACE_EXISTING);
    logFile = _wfsopen(p.c_str(), L"ab", _SH_DENYWR);
    if (logFile) {
      SYSTEMTIME t;
      GetLocalTime(&t);
      fprintf(logFile, "---- %04d-%02d-%02d %02d:%02d:%02d\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    }
  }
  char ts[16];
  snprintf(ts, sizeof ts, "%8.2f  ", millis() / 1000.0);
  if (logFile) {
    fputs(ts, logFile);
    fputs(line, logFile);
    fputc('\n', logFile);
    fflush(logFile);
  }
  if (GetConsoleWindow()) printf("%s%s\n", ts, line);
}

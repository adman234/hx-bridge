#include "claude_setup.h"

#include <windows.h>
#include <shlobj.h>

#include <ArduinoJson.h>

#include <mutex>
#include <vector>

#include "instance.h"
#include "log.h"
#include "platform_win.h"

namespace claude {

static std::wstring folder(REFKNOWNFOLDERID id) {
  PWSTR p = nullptr;
  std::wstring s;
  if (SHGetKnownFolderPath(id, 0, nullptr, &p) == S_OK) s = p;
  CoTaskMemFree(p);
  return s;
}

static std::wstring env(const wchar_t *name) {
  DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
  if (!n) return L"";
  std::wstring s(n, L'\0');
  s.resize(GetEnvironmentVariableW(name, &s[0], n));
  return s;
}

static bool exists(const std::wstring &p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

static std::wstring ownPath() {
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  return exe;
}

static bool readAll(const std::wstring &path, std::string &out) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  out.clear();
  char buf[65536];
  DWORD n = 0;
  while (ReadFile(h, buf, sizeof buf, &n, nullptr) && n) out.append(buf, n);
  CloseHandle(h);
  return true;
}

// The installed copy is this very build.
static bool installedIsCurrent() {
  std::wstring a = ownPath(), b = installedPath();
  if (!_wcsicmp(a.c_str(), b.c_str())) return true;
  static std::mutex m;
  static FILETIME seen{};
  static bool same = false;
  std::lock_guard<std::mutex> l(m);
  WIN32_FILE_ATTRIBUTE_DATA fa;
  if (!GetFileAttributesExW(b.c_str(), GetFileExInfoStandard, &fa)) return false;
  if (!CompareFileTime(&fa.ftLastWriteTime, &seen)) return same;
  std::string x, y;
  same = readAll(a, x) && readAll(b, y) && x == y;
  seen = fa.ftLastWriteTime;
  return same;
}

std::wstring installedPath() {
  // With --data (tests, a second bridge) everything stays in that folder.
  if (inst::selectArgs.find(L"--data") != std::wstring::npos) return win::widen(win::dataDir()) + L"\\bin\\hx-bridge.exe";
  return folder(FOLDERID_LocalAppData) + L"\\Programs\\HX Bridge\\hx-bridge.exe";
}

std::wstring install(std::string &message) {
  std::wstring to = installedPath(), dir = to.substr(0, to.rfind(L'\\'));
  if (installedIsCurrent()) return to;
  SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
  // A running exe can be renamed but not replaced: Claude may still have the old one open.
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((to + L".old*").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
    while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  std::wstring fresh = to + L".new", old = to + L".old" + std::to_wstring(GetTickCount64());
  bool had = exists(to);
  if (!CopyFileW(ownPath().c_str(), fresh.c_str(), FALSE) || (had && !MoveFileW(to.c_str(), old.c_str())) || !MoveFileW(fresh.c_str(), to.c_str())) {
    message = "Could not copy HX Bridge to " + win::narrow(dir) + " (error " + std::to_string(GetLastError()) + ").";
    if (had && !exists(to)) MoveFileW(old.c_str(), to.c_str());
    DeleteFileW(fresh.c_str());
    return L"";
  }
  DeleteFileW(old.c_str());
  logf("installed to %s", win::narrow(to).c_str());
  return to;
}

// ---------------------------------------------------------------- Claude Code

static std::wstring findClaude() {
  std::wstring path = env(L"PATH"), home = folder(FOLDERID_Profile);
  for (const wchar_t *name : {L"claude.exe", L"claude.cmd"}) {
    wchar_t found[MAX_PATH];  // only PATH: SearchPath's default also looks next to this exe (Downloads)
    if (!path.empty() && SearchPathW(path.c_str(), name, nullptr, MAX_PATH, found, nullptr)) return found;
  }
  for (const std::wstring &p : {home + L"\\.local\\bin\\claude.exe", folder(FOLDERID_RoamingAppData) + L"\\npm\\claude.cmd"})
    if (exists(p)) return p;
  return L"";
}

struct Entry {
  std::string name, command;
};

// Claude Code keeps user-wide servers in .claude.json. Only read here: the claude command writes it.
static void readEntries(std::vector<Entry> &ours, std::vector<std::string> &names) {
  std::wstring dir = env(L"CLAUDE_CONFIG_DIR");
  std::string s;
  if (!readAll((dir.empty() ? folder(FOLDERID_Profile) : dir) + L"\\.claude.json", s)) return;
  JsonDocument filter, d;
  filter["mcpServers"] = true;
  if (deserializeJson(d, s, DeserializationOption::Filter(filter), DeserializationOption::NestingLimit(40))) return;
  for (JsonPairConst kv : d["mcpServers"].as<JsonObjectConst>()) {
    names.push_back(kv.key().c_str());
    std::string cmd = kv.value()["command"] | "", low = cmd;
    for (auto &c : low) c = c == '/' ? '\\' : (char)tolower((unsigned char)c);
    bool stdio = false;
    for (JsonVariantConst a : kv.value()["args"].as<JsonArrayConst>()) stdio |= a == "--stdio";
    const std::string exe = "hx-bridge.exe";
    if (stdio && low.size() >= exe.size() && low.compare(low.size() - exe.size(), exe.size(), exe) == 0) ours.push_back({kv.key().c_str(), cmd});
  }
}

Status status() {
  std::vector<Entry> ours;
  std::vector<std::string> names;
  readEntries(ours, names);
  if (ours.empty()) return {findClaude().empty() ? State::NoClaude : State::NotAdded, ""};
  std::wstring cmd = win::widen(ours[0].command);
  for (auto &c : cmd)
    if (c == L'/') c = L'\\';
  bool good = !_wcsicmp(cmd.c_str(), installedPath().c_str()) && installedIsCurrent();
  return {good ? State::Added : State::Outdated, ours[0].name};
}

// Runs claude with these arguments, hidden. out = what it printed.
static bool run(const std::wstring &args, std::string &out) {
  std::wstring exe = findClaude();
  if (exe.empty()) {
    out = "The claude command was not found on this PC.";
    return false;
  }
  std::wstring cmd = L"\"" + exe + L"\" " + args;
  if (exe.size() > 4 && !_wcsicmp(exe.c_str() + exe.size() - 4, L".cmd")) cmd = L"cmd.exe /d /s /c \"" + cmd + L"\"";
  wchar_t tmpDir[MAX_PATH], tmp[MAX_PATH];
  GetTempPathW(MAX_PATH, tmpDir);
  GetTempFileNameW(tmpDir, L"hxb", 0, tmp);
  SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
  HANDLE f = CreateFileW(tmp, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
  HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
  STARTUPINFOW si{sizeof si};
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = nul;
  si.hStdOutput = si.hStdError = f;
  PROCESS_INFORMATION pi{};
  std::wstring home = folder(FOLDERID_Profile);
  DWORD code = 1;
  if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, home.c_str(), &si, &pi)) {
    if (WaitForSingleObject(pi.hProcess, 60000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
    WaitForSingleObject(pi.hProcess, 2000);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
  CloseHandle(f);
  CloseHandle(nul);
  readAll(tmp, out);
  DeleteFileW(tmp);
  while (!out.empty() && isspace((unsigned char)out.back())) out.pop_back();
  logf("claude %s: exit %lu", win::narrow(args).c_str(), code);
  if (code && out.empty()) out = "The claude command failed (exit " + std::to_string(code) + ").";
  return code == 0;
}

static std::mutex busy;

static bool removeAll(std::string &message) {
  std::vector<Entry> ours;
  std::vector<std::string> names;
  readEntries(ours, names);
  for (auto &e : ours)
    if (!run(L"mcp remove --scope user \"" + win::widen(e.name) + L"\"", message)) return false;
  return true;
}

bool add(std::string &message) {
  std::lock_guard<std::mutex> l(busy);
  std::wstring exe = install(message);
  if (exe.empty() || !removeAll(message)) return false;
  std::vector<Entry> ours;
  std::vector<std::string> names;
  readEntries(ours, names);
  // "hx-bridge" may already be the XIAO on the home network: leave that one alone.
  std::string name = "hx-bridge";
  for (auto &n : names)
    if (n == name) {
      name = "hx-bridge-pc";
      break;
    }
  if (!run(L"mcp add --scope user " + win::widen(name) + L" -- \"" + exe + L"\" --stdio" + inst::selectArgs, message)) return false;
  message = "Added to Claude Code as " + name + ".";
  return true;
}

bool remove(std::string &message) {
  std::lock_guard<std::mutex> l(busy);
  if (!removeAll(message)) return false;
  message = "Removed from Claude Code.";
  return true;
}

}  // namespace claude

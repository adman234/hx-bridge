// HX Bridge for Windows: the bridge firmware's code (firmware/bridge/src) on a PC, with the Stomp on
// the PC's USB. One portable exe with a tray icon; the page and /mcp are served on 127.0.0.1 (and the
// LAN when that is turned on).
//
//   hx-bridge.exe [--port N] [--data DIR] [--console] [--open]
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <atomic>
#include <string>
#include <thread>

#include "bridge.h"
#include "log.h"
#include "platform_win.h"
#include "state.h"
#include "usbhost.h"
#include "web.h"

#ifndef HX_VERSION
#define HX_VERSION "dev"
#endif

static HWND gWnd = nullptr;
static NOTIFYICONDATAW gNid{};
static HICON gIcons[3] = {};  // waiting, live, handed to HX Edit
static int gIconNow = -1;
static std::atomic<bool> gQuitting{false};
static const UINT WM_TRAY = WM_APP + 1;
static UINT WM_TASKBARCREATED = 0;

enum MenuId {
  ID_OPEN = 1,
  ID_COPY_MCP,
  ID_COPY_CMD,
  ID_RELEASE,
  ID_LAN,
  ID_COPY_LAN,
  ID_AUTOREL,
  ID_AUTOSTART,
  ID_DATA,
  ID_LOG,
  ID_QUIT,
};

// ---------------------------------------------------------------- helpers

static void openUrl(const std::string &url) { ShellExecuteW(nullptr, L"open", win::widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

static void copyText(const std::string &text) {
  std::wstring w = win::widen(text);
  if (!OpenClipboard(gWnd)) return;
  EmptyClipboard();
  HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
  if (h) {
    memcpy(GlobalLock(h), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(h);
    SetClipboardData(CF_UNICODETEXT, h);
  }
  CloseClipboard();
}

static std::string mcpUrl() { return win::localUrl() + "mcp"; }

// The tray icon, drawn here so the repo needs no binary icon file: "HX" on a rounded square whose
// colour says the state.
static HICON makeIcon(COLORREF bg) {
  int sz = GetSystemMetrics(SM_CXSMICON) * 2;
  if (sz < 32) sz = 32;
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof bi.bmiHeader;
  bi.bmiHeader.biWidth = sz;
  bi.bmiHeader.biHeight = -sz;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  void *bits = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  HBITMAP color = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HGDIOBJ old = SelectObject(dc, color);
  memset(bits, 0, sz * sz * 4);
  HBRUSH br = CreateSolidBrush(bg);
  HPEN pen = CreatePen(PS_SOLID, 1, bg);
  SelectObject(dc, br);
  SelectObject(dc, pen);
  RoundRect(dc, 0, 0, sz, sz, sz / 3, sz / 3);
  HFONT font = CreateFontW(-sz * 11 / 20, 0, 0, 0, FW_HEAVY, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
  SelectObject(dc, font);
  SetBkMode(dc, TRANSPARENT);
  SetTextColor(dc, RGB(255, 255, 255));
  RECT rc{0, 0, sz, sz};
  DrawTextW(dc, L"HX", 2, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
  GdiFlush();
  // GDI leaves alpha at 0: make every painted pixel opaque.
  auto *px = (uint32_t *)bits;
  for (int i = 0; i < sz * sz; i++)
    if (px[i] & 0x00FFFFFF) px[i] |= 0xFF000000;
  SelectObject(dc, old);
  HBITMAP mask = CreateBitmap(sz, sz, 1, 1, nullptr);
  ICONINFO ii{TRUE, 0, 0, mask, color};
  HICON icon = CreateIconIndirect(&ii);
  DeleteObject(mask);
  DeleteObject(color);
  DeleteObject(font);
  DeleteObject(br);
  DeleteObject(pen);
  DeleteDC(dc);
  return icon;
}

static std::string stateText(int &icon) {
  st::lock();
  bool live = st::S.usb && st::S.editorUp && st::S.notifyUp, stuck = st::S.stuck;
  char name[40];
  snprintf(name, sizeof name, "%s", st::S.havePreset ? st::S.name : "");
  st::unlock();
  icon = 0;
  if (usbh::released()) return icon = 2, win::hxEditRunning() ? "Stomp handed to HX Edit" : "Stomp released";
  if (usbh::busy()) return icon = 2, win::hxEditRunning() ? "HX Edit has the Stomp" : "Another program has the Stomp";
  if (!usbh::ready()) return usbh::present() ? "Connecting to the Stomp" : "No Stomp on USB";
  if (stuck) return "The Stomp isn't answering: replug its USB cable";
  if (!live) return "Connecting to the Stomp";
  icon = 1;
  return *name ? std::string("Live: ") + name : "Live";
}

static void updateTray(bool add = false) {
  int icon;
  std::string s = "HX Bridge: " + stateText(icon);
  std::wstring w = win::widen(s);
  gNid.uFlags = NIF_TIP | NIF_ICON | NIF_MESSAGE;
  wcsncpy_s(gNid.szTip, w.c_str(), _TRUNCATE);
  gNid.hIcon = gIcons[icon];
  if (add || icon != gIconNow || true) Shell_NotifyIconW(add ? NIM_ADD : NIM_MODIFY, &gNid);
  gIconNow = icon;
}

static void showMenu() {
  win::Listen L = win::listen();
  int icon;
  std::string st = stateText(icon);
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, ID_OPEN, L"&Open HX Bridge");
  SetMenuDefaultItem(m, ID_OPEN, FALSE);
  AppendMenuW(m, MF_STRING | MF_GRAYED, 0, win::widen(st).c_str());
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, ID_RELEASE, usbh::released() ? L"&Take the Stomp back" : L"&Release the Stomp for HX Edit");
  AppendMenuW(m, MF_STRING | (win::autoRelease() ? MF_CHECKED : 0), ID_AUTOREL, L"Hand the Stomp to HX Edit when it &starts");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, ID_COPY_MCP, L"Copy &MCP address");
  AppendMenuW(m, MF_STRING, ID_COPY_CMD, L"Copy &Claude Code command");
  AppendMenuW(m, MF_STRING | (L.lan ? MF_CHECKED : 0), ID_LAN, L"&LAN access (phone, other computers)");
  AppendMenuW(m, MF_STRING | (L.lan ? 0 : MF_GRAYED), ID_COPY_LAN, L"Copy LAN &link (with its token)");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING | (win::autostart() ? MF_CHECKED : 0), ID_AUTOSTART, L"Start with &Windows");
  AppendMenuW(m, MF_STRING, ID_DATA, L"Open &data folder");
  AppendMenuW(m, MF_STRING, ID_LOG, L"Show l&og");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, ID_QUIT, L"&Quit");
  POINT pt;
  GetCursorPos(&pt);
  SetForegroundWindow(gWnd);
  TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, gWnd, nullptr);
  PostMessageW(gWnd, WM_NULL, 0, 0);
  DestroyMenu(m);
}

static void quit() {
  if (gQuitting.exchange(true)) return;
  logf("quitting");
  bridgeShutdown(1500);  // close the Stomp's sessions, as HX Edit does when it quits
  webServerStop();
  Shell_NotifyIconW(NIM_DELETE, &gNid);
  PostQuitMessage(0);
}

static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_TASKBARCREATED && WM_TASKBARCREATED) {  // Explorer restarted: put the icon back
    updateTray(true);
    return 0;
  }
  switch (msg) {
    case WM_TRAY:
      if (LOWORD(lp) == WM_LBUTTONDBLCLK || LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT) openUrl(win::localUrl());
      else if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) showMenu();
      return 0;
    case WM_TIMER:
      updateTray();
      return 0;
    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case ID_OPEN: openUrl(win::localUrl()); break;
        case ID_COPY_MCP: copyText(mcpUrl()); break;
        case ID_COPY_CMD: copyText("claude mcp add --transport http --scope user hx-bridge " + mcpUrl()); break;
        case ID_RELEASE:
          if (usbh::released()) usbh::takeBack();
          else usbh::requestRelease();
          break;
        case ID_AUTOREL: win::setAutoRelease(!win::autoRelease()); break;
        case ID_LAN: win::setLan(!win::listen().lan); break;
        case ID_COPY_LAN: copyText(win::lanUrl()); break;
        case ID_AUTOSTART: win::setAutostart(!win::autostart()); break;
        case ID_DATA: ShellExecuteW(nullptr, L"open", win::widen(win::dataDir()).c_str(), nullptr, nullptr, SW_SHOWNORMAL); break;
        case ID_LOG: openUrl(win::localUrl() + "log"); break;
        case ID_QUIT: quit(); break;
      }
      wsBroadcast(statusJson());
      updateTray();
      return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION:
      if (wp) {
        bridgeShutdown(1500);
        webServerStop();
      }
      return 0;
    case WM_CLOSE: quit(); return 0;
  }
  return DefWindowProcW(h, msg, wp, lp);
}

// ---------------------------------------------------------------- win:: hooks

void win::requestQuit() {
  if (gWnd) PostMessageW(gWnd, WM_CLOSE, 0, 0);
}

void win::restartSelf() {
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring cmd = GetCommandLineW();
  cmd += L" --restarted " + std::to_wstring(GetCurrentProcessId());
  STARTUPINFOW si{sizeof si};
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(exe, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
  if (gNid.hWnd) Shell_NotifyIconW(NIM_DELETE, &gNid);
  ExitProcess(0);
}

// ---------------------------------------------------------------- main

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  int argc = 0;
  wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  std::string dataDir;
  bool console = false, openPage = false;
  DWORD waitPid = 0;
  for (int i = 1; i < argc; i++) {
    std::wstring a = argv[i];
    if (a == L"--port" && i + 1 < argc) win::setPortOverride(_wtoi(argv[++i]));
    else if (a == L"--data" && i + 1 < argc) dataDir = win::narrow(argv[++i]);
    else if (a == L"--console") console = true;
    else if (a == L"--open") openPage = true;
    else if (a == L"--restarted" && i + 1 < argc) waitPid = (DWORD)_wtoi(argv[++i]);
  }
  LocalFree(argv);
  if (waitPid) {  // started by restartSelf(): let the old process finish exiting
    HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, waitPid);
    if (p) {
      WaitForSingleObject(p, 10000);
      CloseHandle(p);
    }
  }
  if (dataDir.empty()) {
    PWSTR roaming = nullptr;
    if (SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &roaming) == S_OK) dataDir = win::narrow(roaming) + "\\hx-bridge";
    CoTaskMemFree(roaming);
  }
  win::setDataDir(dataDir);

  // One bridge per data folder: a second start opens the page of the one already running.
  std::wstring mname = L"Local\\HXBridge-" + std::to_wstring(std::hash<std::string>()(win::dataDir()));
  HANDLE single = CreateMutexW(nullptr, TRUE, mname.c_str());
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    openUrl(win::localUrl());
    return 0;
  }
  (void)single;

  if (console && AllocConsole()) {
    FILE *f;
    freopen_s(&f, "CONOUT$", "w", stdout);
  }
  logInit();
  logf("HX Bridge for Windows %s (%s %s)", HX_VERSION, __DATE__, __TIME__);
  logf("data folder: %s", win::dataDir().c_str());

  webBegin();
  if (!webServerRunning()) {
    std::wstring m = L"HX Bridge could not listen on port " + std::to_wstring(win::listen().port) +
                     L". Another program is using it (or HX Bridge runs with another data folder).\n\nStart it with --port N to use another port.";
    MessageBoxW(nullptr, m.c_str(), L"HX Bridge", MB_ICONERROR);
    return 1;
  }
  bridgeBegin();
  std::thread([] {
    while (!gQuitting) {
      webLoop();
      delay(5);
    }
  }).detach();

  WM_TASKBARCREATED = RegisterWindowMessageW(L"TaskbarCreated");
  gIcons[0] = makeIcon(RGB(0x5a, 0x5f, 0x69));
  gIcons[1] = makeIcon(RGB(0x22, 0x8b, 0x4b));
  gIcons[2] = makeIcon(RGB(0xb0, 0x6a, 0x00));
  WNDCLASSW wc{};
  wc.lpfnWndProc = wndProc;
  wc.hInstance = inst;
  wc.lpszClassName = L"HXBridgeTray";
  wc.hIcon = gIcons[1];
  RegisterClassW(&wc);
  gWnd = CreateWindowW(wc.lpszClassName, L"HX Bridge", 0, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
  gNid.cbSize = sizeof gNid;
  gNid.hWnd = gWnd;
  gNid.uID = 1;
  gNid.uCallbackMessage = WM_TRAY;
  updateTray(true);
  gNid.uVersion = NOTIFYICON_VERSION_4;
  Shell_NotifyIconW(NIM_SETVERSION, &gNid);
  SetTimer(gWnd, 1, 2000, nullptr);
  if (openPage) openUrl(win::localUrl());

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return 0;
}

// HX Bridge for Windows: the bridge firmware's code (firmware/bridge/src) on a PC, with the Stomp on
// the PC's USB. One portable exe:
//
//   hx-bridge.exe                 the window, with an icon in the system tray
//   hx-bridge.exe --tray          only the tray icon (how Windows starts it)
//   hx-bridge.exe --stdio         an MCP server on stdin/stdout: what Claude starts (stdio.cpp)
//   hx-bridge.exe --background    the same for a Claude session (started by --stdio)
//
// Whichever comes first starts the bridge; the others use that one. It serves the page and /mcp on
// 127.0.0.1 (and the LAN when that is turned on). Once opened by the user it stays in the tray until
// Quit; started by Claude, or with "Minimize to tray" off, it quits when nothing uses it any more.
//
// Options: --port N, --data DIR (another data folder is another bridge), --console,
// --add-to-claude and --remove-from-claude (what the window's button does, for scripts).
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <Preferences.h>

#include "bridge.h"
#include "claude_setup.h"
#include "hxedit_import.h"
#include "instance.h"
#include "log.h"
#include "models.h"
#include "platform_win.h"
#include "state.h"
#include "update.h"
#include "usbhost.h"
#include "web.h"

#ifndef HX_VERSION
#define HX_VERSION "dev"
#endif

static const ULONGLONG IDLE_QUIT_MS = 20000;

static HINSTANCE gInst;
static HWND gServer = nullptr, gWin = nullptr;
static std::atomic<bool> gQuitting{false};
static std::vector<HANDLE> gClients;  // --stdio processes using this bridge
static ULONGLONG gStarted = 0, gLastUsed = 0;
static bool gStay = false;  // the user opened it (or Windows started it): stay in the tray

static bool option(const char *key) {  // both are on until turned off
  Preferences p;
  p.begin("win", true);
  return p.getBool(key, true);
}
static void setOption(const char *key, bool on) {
  Preferences p;
  p.begin("win", false);
  p.putBool(key, on);
}
static const char *const OPT_TRAY = "mintray", *const OPT_UPDATES = "updates";

static void openUrl(const std::string &url) { ShellExecuteW(nullptr, L"open", win::widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

static void removeTray();

static void quit() {
  if (gQuitting.exchange(true)) return;
  logf("quitting");
  bridgeShutdown(1500);  // close the Stomp's sessions, as HX Edit does when it quits
  webServerStop();
  removeTray();
  if (gWin) DestroyWindow(gWin);
  PostQuitMessage(0);
}

// ---------------------------------------------------------------- what the window shows

enum Dot { GREY, GREEN, AMBER, RED };
struct Row {
  Dot dot = GREY;
  std::string title, detail, button;
  bool operator==(const Row &o) const { return dot == o.dot && title == o.title && detail == o.detail && button == o.button; }
};
enum { R_STOMP, R_NAMES, R_CLAUDE, ROWS };
enum { ID_ROW = 100, ID_TRAY = 200, ID_UPDATES, ID_START, ID_CHECK, ID_PAGE, ID_LOG, ID_OPEN, ID_RELEASE, ID_QUIT };

static Row gRows[ROWS];
static std::atomic<bool> gClaudeBusy{false};
static std::mutex gMsgMux;
static std::string gClaudeError;  // the last failure, shown until the next try

static bool stompLive() {
  st::lock();
  bool live = st::S.usb && st::S.editorUp && st::S.notifyUp && st::S.havePreset && st::S.presetCount > 0;
  st::unlock();
  return live;
}

static Row stompRow() {
  Row r;
  r.title = "HX Stomp XL";
  st::lock();
  bool stuck = st::S.stuck;
  std::string name = st::S.havePreset ? st::S.name : "";
  st::unlock();
  if (usbh::released()) {
    r.dot = AMBER;
    if (win::hxEditRunning() && win::autoRelease()) {
      r.detail = "HX Edit is using it. Close HX Edit to use it with Claude.";
    } else {
      r.detail = "Released for other programs.";
      r.button = "Take back";
    }
  } else if (usbh::busy()) {
    r.dot = AMBER;
    r.detail = win::hxEditRunning() ? "HX Edit is using it. Close HX Edit to use it with Claude." : "Another program is using it.";
  } else if (!usbh::present()) {
    r.dot = RED;
    r.detail = hxEditInstalled() ? "Not found. Turn it on and plug its USB cable into this PC." : "Not found. Install HX Edit first: it has the USB driver.";
  } else if (stuck) {
    r.dot = RED;
    r.detail = "It isn't answering. Unplug its USB cable and plug it in again.";
  } else if (!stompLive()) {
    r.dot = AMBER;
    r.detail = "Connecting...";
  } else {
    r.dot = GREEN;
    r.detail = name.empty() ? "Connected." : "Connected. Preset: " + name;
  }
  return r;
}

static Row namesRow() {
  Row r;
  r.title = "Model names";
  if (models::ready()) {
    r.dot = GREEN;
    r.detail = std::to_string(models::count()) + " models loaded from HX Edit.";
  } else if (!hxEditInstalled()) {
    r.dot = RED;
    r.detail = "HX Edit isn't installed. The names and the USB driver come from it.";
    r.button = "Get HX Edit";
  } else {
    r.dot = RED;
    r.detail = "Could not read them from HX Edit. The log says why.";
  }
  return r;
}

static Row claudeRow() {
  Row r;
  r.title = "Claude Code";
  if (gClaudeBusy) {
    r.dot = AMBER;
    r.detail = "Working on it...";
    return r;
  }
  claude::Status s = claude::status();
  switch (s.state) {
    case claude::State::NoClaude:
      r.detail = "The claude command isn't installed on this PC.";
      r.button = "Get Claude Code";
      break;
    case claude::State::NotAdded:
      r.detail = "Not added yet.";
      r.button = "Add to Claude";
      break;
    case claude::State::Outdated:
      r.dot = AMBER;
      r.detail = "Added as " + s.name + " by another version.";
      r.button = "Update";
      break;
    case claude::State::Added:
      r.dot = GREEN;
      r.detail = "Added as " + s.name + ". Ask in a new session.";
      r.button = "Remove";
      break;
  }
  std::lock_guard<std::mutex> l(gMsgMux);
  if (!gClaudeError.empty()) {
    r.dot = RED;
    r.detail = gClaudeError;
  }
  return r;
}

// ---------------------------------------------------------------- the tray icon

static const UINT WM_TRAY = WM_APP + 1;
static UINT WM_TASKBARCREATED = 0;
static NOTIFYICONDATAW gNid{};
static HICON gIcons[4] = {};  // by Dot

// "HX" on a rounded square, like hx-bridge.ico, whose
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

static void updateTray(bool add = false) {
  if (!gServer || gQuitting) return;
  Row r = stompRow();
  std::wstring tip = win::widen("HX Bridge: " + r.detail);
  if (!add && gNid.hIcon == gIcons[r.dot] && !wcsncmp(gNid.szTip, tip.c_str(), ARRAYSIZE(gNid.szTip) - 1)) return;
  gNid.cbSize = sizeof gNid;
  gNid.hWnd = gServer;
  gNid.uID = 1;
  gNid.uCallbackMessage = WM_TRAY;
  gNid.uFlags = NIF_TIP | NIF_ICON | NIF_MESSAGE | NIF_SHOWTIP;
  wcsncpy_s(gNid.szTip, tip.c_str(), _TRUNCATE);
  gNid.hIcon = gIcons[r.dot];
  Shell_NotifyIconW(add ? NIM_ADD : NIM_MODIFY, &gNid);
  if (add) {
    gNid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &gNid);
  }
}

static void removeTray() {
  if (gNid.hWnd) Shell_NotifyIconW(NIM_DELETE, &gNid);
}

static void notify(const std::string &title, const std::string &body) {
  NOTIFYICONDATAW n = gNid;
  n.uFlags = NIF_INFO;
  n.dwInfoFlags = NIIF_NONE;
  wcsncpy_s(n.szInfoTitle, win::widen(title).c_str(), _TRUNCATE);
  wcsncpy_s(n.szInfo, win::widen(body).c_str(), _TRUNCATE);
  Shell_NotifyIconW(NIM_MODIFY, &n);
}

static void showMenu() {
  HMENU m = CreatePopupMenu();
  AppendMenuW(m, MF_STRING, ID_OPEN, L"&Open HX Bridge");
  SetMenuDefaultItem(m, ID_OPEN, FALSE);
  AppendMenuW(m, MF_STRING, ID_PAGE, L"Open &editor page");
  AppendMenuW(m, MF_STRING, ID_RELEASE, usbh::released() ? L"&Take the Stomp back" : L"&Release the Stomp for HX Edit");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, ID_QUIT, L"&Quit");
  POINT pt;
  GetCursorPos(&pt);
  SetForegroundWindow(gServer);  // or the menu stays open when the user clicks elsewhere
  TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, gServer, nullptr);
  PostMessageW(gServer, WM_NULL, 0, 0);
  DestroyMenu(m);
}

// ---------------------------------------------------------------- the window

static HWND hRowBtn[ROWS], hTray, hUpdates, hStart, hCheck, hPage, hLog;
static HFONT fTitle, fBold, fText;
static UINT gDpi = 96;
static const int W = 540, H = 462, ROW_Y = 92, ROW_H = 64, PAD = 24;
static const COLORREF BG = RGB(255, 255, 255), INK = RGB(0x1b, 0x1d, 0x22), MUTED = RGB(0x5b, 0x60, 0x6b), LINE = RGB(0xe4, 0xe6, 0xea);
static HBRUSH brBg;

static int px(int v) { return MulDiv(v, gDpi, 96); }

static void makeFonts() {
  for (HFONT f : {fTitle, fBold, fText})
    if (f) DeleteObject(f);
  auto font = [](int size, int weight) {
    return CreateFontW(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  };
  fTitle = font(22, FW_SEMIBOLD);
  fBold = font(14, FW_SEMIBOLD);
  fText = font(13, FW_NORMAL);
}

static void layout(HWND h) {
  makeFonts();
  for (int i = 0; i < ROWS; i++) SetWindowPos(hRowBtn[i], nullptr, px(W - PAD - 128), px(ROW_Y + i * ROW_H + 15), px(128), px(32), SWP_NOZORDER);
  int y = ROW_Y + ROWS * ROW_H + 14;
  SetWindowPos(hTray, nullptr, px(PAD), px(y), px(330), px(24), SWP_NOZORDER);
  SetWindowPos(hUpdates, nullptr, px(PAD), px(y + 30), px(330), px(24), SWP_NOZORDER);
  SetWindowPos(hCheck, nullptr, px(W - PAD - 128), px(y + 26), px(128), px(32), SWP_NOZORDER);
  SetWindowPos(hStart, nullptr, px(PAD), px(y + 60), px(330), px(24), SWP_NOZORDER);
  SetWindowPos(hPage, nullptr, px(PAD), px(y + 108), px(150), px(32), SWP_NOZORDER);
  SetWindowPos(hLog, nullptr, px(PAD + 160), px(y + 108), px(96), px(32), SWP_NOZORDER);
  for (HWND c : {hRowBtn[0], hRowBtn[1], hRowBtn[2], hTray, hUpdates, hStart, hCheck, hPage, hLog}) SendMessageW(c, WM_SETFONT, (WPARAM)fText, TRUE);
  InvalidateRect(h, nullptr, TRUE);
}

static std::string gVersionLine;

static void refreshUpdate() {
  update::Status u = update::status();
  std::string line = std::string("Version ") + HX_VERSION, btn = "Check now";
  switch (u.state) {
    case update::State::Checking: line = "Checking..."; break;
    case update::State::UpToDate: line += ", up to date"; break;
    case update::State::Available:
      line += ", " + u.version + " is out";
      btn = "Get " + u.version;
      break;
    case update::State::NoRelease: line += ", no release yet"; break;
    case update::State::Failed: line += ", check failed"; break;
    default: break;
  }
  if (line == gVersionLine) return;
  gVersionLine = line;
  SetWindowTextW(hCheck, win::widen(btn).c_str());
  RECT rc{px(W - PAD - 230), px(H - 60), px(W), px(H)};
  InvalidateRect(gWin, &rc, TRUE);
}

static void refresh(bool all = false) {
  if (!gWin || !IsWindowVisible(gWin)) return;
  Row now[ROWS] = {stompRow(), namesRow(), claudeRow()};
  for (int i = 0; i < ROWS; i++) {
    if (!all && now[i] == gRows[i]) continue;
    if (all || now[i].button != gRows[i].button) {
      if (!now[i].button.empty()) SetWindowTextW(hRowBtn[i], win::widen(now[i].button).c_str());
      ShowWindow(hRowBtn[i], now[i].button.empty() ? SW_HIDE : SW_SHOW);
    }
    gRows[i] = now[i];
    RECT rc{0, px(ROW_Y + i * ROW_H), px(W), px(ROW_Y + (i + 1) * ROW_H)};
    InvalidateRect(gWin, &rc, TRUE);
  }
  auto tick = [](HWND h, bool on) { SendMessageW(h, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0); };
  tick(hTray, option(OPT_TRAY));
  tick(hUpdates, option(OPT_UPDATES));
  tick(hStart, win::autostart());
  refreshUpdate();
}

static void paint(HWND h) {
  PAINTSTRUCT ps;
  HDC dc = BeginPaint(h, &ps);
  SetBkMode(dc, TRANSPARENT);
  auto text = [&](const std::string &s, HFONT f, COLORREF c, int x, int y, int w, int hgt, UINT fl) {
    RECT rc{px(x), px(y), px(x + w), px(y + hgt)};
    SelectObject(dc, f);
    SetTextColor(dc, c);
    DrawTextW(dc, win::widen(s).c_str(), -1, &rc, fl | DT_NOPREFIX);
  };
  text("HX Bridge", fTitle, INK, PAD, 18, 300, 32, DT_SINGLELINE);
  text("Lets Claude read and change your HX Stomp XL.", fText, MUTED, PAD, 52, W - 2 * PAD, 22, DT_SINGLELINE);
  HPEN line = CreatePen(PS_SOLID, 1, LINE);
  HGDIOBJ oldPen = SelectObject(dc, line);
  for (int i = 0; i <= ROWS; i++) {
    MoveToEx(dc, px(PAD), px(ROW_Y + i * ROW_H), nullptr);
    LineTo(dc, px(W - PAD), px(ROW_Y + i * ROW_H));
  }
  for (int i = 0; i < ROWS; i++) {
    const Row &r = gRows[i];
    static const COLORREF dots[] = {RGB(0xa9, 0xae, 0xb8), RGB(0x1f, 0x9d, 0x55), RGB(0xd9, 0x8a, 0x00), RGB(0xd1, 0x3b, 0x3b)};
    HBRUSH b = CreateSolidBrush(dots[r.dot]);
    HGDIOBJ ob = SelectObject(dc, b);
    SelectObject(dc, GetStockObject(NULL_PEN));
    int y = ROW_Y + i * ROW_H;
    Ellipse(dc, px(PAD), px(y + 15), px(PAD + 11), px(y + 26));
    SelectObject(dc, ob);
    DeleteObject(b);
    int w = W - 2 * PAD - 24 - (r.button.empty() ? 0 : 140);
    text(r.title, fBold, INK, PAD + 24, y + 9, w, 22, DT_SINGLELINE);
    text(r.detail, fText, MUTED, PAD + 24, y + 28, w, 34, DT_WORDBREAK | DT_END_ELLIPSIS);
  }
  SelectObject(dc, oldPen);
  DeleteObject(line);
  text(gVersionLine, fText, MUTED, W - PAD - 230, ROW_Y + ROWS * ROW_H + 128, 230, 22, DT_SINGLELINE | DT_RIGHT);
  EndPaint(h, &ps);
}

static void runClaude(bool add) {
  if (gClaudeBusy.exchange(true)) return;
  {
    std::lock_guard<std::mutex> l(gMsgMux);
    gClaudeError.clear();
  }
  refresh();
  std::thread([add] {
    std::string msg;
    bool ok = add ? claude::add(msg) : claude::remove(msg);
    logf("claude setup: %s", msg.c_str());
    if (!ok) {
      std::lock_guard<std::mutex> l(gMsgMux);
      gClaudeError = msg;
    }
    gClaudeBusy = false;
  }).detach();
}

static void setStart(bool on) {
  std::string msg;
  if (!win::setAutostart(on, msg)) MessageBoxW(gWin, win::widen(msg).c_str(), L"HX Bridge", MB_ICONERROR);
}

// To the tray, or, with "Minimize to tray" off, quit (as soon as no Claude session uses the bridge).
static void hideWindow() {
  ShowWindow(gWin, SW_HIDE);
  gStay = option(OPT_TRAY);
  gLastUsed = GetTickCount64();
  if (!gStay && gClients.empty() && !webPagesOpen() && !gClaudeBusy) return quit();
  Preferences p;
  p.begin("win", false);
  if (!gStay || p.getBool("trayhint", false)) return;
  p.putBool("trayhint", true);  // once
  notify("HX Bridge is still running", "Click this icon to open it. Right-click it to quit.");
}

static LRESULT CALLBACK winProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_PAINT: paint(h); return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: return (LRESULT)brBg;
    case WM_DPICHANGED: {
      gDpi = HIWORD(wp);
      auto *r = (RECT *)lp;
      SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      layout(h);
      return 0;
    }
    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case IDCANCEL: SendMessageW(h, WM_CLOSE, 0, 0); break;
        case ID_ROW + R_STOMP: usbh::takeBack(); break;
        case ID_ROW + R_NAMES: openUrl("https://line6.com/software/"); break;
        case ID_ROW + R_CLAUDE: {
          claude::State s = claude::status().state;
          if (s == claude::State::NoClaude) openUrl("https://claude.com/claude-code");
          else runClaude(s != claude::State::Added);
          break;
        }
        case ID_TRAY: setOption(OPT_TRAY, !option(OPT_TRAY)); break;
        case ID_UPDATES: setOption(OPT_UPDATES, !option(OPT_UPDATES)); break;
        case ID_START: setStart(!win::autostart()); break;
        case ID_CHECK:
          if (update::status().state == update::State::Available) openUrl(update::pageUrl());
          else update::check();
          break;
        case ID_PAGE: openUrl(win::localUrl()); break;
        case ID_LOG: openUrl(win::localUrl() + "log"); break;
      }
      refresh();
      return 0;
    case WM_SYSCOMMAND:
      if ((wp & 0xFFF0) == SC_MINIMIZE && option(OPT_TRAY)) {
        hideWindow();
        return 0;
      }
      break;
    case WM_CLOSE: hideWindow(); return 0;
    case WM_DESTROY: gWin = nullptr; return 0;
  }
  return DefWindowProcW(h, msg, wp, lp);
}

static void showWindow() {
  if (!gWin) {
    brBg = CreateSolidBrush(BG);
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = winProc;
    wc.hInstance = gInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = brBg;
    wc.hIcon = LoadIconW(gInst, MAKEINTRESOURCEW(1));
    wc.hIconSm = (HICON)LoadImageW(gInst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    wc.lpszClassName = L"HXBridgeWindow";
    RegisterClassExW(&wc);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    gWin = CreateWindowExW(WS_EX_CONTROLPARENT, wc.lpszClassName, L"HX Bridge", style, CW_USEDEFAULT, CW_USEDEFAULT, W, H, nullptr, nullptr, gInst, nullptr);
    gDpi = GetDpiForWindow(gWin);
    RECT rc{0, 0, px(W), px(H)};
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, gDpi);
    SetWindowPos(gWin, nullptr, 0, 0, rc.right - rc.left, rc.bottom - rc.top, SWP_NOMOVE | SWP_NOZORDER);
    auto button = [](const wchar_t *text, int id, DWORD kind = BS_PUSHBUTTON) {
      return CreateWindowW(L"BUTTON", text, WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | kind | (id < ID_TRAY ? 0 : WS_VISIBLE), 0, 0, 0, 0, gWin,
                           (HMENU)(INT_PTR)id, gInst, nullptr);
    };
    for (int i = 0; i < ROWS; i++) hRowBtn[i] = button(L"", ID_ROW + i);
    hTray = button(L"Minimize to tray", ID_TRAY, BS_CHECKBOX);
    hUpdates = button(L"Check for updates", ID_UPDATES, BS_CHECKBOX);
    hCheck = button(L"Check now", ID_CHECK);
    hStart = button(L"Start on PC startup", ID_START, BS_CHECKBOX);
    hPage = button(L"Open editor page", ID_PAGE);
    hLog = button(L"Show log", ID_LOG);
    layout(gWin);
  }
  gStay = true;
  ShowWindow(gWin, IsIconic(gWin) ? SW_RESTORE : SW_SHOWNORMAL);
  refresh(true);
  SetForegroundWindow(gWin);
}

// ---------------------------------------------------------------- the bridge

// Once a day, and only in a bridge the user sees; a new version is announced once.
static void updates() {
  static ULONGLONG next = 0;
  ULONGLONG t = GetTickCount64();
  if (!next) next = t + 5000;
  if (t > next && gStay && option(OPT_UPDATES) && strcmp(HX_VERSION, "dev")) {
    next = t + 24ull * 3600 * 1000;
    update::check();
  }
  update::Status u = update::status();
  if (u.state != update::State::Available || !option(OPT_UPDATES)) return;
  static std::string told;
  if (told == u.version) return;
  told = u.version;
  Preferences p;
  p.begin("win", false);
  if (p.getString("told", "") == u.version.c_str()) return;
  p.putString("told", u.version.c_str());
  notify("HX Bridge " + u.version + " is available", "Open HX Bridge to get it.");
}

// Quits when nothing has used the bridge for a while.
static void idle() {
  for (size_t i = gClients.size(); i--;)
    if (WaitForSingleObject(gClients[i], 0) == WAIT_OBJECT_0) {
      CloseHandle(gClients[i]);
      gClients.erase(gClients.begin() + i);
      logf("a Claude session ended (%u left)", (unsigned)gClients.size());
    }
  if (!gClients.empty() || (gWin && IsWindowVisible(gWin)) || webPagesOpen() || gClaudeBusy || gStay) gLastUsed = GetTickCount64();
  else if (GetTickCount64() - gLastUsed > IDLE_QUIT_MS) {
    logf("nothing uses the bridge any more");
    quit();
  }
}

static LRESULT CALLBACK serverProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  if (msg == WM_TASKBARCREATED && msg) {  // Explorer restarted: put the icon back
    updateTray(true);
    return 0;
  }
  switch (msg) {
    case inst::MSG_CLIENT: {
      if (gQuitting) return 0;
      HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)wp);
      if (p) gClients.push_back(p);
      gLastUsed = GetTickCount64();
      logf("a Claude session started using the bridge (%u now)", (unsigned)gClients.size());
      return win::listen().port;
    }
    case inst::MSG_LIVE: {
      if (stompLive()) return inst::LIVE;
      bool starting = GetTickCount64() - gStarted < 3000;
      return !usbh::released() && !usbh::busy() && (starting || usbh::present()) ? inst::CONNECTING : inst::NO_STOMP;
    }
    case inst::MSG_SHOW: showWindow(); return 1;
    case inst::MSG_BUILD: return inst::buildId();
    case WM_TRAY:
      if (LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT || LOWORD(lp) == NIN_BALLOONUSERCLICK) showWindow();
      else if (LOWORD(lp) == WM_CONTEXTMENU) showMenu();
      return 0;
    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case ID_OPEN: showWindow(); break;
        case ID_PAGE: openUrl(win::localUrl()); break;
        case ID_RELEASE:
          if (usbh::released()) usbh::takeBack();
          else usbh::requestRelease();
          break;
        case ID_QUIT: quit(); break;
      }
      return 0;
    case WM_TIMER: {
      static int n = 0;
      refresh();
      updateTray();
      updates();
      if (++n % 5 == 0 && !models::ready() && importNames()) {  // HX Edit was installed meanwhile
        models::begin();
        wsBroadcast(statusJson());
      }
      idle();
      return 0;
    }
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION:
      if (wp) {
        bridgeShutdown(1500);
        webServerStop();
        removeTray();
      }
      return 0;
    case WM_CLOSE: quit(); return 0;
  }
  return DefWindowProcW(h, msg, wp, lp);
}

void win::requestQuit() {
  if (gServer) PostMessageW(gServer, WM_CLOSE, 0, 0);
}

void win::restartSelf() {
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring cmd = L"\"" + std::wstring(exe) + L"\"" + inst::selectArgs + L" --restarted " + std::to_wstring(GetCurrentProcessId());
  if (!gWin || !IsWindowVisible(gWin)) cmd += gStay ? L" --tray" : L" --background";
  removeTray();
  STARTUPINFOW si{sizeof si};
  PROCESS_INFORMATION pi{};
  if (CreateProcessW(exe, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
  ExitProcess(0);
}

// Becomes the bridge, or hands over to the one that is running. False: nothing left to do here.
static bool becomeBridge(bool background) {
  bool replaced = false;
  for (ULONGLONG t0 = GetTickCount64(); GetTickCount64() - t0 < 20000; Sleep(100)) {
    if (inst::claim()) return true;
    HWND h = inst::findServer();
    DWORD_PTR r = 0;
    if (!h || replaced) continue;  // still starting, or quitting
    if (background) return false;
    if (inst::ask(h, inst::MSG_BUILD, 0, r) && r != inst::buildId()) {  // another version: this one takes over
      PostMessageW(h, WM_CLOSE, 0, 0);
      replaced = true;
      continue;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    AllowSetForegroundWindow(pid);
    if (inst::ask(h, inst::MSG_SHOW, 0, r)) return false;
  }
  if (!background) MessageBoxW(nullptr, L"HX Bridge is already running but doesn't answer. End hx-bridge.exe in Task Manager and try again.", L"HX Bridge", MB_ICONERROR);
  return false;
}

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int) {
  gInst = hi;
  int argc = 0;
  wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  std::string dataDir;
  bool console = false, background = false, stdio = false, add = false, remove = false;
  DWORD waitPid = 0;
  for (int i = 1; i < argc; i++) {
    std::wstring a = argv[i];
    if (a == L"--port" && i + 1 < argc) {
      win::setPortOverride(_wtoi(argv[++i]));
      inst::selectArgs += L" --port " + std::to_wstring(win::portOverride());
    } else if (a == L"--data" && i + 1 < argc) {
      wchar_t full[MAX_PATH] = L"";
      GetFullPathNameW(argv[++i], MAX_PATH, full, nullptr);
      std::wstring d = full;
      while (!d.empty() && d.back() == L'\\') d.pop_back();
      dataDir = win::narrow(d);
      inst::selectArgs += L" --data \"" + d + L"\"";
    } else if (a == L"--console") console = true;
    else if (a == L"--background") background = true;
    else if (a == L"--tray") background = gStay = true;
    else if (a == L"--stdio") stdio = true;
    else if (a == L"--add-to-claude") add = true;
    else if (a == L"--remove-from-claude") remove = true;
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

  if (stdio) return runStdio();
  if (add || remove) {
    logInit();
    std::string msg;
    bool ok = add ? claude::add(msg) : claude::remove(msg);
    msg += "\r\n";
    DWORD n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), msg.data(), (DWORD)msg.size(), &n, nullptr);
    return ok ? 0 : 1;
  }
  if (!becomeBridge(background)) return 0;

  if (console && AllocConsole()) {
    FILE *f;
    freopen_s(&f, "CONOUT$", "w", stdout);
  }
  logInit();
  logf("HX Bridge for Windows %s (%s %s)%s", HX_VERSION, __DATE__, __TIME__, background ? ", in the background" : "");
  logf("data folder: %s", win::dataDir().c_str());
  importNames();

  webBegin();
  if (!webServerRunning()) {
    std::wstring m = L"HX Bridge could not listen on port " + std::to_wstring(win::listen().port) +
                     L". Another program is using it (or HX Bridge runs with another data folder).\n\nStart it with --port N to use another port.";
    if (!background) MessageBoxW(nullptr, m.c_str(), L"HX Bridge", MB_ICONERROR);
    return 1;
  }
  bridgeBegin();
  std::thread([] {
    while (!gQuitting) {
      webLoop();
      delay(5);
    }
  }).detach();

  gStarted = gLastUsed = GetTickCount64();
  WNDCLASSW wc{};
  wc.lpfnWndProc = serverProc;
  wc.hInstance = gInst;
  wc.lpszClassName = inst::SERVER_CLASS;
  RegisterClassW(&wc);
  gServer = CreateWindowW(wc.lpszClassName, inst::id().c_str(), 0, 0, 0, 0, 0, nullptr, nullptr, gInst, nullptr);
  SetTimer(gServer, 1, 1000, nullptr);
  WM_TASKBARCREATED = RegisterWindowMessageW(L"TaskbarCreated");
  gIcons[GREY] = makeIcon(RGB(0x5a, 0x5f, 0x69));
  gIcons[GREEN] = makeIcon(RGB(0x22, 0x8b, 0x4b));
  gIcons[AMBER] = makeIcon(RGB(0xb0, 0x6a, 0x00));
  gIcons[RED] = makeIcon(RGB(0xb3, 0x32, 0x32));
  updateTray(true);
  if (!background) showWindow();

  MSG msg;
  while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (gWin && IsDialogMessageW(gWin, &msg)) continue;
    TranslateMessage(&msg);
    DispatchMessageW(&msg);
  }
  return 0;
}

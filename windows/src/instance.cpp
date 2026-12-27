#include <winsock2.h>
#include "instance.h"

#include <ole2.h>
#include <exdisp.h>
#include <shellapi.h>
#include <shldisp.h>
#include <shlobj.h>
#include <shlwapi.h>

#include "platform_win.h"

#ifndef HX_VERSION
#define HX_VERSION "dev"
#endif

namespace inst {

std::wstring selectArgs;

static DWORD fnv(const std::string &s) {
  DWORD h = 2166136261u;
  for (unsigned char c : s) h = (h ^ c) * 16777619u;
  return h;
}

std::wstring id() {
  std::wstring d = win::widen(win::dataDir());
  CharLowerBuffW(&d[0], (DWORD)d.size());
  return std::to_wstring(fnv(win::narrow(d)));
}

DWORD buildId() { return fnv(HX_VERSION " " __DATE__ " " __TIME__) | 1; }

HWND findServer() { return FindWindowW(SERVER_CLASS, id().c_str()); }

bool ask(HWND h, UINT msg, WPARAM wp, DWORD_PTR &result, UINT timeoutMs) {
  result = 0;
  return h && SendMessageTimeoutW(h, msg, wp, 0, SMTO_ABORTIFHUNG, timeoutMs, &result);
}

bool claim() {
  static HANDLE m = nullptr;
  if (!m) m = CreateMutexW(nullptr, FALSE, (L"Local\\HXBridge-" + id()).c_str());
  DWORD r = m ? WaitForSingleObject(m, 0) : WAIT_FAILED;
  return r == WAIT_OBJECT_0 || r == WAIT_ABANDONED;
}

template <class T>
struct Com {
  T *p = nullptr;
  ~Com() {
    if (p) p->Release();
  }
  T *operator->() { return p; }
  T **operator&() { return &p; }
};

static bool viaExplorer(const wchar_t *exe, const std::wstring &args) {
  Com<IShellWindows> wins;
  Com<IDispatch> desk, bg, app;
  Com<IServiceProvider> sp;
  Com<IShellBrowser> br;
  Com<IShellView> view;
  Com<IShellFolderViewDual> dual;
  Com<IShellDispatch2> sh;
  if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&wins)))) return false;
  VARIANT loc{}, empty{};
  loc.vt = VT_I4;
  loc.lVal = CSIDL_DESKTOP;
  long hwnd = 0;
  if (wins->FindWindowSW(&loc, &empty, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &desk) != S_OK || !desk.p) return false;
  if (FAILED(desk->QueryInterface(IID_PPV_ARGS(&sp))) || FAILED(sp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&br))) ||
      FAILED(br->QueryActiveShellView(&view)) || FAILED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&bg))) ||
      FAILED(bg->QueryInterface(IID_PPV_ARGS(&dual))) || FAILED(dual->get_Application(&app)) || FAILED(app->QueryInterface(IID_PPV_ARGS(&sh))))
    return false;
  VARIANT a{}, dir{}, op{}, show{};
  a.vt = VT_BSTR;
  a.bstrVal = SysAllocString(args.c_str());
  show.vt = VT_I4;
  show.lVal = SW_HIDE;
  BSTR file = SysAllocString(exe);
  bool ok = SUCCEEDED(sh->ShellExecute(file, a, dir, op, show));
  SysFreeString(file);
  SysFreeString(a.bstrVal);
  return ok;
}

bool launchBackground() {
  wchar_t exe[MAX_PATH];
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  std::wstring args = L"--background" + selectArgs;
  HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  bool ok = viaExplorer(exe, args);
  if (SUCCEEDED(co)) CoUninitialize();
  if (ok) return true;
  // No Explorer (a server session, CI): start it directly, outside the caller's job if that is allowed.
  std::wstring cmd = L"\"" + std::wstring(exe) + L"\" " + args;
  for (DWORD flags : {(DWORD)CREATE_BREAKAWAY_FROM_JOB, (DWORD)0}) {
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, &cmd[0], nullptr, nullptr, FALSE, flags | DETACHED_PROCESS, nullptr, nullptr, &si, &pi)) continue;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
  }
  return false;
}

}  // namespace inst

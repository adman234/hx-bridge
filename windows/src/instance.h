#pragma once
// One bridge per data folder, shared by everything that needs the Stomp: the window, and one
// "hx-bridge.exe --stdio" per Claude session. They find it by its hidden window and talk to it with
// the messages below, so nothing has to guess whether a port belongs to this program.
#include <windows.h>

#include <string>

namespace inst {

static const wchar_t *const SERVER_CLASS = L"HXBridgeServer";
enum : UINT {
  MSG_CLIENT = WM_APP + 10,  // wParam = process id: stay up while it runs. Returns the port (0 = quitting)
  MSG_LIVE,                  // returns Live
  MSG_SHOW,                  // show the window
  MSG_BUILD,                 // returns buildId()
};
enum Live { NO_STOMP = 0, LIVE = 1, CONNECTING = 2 };

std::wstring id();       // names the data folder in window titles and the mutex
DWORD buildId();         // differs between builds
HWND findServer();       // the running bridge's hidden window, or null
bool ask(HWND h, UINT msg, WPARAM wp, DWORD_PTR &result, UINT timeoutMs = 4000);

// Becomes the one bridge for this data folder (true), or false when another one holds it.
bool claim();
// Starts the bridge in the background. Explorer starts it, so it isn't part of the caller's process
// tree or app container: Claude closing one session can't take it away from another.
bool launchBackground();

// The options this process was started with that select a bridge (--data, --port), quoted.
extern std::wstring selectArgs;

}  // namespace inst

int runStdio();  // hx-bridge.exe --stdio (stdio.cpp)

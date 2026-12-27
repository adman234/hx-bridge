#pragma once
// Windows-only pieces shared by the files in windows/src.
#include <string>

namespace win {

// %APPDATA%\hx-bridge (or --data DIR): settings.ini, the undo log, models.tsv, the catalog, the log file.
const std::string &dataDir();  // UTF-8, no trailing backslash
void setDataDir(const std::string &dir);

// Listening address. LAN access off: 127.0.0.1 only. On: every IPv4 address, and clients other than
// this PC need the token (cookie, "Authorization: Bearer", or ?t= once).
struct Listen {
  int port;
  bool lan;
  std::string token;
};
Listen listen();
void setLan(bool on);         // saved; the server restarts on the new address from the main loop
void newToken();              // saved; LAN clients must use the new one
bool restartPending();        // setLan asked for a server restart
void clearRestartPending();
int portOverride();           // --port (0 = none)
void setPortOverride(int p);
std::string lanAddress();     // this PC's main IPv4 address ("" if none)
std::string localUrl();       // http://127.0.0.1:port/
std::string lanUrl();         // http://<lan ip>:port/?t=<token> ("" when LAN access is off)

// Request checks (webserver.cpp). Returns 0 to allow, or the HTTP status to refuse with (why = text).
// setCookie: the request carried a valid ?t= token; the response should store it as a cookie.
struct Access {
  const char *host, *origin, *remote, *authorization, *cookie, *query, *secFetchSite;
};
int checkAccess(const Access &a, std::string &why, bool &setCookie);

// The HX Edit process is running.
bool hxEditRunning();

// Starts this exe again (with the same arguments) and quits; used by ESP.restart().
void restartSelf();
// Ask the main loop to quit (closes the Stomp's channels first).
void requestQuit();

// Keep running and start with Windows: HKCU\...\Run value "HX Bridge". Without it the bridge quits
// when nothing uses it (main_win.cpp, idle()).
bool autostart();
bool setAutostart(bool on, std::string &message);

// Settings saved in settings.ini under "win.": autorel = hand the Stomp to HX Edit when it starts.
bool autoRelease();
void setAutoRelease(bool on);

std::wstring widen(const std::string &s);
std::string narrow(const std::wstring &s);

}  // namespace win

// The web server (webserver.cpp): starts or restarts civetweb on win::listen().
void webServerStart();
void webServerStop();
bool webServerRunning();
bool webPagesOpen();  // a page (or the phone app) is connected

namespace usbh {
// Windows extras (usb_winusb.cpp).
void requestRelease();  // hand the Stomp to HX Edit: the bridge task closes the channels, then lets go
void takeBack();        // open the Stomp again
bool released();
bool busy();            // the Stomp is there, but another program (HX Edit) has it open
bool present();         // a Stomp is plugged in (whoever has it)
}  // namespace usbh

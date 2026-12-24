#pragma once
// What the shared bridge code (web.cpp) asks of the platform it runs on. The ESP32 build has these
// in esp32.cpp (Wi-Fi, OTA update); the Windows build in windows/src/platform_win.cpp (USB release
// for HX Edit, LAN access).
#include <ArduinoJson.h>

class AsyncWebServer;

// Adds the platform's fields to the status message ("plat" names the platform).
void platformStatus(JsonDocument &d);
// Registers the routes only this platform has.
void platformRoutes(AsyncWebServer &server);
// Called from webLoop().
void platformLoop();

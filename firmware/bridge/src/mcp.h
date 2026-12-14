#pragma once
// MCP endpoint at /mcp (see mcp.cpp).
#include <ESPAsyncWebServer.h>
void mcpBegin(AsyncWebServer &server);
// On/off switch for /mcp, kept in Preferences namespace "hx" key "mcp" (default on).
bool mcpEnabled();
void mcpSetEnabled(bool on);

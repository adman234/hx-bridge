#pragma once
#include <Arduino.h>

void webBegin();
void webLoop();
// Broadcasts a JSON message to every WebSocket client (any task).
void wsBroadcast(const String &json);
// Full snapshots of the state, as sent to a newly connected page.
String statusJson();
String presetsJson();
String presetJson();
String undoJson();     // the undo log, newest first
String globalsJson();  // writable global settings with current values (blocks: HTTP/MCP handlers only)
String irsJson(bool refresh = false);  // {irs: [{slot (from 1), name, md5}]}; refresh re-reads the Stomp

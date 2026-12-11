#pragma once
// The protocol task: keeps the Stomp connected, mirrors its state and runs commands from the
// web page. Only the edit buffer is touched (preset/snapshot select, block on/off, params);
// nothing here writes stored presets.
#include <Arduino.h>

// C_DEBUG: a = channel (0 cfg, 1 editor, 2 notify), b = 0 reopen now, 1 stop its keepalives,
// 2 restart the bridge at once without closing the channels (simulates a crash).
enum CmdKind : uint8_t { C_SELECT, C_SNAP, C_TOGGLE, C_PARAM, C_REFRESH, C_DEBUG, C_SHUTDOWN, C_RAW, C_REQ, C_ECHOBLOB };
// Debug: bytes for C_RAW (a = length); set by the web handler before queueing the command.
extern uint8_t rawBuf[64];
// Dev: C_ECHOBLOB reads the edit buffer (op 22) and writes it back unchanged (op 21): a test
// of chunked sends that leaves the preset as it was.
// Dev: C_REQ sends one request (a = channel 0 cfg / 1 editor, b = op) with rawBuf as its
// msgpack args (v = length, 0 = none). The result lands in reqReply* when reqDone == reqId.
extern volatile uint32_t reqId, reqDone;
extern int reqStatus;
extern uint8_t reqReply[6144];
extern size_t reqReplyLen;

struct Cmd {
  CmdKind kind;
  int16_t a = 0, b = 0;  // select: a = position; snap: a = n; toggle: a = slot, b = on; param: a = slot, b = index
  float v = 0;
};

void bridgeBegin();
bool bridgeCommand(const Cmd &c);
// Closes every channel before a planned restart; returns when done or after timeoutMs.
void bridgeShutdown(uint32_t timeoutMs);

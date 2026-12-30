#pragma once
// The protocol task: keeps the Stomp connected, mirrors its state and runs commands from the
// web page and MCP. Writes to stored presets and global settings go through store.h, which
// keeps what they replace in the undo log first.
#include <Arduino.h>
#include "store.h"

// C_DEBUG: a = channel (0 cfg, 1 editor, 2 notify), b = 0 reopen now, 1 stop its keepalives,
// 2 restart the bridge at once without closing the channels (simulates a crash).
enum CmdKind : uint8_t {
  C_SELECT, C_SNAP, C_TOGGLE, C_PARAM, C_REFRESH, C_DEBUG, C_SHUTDOWN, C_RAW, C_REQ, C_ECHOBLOB,
  C_ADD,    // a = slot (empty, 1-8 path A, 11-18 path B), b = model id
  C_MODEL,  // a = slot, b = model id
  C_DEL,    // a = slot
  C_MOVE,   // a = from slot, b = to slot (an occupied target swaps the two blocks)
  C_SNAPNAME,  // a = snapshot, name = its new name (edit buffer)
  // Stored presets (setlist 0). Every one checks that the target still holds the preset the
  // caller saw (expect = its name now) and keeps the old content in the undo log first.
  C_PSAVE,    // a = position: save the edit buffer there as name
  C_PRENAME,  // a = position, name = the new name
  C_PCOPY,    // a = from, b = to, name = new name (empty: the source's); expect = name at "to"
  C_PSWAP,    // a, b; expect = name at a, name = name at b
  C_PREAD,    // a = position: blob into xferBlob (for PC backups)
  C_PWRITE,   // a = position, name, expect: write xferBlob there (restore from a PC backup)
  C_PREVIEW,  // a = position: load that preset if it isn't, then replace its edit buffer with xferBlob (op 21; nothing saved)
  C_UNDO,     // v = undo entry (0 = the newest one not undone)
  C_GSET,     // a = global setting id (must be in store's table), v = value
  C_GREAD,    // a = global setting id: result msg "id vtype value"
  C_GALL,     // read every global setting at once (op 85) into globalCache()
  // IRs. A slot that holds an IR is only replaced or deleted when expect = its name, and not
  // while a stored preset uses it unless b = 1 (that scan reads every preset: about 20 s).
  C_IRLIST,   // refresh the IR list (irCache())
  C_IRPUT,    // a = IR slot, name, expect (empty for an empty slot): import xferBlob (8192 B)
  C_IRDEL,    // a = IR slot, expect
};
// Snapshot names: 10 characters at most, the length of the Stomp's own "SNAPSHOT 1".
static const int SNAPNAME_MAX = 10;
// The scratch slot for experiments ("CLAUDE TEST").
static const int SCRATCH_POS = 13;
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
extern uint8_t *upBlob;  // dev: blob for the next C_ECHOBLOB (malloc'd; the bridge frees it)
extern size_t upBlobLen;
extern uint16_t reqPad;  // C_REQ: >0 = args {107: 0, 120: <reqPad x's>} (long-request test)

struct Cmd {
  CmdKind kind;
  int16_t a = 0, b = 0;  // select: a = position; snap: a = n; toggle: a = slot, b = on; param: a = slot, b = index
  float v = 0;
  uint16_t id = 0;  // nonzero: the result is kept for bridgeWait()
  char name[64] = "";    // preset names: 16 characters at most (cleanName); IR names up to 63
  char expect[64] = "";
};
// C_PREAD / C_PWRITE: one blob at a time (malloc'd; whoever takes it frees it).
extern uint8_t *xferBlob;
extern size_t xferLen;
// Preset names: printable ASCII, at most 16 characters (the Stomp's limit). Returns false if
// nothing usable is left.
bool cleanName(const char *in, char *out, size_t cap, size_t maxLen = 16);
// The IR list as last read from the Stomp (-1 = not read yet). Copies under the lock.
int irCache(store::IrInfo *out, int max);
// The global settings as the last C_GALL read them (count; 0 before the first read).
int globalCache(store::GlobalVal *out, int max);
uint16_t bridgeNextId();
// Waits for the result of the command with this id: false on timeout. status < 0 = failed.
bool bridgeWait(uint16_t id, uint32_t timeoutMs, int &status, String &msg);

// Queues c and waits for its result (for HTTP/MCP handlers; keeps the watchdog fed). false =
// queue full or no answer in time (msg says which).
bool bridgeRun(Cmd c, uint32_t timeoutMs, int &status, String &msg);

void bridgeBegin();
bool bridgeCommand(const Cmd &c);
// Closes every channel before a planned restart; returns when done or after timeoutMs.
void bridgeShutdown(uint32_t timeoutMs);
// ESP32: how long the task watchdog has been waiting for a hung task, 0 = all fine (see esp32.cpp).
uint32_t hungSeconds();
void watchdogBegin();

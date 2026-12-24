#pragma once
// Stored presets, global settings and the undo log.
//
// Every write to a stored preset or a global setting first saves what it replaces in the undo
// log on LittleFS (/undo, the newest UNDO_KEEP entries), so any change can be put back with
// undo(), including an undo itself. All functions here talk to the Stomp, so call them only
// from the bridge task (through a bridge command).
#include <Arduino.h>

namespace store {

// The ESP32 keeps 40 entries in its flash; the Windows build keeps more (HX_UNDO_KEEP).
#ifndef HX_UNDO_KEEP
#define HX_UNDO_KEEP 40
#endif
static const int UNDO_KEEP = HX_UNDO_KEEP;
static const size_t MAX_BLOB = 12000;

enum UndoKind : uint8_t { U_PRESET = 1, U_GLOBAL = 2, U_IR = 3 };

struct UndoInfo {
  uint32_t seq;
  uint32_t group;    // entries written by one operation (a swap writes two) share it
  uint8_t kind;      // UndoKind
  int16_t pos;       // U_PRESET: setlist 0 position; U_IR: IR slot (0-based)
  uint16_t id;       // U_GLOBAL: setting id
  char name[20];     // U_PRESET: the preset name that was replaced; U_IR: the IR name, cut short (the
                     //   payload holds the full name, IR_NAME bytes, then the IR_BYTES samples)
  char what[40];     // what the change was, e.g. "save over" or "rename to X"
  uint32_t len;      // payload bytes (U_PRESET: the blob; U_IR: 0 = the slot was empty)
  uint8_t vtype;     // U_GLOBAL: 0 int, 1 float, 2 bool
  float value;       // U_GLOBAL: the old value
  bool undone;       // already put back
};

void begin();  // mounts nothing; scans /undo (call after LittleFS is mounted)

// Reads a stored preset's blob (op 4 inside op 255 ... 254). *blob is malloc'd: free it.
// Returns 0 or a negative error.
int read(int pos, uint8_t **blob, size_t *len);
// Writes a whole blob into a slot (op 8) and waits until the Stomp says it's stored.
int write(int pos, const char *name, const uint8_t *blob, size_t len);
// Renames a stored preset (op 6).
int rename(int pos, const char *name);
// Saves the edit buffer into a slot (op 71).
int saveEdit(int pos, const char *name);

// Undo log. remember() reads the slot and keeps it; false (and nothing written) if that fails.
bool remember(int pos, const char *curName, const char *what);
bool rememberGlobal(uint16_t id, uint8_t vtype, float old, const char *what);
int listUndo(UndoInfo *out, int max);  // newest first
// Entries remembered between these belong to one operation and are undone together.
void beginGroup();
void endGroup();
// Puts back entry seq and the rest of its group (0 = the newest change not undone yet). The current state is remembered
// first, so an undo can itself be undone. msg gets a one-line result.
int undo(uint32_t seq, char *msg, size_t cap);

// Global settings (op 24 read, op 25 write).
int readGlobal(uint16_t id, uint8_t *vtype, float *value);
int writeGlobal(uint16_t id, uint8_t vtype, float value);
// op 85: every global setting in one reply (ids 0-136, 150-164, 190-203; unset ones are left
// out). Returns the count or a negative error.
struct GlobalVal {
  uint16_t id;
  uint8_t vtype;  // 0 int, 1 float, 2 bool
  float value;
};
int readAllGlobals(GlobalVal *out, int max);

// Global settings the bridge may write: only these (known id, type and range; the Stomp XL's
// Global Settings screens, mapped knob by knob). Any id can be read.
struct GlobalDef {
  uint16_t id;
  const char *name;   // as the Stomp's screen names it
  uint8_t vtype;      // 0 int, 1 float, 2 bool
  float min, max;
  const char *unit;
  const char *group;  // the Global Settings submenu
  const char *choices;  // comma-separated labels for min..max (bool: off,on), or nullptr for a number
  float step;         // float values are rounded to this (0 = any)
};
const GlobalDef *globalDef(uint16_t id);
const GlobalDef *globalDefs(int *n);
// The label for value v ("" when the def has no choices or v is out of range).
const char *globalLabel(const GlobalDef *d, float v, char *out, size_t cap);
// The value for a label (case-insensitive); false when no choice matches.
bool globalChoice(const GlobalDef *d, const char *label, float *v);
// "Name = label" or "Name = 12.3 unit" for messages.
void globalDescribe(const GlobalDef *d, float v, char *out, size_t cap);

// Impulse responses. The Stomp stores IR_SLOTS fixed-length IRs of IR_SAMPLES float32 samples
// (48 kHz); presets refer to one by the md5 of those 8192 bytes, not by its slot. op 11 reads an
// IR's samples back (found in HX Edit's backup, 2026-12-11), so imports and deletes are undoable.
static const int IR_SLOTS = 128;
static const int IR_SAMPLES = 2048;
static const size_t IR_BYTES = IR_SAMPLES * 4;
static const int IR_NAME = 64;  // with the NUL
struct IrInfo {
  int16_t slot;
  char name[IR_NAME];
  char md5[33];
};
int irList(IrInfo *out, int max);  // op 13: the stored IRs, or a negative error
// op 9: stores 8192 bytes of float32 samples (little-endian) into a slot.
int irImport(int slot, const char *name, const uint8_t *data);
int irDelete(int slot);  // op 15
// op 12 + op 11: reads a stored IR (name and samples). 1 = the slot is empty, 0 = read, <0 = error.
int irRead(int slot, char *name, size_t nameCap, uint8_t *data);
// Keeps an IR slot's current content (or that it is empty) in the undo log. False if that fails.
// knownEmpty: the caller's IR list shows the slot empty, so nothing is read.
bool rememberIr(int slot, const char *what, bool knownEmpty = false);

// Called by the bridge for every notification (async completions: 1 and 20).
void onNotify(int ev, uint16_t tx, int status);

}  // namespace store

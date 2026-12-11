#pragma once
// Stored presets, global settings and the undo log.
//
// Every write to a stored preset or a global setting first saves what it replaces in the undo
// log on LittleFS (/undo, the newest UNDO_KEEP entries), so any change can be put back with
// undo(), including an undo itself. All functions here talk to the Stomp, so call them only
// from the bridge task (through a bridge command).
#include <Arduino.h>

namespace store {

static const int UNDO_KEEP = 40;
static const size_t MAX_BLOB = 12000;

enum UndoKind : uint8_t { U_PRESET = 1, U_GLOBAL = 2 };

struct UndoInfo {
  uint32_t seq;
  uint32_t group;    // entries written by one operation (a swap writes two) share it
  uint8_t kind;      // UndoKind
  int16_t pos;       // U_PRESET: setlist 0 position
  uint16_t id;       // U_GLOBAL: setting id
  char name[20];     // U_PRESET: the preset name that was replaced
  char what[40];     // what the change was, e.g. "save over" or "rename to X"
  uint32_t len;      // U_PRESET: blob bytes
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

// Global settings the bridge may write: only these (known id, type and safe range). Any id can
// be read. More get added once the Stomp's own Global Settings screens are mapped to ids.
struct GlobalDef {
  uint16_t id;
  const char *name;
  uint8_t vtype;  // 0 int, 1 float, 2 bool
  float min, max;
  const char *unit;
};
const GlobalDef *globalDef(uint16_t id);
const GlobalDef *globalDefs(int *n);

// Impulse responses. The Stomp stores IR_SLOTS fixed-length IRs of IR_SAMPLES float32 samples
// (48 kHz); presets refer to one by the md5 of those 8192 bytes, not by its slot. The Stomp has
// no known way to read an IR's samples back, so a deleted IR can't be put back by the bridge.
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

// Called by the bridge for every notification (async completions: 1 and 20).
void onNotify(int ev, uint16_t tx, int status);

}  // namespace store

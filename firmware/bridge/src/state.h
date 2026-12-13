#pragma once
// Device state as the bridge knows it, kept from replies and notifications.
// Written by the protocol task, read by the web server; guard every access with lock().
#include <Arduino.h>

namespace st {

static const int MAX_PRESETS = 128, MAX_BLOCKS = 20, MAX_PARAMS = 32, NSNAP = 4;
// Controller number of "Snapshot" in a preset's controller assignments (blob key 4); 1-2 are EXP 1-2, 3-10 footswitches.
static const int SNAPSHOT_CTL = 12;
enum VType : uint8_t { V_INT, V_FLOAT, V_BOOL };

struct Param {
  uint8_t t;  // VType, as the device encoded it
  float v;
};

struct Block {
  uint8_t slot;    // index in the preset's chain list (key 0.22); the "98" of every block op
  uint16_t model;  // numeric model id (20.24.25)
  bool on;         // 20.10
  bool pathB;      // after the split (lower path)
  uint8_t np;      // ordinary params (11.3); values after these are "@" params (op 30 with 29: false)
  uint8_t n;       // all values (11.2)
  Param p[MAX_PARAMS];
  // Dual blocks (amp+cab, cab+cab, ...; 24.23 true): the second model (24.26) and its values
  // (key 12). Its params are addressed as k = HALF2 + index everywhere (web, MCP, op 30 26: 1).
  uint16_t model2;  // 0 = not a dual block
  uint8_t np2, n2;
  Param p2[MAX_PARAMS];
  bool special;     // slot kind 7 (looper and the like): model in key 8, values in key 7
  uint8_t io;       // IO_*: the fixed input / output / split / merge slots (not counted as blocks)
};
enum : uint8_t { IO_NONE, IO_INPUT, IO_OUTPUT, IO_SPLIT, IO_JOIN };
static const int NIO = 4;
static const int HALF2 = 64;
inline Param *param(Block &b, int k) {
  if (k >= HALF2) return k - HALF2 < b.n2 ? &b.p2[k - HALF2] : nullptr;
  return k >= 0 && k < b.n ? &b.p[k] : nullptr;
}

// One snapshot-controlled param: its value in each snapshot (k as in Block: HALF2 + i = second model).
struct SnapCtl {
  uint8_t slot, k;
  float v[NSNAP];
};
static const int MAX_SNAPCTL = 32;

struct State {
  bool usb = false;
  bool cfgUp = false, editorUp = false, notifyUp = false;
  bool stuck = false;  // attached, but no channel has answered for a while: needs a USB replug
  int presetCount = 0;
  char presets[MAX_PRESETS][26] = {};
  bool havePreset = false, loading = false;
  int setlist = 0, pos = -1, snap = 0;
  char name[32] = "";
  float tempo = 0;
  char snaps[NSNAP][20] = {};
  int nblocks = 0;
  Block blocks[MAX_BLOCKS];
  // Input (slot 0), output (9), split (10), merge (19): params only (op 30 by slot, like blocks).
  int nio = 0;
  Block io[NIO];
  // Every snapshot, not just the current one: block on/off (bit = slot) and the snapshot-controlled
  // values, for the page's snapshot comparison. Kept current for the current snapshot as things change.
  bool haveSnapOn = false;
  uint32_t snapOn[NSNAP] = {};
  int nsnapctl = 0;
  SnapCtl snapctl[MAX_SNAPCTL];
};
// Call with the lock held, after a block's on/off or a param changed in the current snapshot.
void noteSnapOn(int slot, bool on);
void noteSnapValue(int slot, int k, float v);

extern State S;
void lock();
void unlock();
Block *findBlock(int slot);  // blocks and the I/O slots; call with the lock held

}  // namespace st

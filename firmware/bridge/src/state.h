#pragma once
// Device state as the bridge knows it, kept from replies and notifications.
// Written by the protocol task, read by the web server; guard every access with lock().
#include <Arduino.h>

namespace st {

static const int MAX_PRESETS = 128, MAX_BLOCKS = 20, MAX_PARAMS = 32, NSNAP = 4;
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
};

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
};

extern State S;
void lock();
void unlock();
Block *findBlock(int slot);  // call with the lock held

}  // namespace st

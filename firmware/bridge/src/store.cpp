#include "store.h"

#include <LittleFS.h>
#include <math.h>
#include <strings.h>

#include <algorithm>
#include <functional>
#include <vector>

#include "hxproto.h"
#include "log.h"
#include "models.h"
#include "mp.h"
#include "state.h"

namespace store {

static const uint32_t MAGIC = 0x32555848;  // "HXU2"
static const char *DIR = "/undo";
static uint32_t nextSeq = 1;
static uint32_t curGroup = 0;
void beginGroup() { curGroup = nextSeq; }
void endGroup() { curGroup = 0; }
static volatile uint16_t doneTx = 0;
static volatile int doneSt = 0;

void onNotify(int ev, uint16_t tx, int status) {
  if (ev != 1 && ev != 20) return;
  doneSt = status;
  doneTx = tx;
}

// Waits for the async completion (notification 1 or 20) of the last request.
static int waitDone(uint32_t ms) {
  uint16_t tx = hx::lastTx();
  uint32_t t = millis();
  while (doneTx != tx) {
    if (millis() - t > ms) return -1;
    hx::pump(20);
  }
  return doneSt == 0 ? 0 : -10 - doneSt;
}

// A request that may answer "1 = in progress": waits for its completion then.
static int requestDone(hx::Channel &ch, uint8_t op, const hx::ArgsFn &args, uint32_t ms) {
  doneTx = 0;
  int st = hx::request(ch, op, args, ms);
  if (st == 1) return waitDone(ms);
  return st == 0 ? 0 : (st < 0 ? st : -100 - st);
}

static int section(bool begin) {
  return hx::request(hx::cfg, begin ? 255 : 254, [](mpack_writer_t *w) {
    mpack_start_map(w, 0);
    mpack_finish_map(w);
  }, 3000);
}

static void writeName(mpack_writer_t *w, const char *name) {
  mpack_write_str(w, name, strlen(name) + 1);  // with the trailing NUL, as HX Edit sends it
}

int read(int pos, uint8_t **blob, size_t *len) {
  *blob = nullptr;
  *len = 0;
  if (pos < 0 || pos >= st::MAX_PRESETS) return -20;
  if (section(true) < 0) return -21;
  int st = hx::request(hx::cfg, 4, [pos](mpack_writer_t *w) {
    mpack_start_map(w, 3);
    mpack_write_uint(w, 107);
    mpack_write_uint(w, 0);
    mpack_write_uint(w, 108);
    mpack_write_uint(w, pos);
    mpack_write_uint(w, 101);
    mpack_write_uint(w, 2);
    mpack_finish_map(w);
  }, 6000);
  if (st == 0) {
    MpTree t(hx::replyData(), hx::replyLen());
    mpack_node_t b = mpGet(t.root, 104);
    mpack_type_t ty = mpType(b);
    if (ty == mpack_type_str || ty == mpack_type_bin) {
      size_t n = mpack_node_data_len(b);
      uint8_t *p = n && n <= MAX_BLOB ? (uint8_t *)malloc(n) : nullptr;
      if (p) {
        memcpy(p, mpack_node_data(b), n);
        *blob = p;
        *len = n;
      } else st = -22;
    } else st = -23;
  } else if (st > 0) st = -100 - st;
  section(false);
  if (st < 0) logf("store: read %d failed (%d)", pos, st);
  return st;
}

int write(int pos, const char *name, const uint8_t *blob, size_t len) {
  if (pos < 0 || pos >= st::MAX_PRESETS || !blob || !len || len > MAX_BLOB) return -20;
  if (section(true) < 0) return -21;
  int st = requestDone(hx::cfg, 8, [&](mpack_writer_t *w) {
    mpack_start_map(w, 7);
    mpack_write_uint(w, 107);
    mpack_write_uint(w, 0);
    mpack_write_uint(w, 108);
    mpack_write_uint(w, pos);
    mpack_write_uint(w, 109);
    writeName(w, name);
    mpack_write_uint(w, 123);
    mpack_write_bool(w, false);
    mpack_write_uint(w, 124);
    mpack_write_bool(w, false);
    mpack_write_uint(w, 125);
    mpack_write_uint(w, 0);
    mpack_write_uint(w, 110);
    mpack_write_str(w, (const char *)blob, len);  // str16, as HX Edit sends it
    mpack_finish_map(w);
  }, 8000);
  section(false);
  logf("store: wrote %u B into %d as \"%s\" -> %d", (unsigned)len, pos, name, st);
  return st;
}

int rename(int pos, const char *name) {
  if (pos < 0 || pos >= st::MAX_PRESETS) return -20;
  int st = requestDone(hx::cfg, 6, [&](mpack_writer_t *w) {
    mpack_start_map(w, 3);
    mpack_write_uint(w, 107);
    mpack_write_uint(w, 0);
    mpack_write_uint(w, 108);
    mpack_write_uint(w, pos);
    mpack_write_uint(w, 109);
    writeName(w, name);
    mpack_finish_map(w);
  }, 5000);
  logf("store: renamed %d to \"%s\" -> %d", pos, name, st);
  return st;
}

int saveEdit(int pos, const char *name) {
  if (pos < 0 || pos >= st::MAX_PRESETS) return -20;
  int st = requestDone(hx::editor, 71, [&](mpack_writer_t *w) {
    mpack_start_map(w, 3);
    mpack_write_uint(w, 107);
    mpack_write_uint(w, 0);
    mpack_write_uint(w, 108);
    mpack_write_uint(w, pos);
    mpack_write_uint(w, 109);
    writeName(w, name);
    mpack_finish_map(w);
  }, 6000);
  logf("store: saved the edit buffer into %d as \"%s\" -> %d", pos, name, st);
  return st;
}

// ---------------------------------------------------------------- IRs

int irList(IrInfo *out, int max) {
  int st = hx::request(hx::cfg, 13, [](mpack_writer_t *w) {
    mpack_start_map(w, 1);
    mpack_write_uint(w, 101);
    mpack_write_uint(w, 2);
    mpack_finish_map(w);
  }, 5000);
  if (st != 0) return st > 0 ? -100 - st : st;
  MpTree t(hx::replyData(), hx::replyLen());
  mpack_node_t a = mpGet(t.root, 104);
  if (!mpIsArray(a)) return -23;
  int n = 0;
  for (size_t i = 0; i < mpack_node_array_length(a) && n < max; i++) {
    mpack_node_t e = mpack_node_array_at(a, i);
    IrInfo &r = out[n++];
    r.slot = mpInt(mpGet(e, 112), -1);
    mpStr(mpGet(e, 109), r.name, sizeof r.name);
    mpStr(mpGet(e, 104), r.md5, sizeof r.md5);
  }
  return n;
}

// 113: a checksum the Stomp checks (it drops an import quietly if it's wrong, and op 12 reports
// it): the sum of the 2048 samples read as little-endian uint32, modulo 2^32.
static uint32_t irSum(const uint8_t *data) {
  uint32_t tag = 0;
  for (size_t i = 0; i < IR_BYTES; i += 4) tag += (uint32_t)data[i] | (uint32_t)data[i + 1] << 8 | (uint32_t)data[i + 2] << 16 | (uint32_t)data[i + 3] << 24;
  return tag;
}

int irRead(int slot, char *name, size_t nameCap, uint8_t *data) {
  if (slot < 0 || slot >= IR_SLOTS || !data) return -20;
  if (section(true) < 0) return -21;
  // op 12 {112}: {112, 113 checksum, 109 name, 114, 115, 123, 124, 125}, as HX Edit's backup asks
  auto slotArg = [slot](mpack_writer_t *w) {
    mpack_start_map(w, 1);
    mpack_write_uint(w, 112);
    mpack_write_uint(w, slot);
    mpack_finish_map(w);
  };
  int st = hx::request(hx::cfg, 12, slotArg, 4000);
  uint32_t want = 0;
  if (st == 0) {
    MpTree t(hx::replyData(), hx::replyLen());
    mpack_node_t r = mpGet(t.root, 104);  // the reply's result
    mpack_node_t sum = mpGet(r, 113);
    if (nameCap) *name = 0;
    mpStr(mpGet(r, 109), name, nameCap);
    // An empty slot answers status 0 too: {113: 0, 109: "\0", 114: 0, 115: 1}.
    if (mpType(sum) != mpack_type_uint || !name[0] || mpInt(mpGet(r, 114)) == 0) st = 1;
    else want = (uint32_t)mpack_node_u64(sum);
  } else st = st > 0 ? -100 - st : st;
  if (st == 0) {
    // op 11 {112, 101: 2}: {104: the 8192 bytes}
    st = hx::request(hx::cfg, 11, [slot](mpack_writer_t *w) {
      mpack_start_map(w, 2);
      mpack_write_uint(w, 112);
      mpack_write_uint(w, slot);
      mpack_write_uint(w, 101);
      mpack_write_uint(w, 2);
      mpack_finish_map(w);
    }, 6000);
    if (st == 0) {
      MpTree t(hx::replyData(), hx::replyLen());
      mpack_node_t b = mpGet(t.root, 104);
      mpack_type_t ty = mpType(b);
      if ((ty == mpack_type_str || ty == mpack_type_bin) && mpack_node_data_len(b) == IR_BYTES) {
        memcpy(data, mpack_node_data(b), IR_BYTES);
        if (irSum(data) != want) st = -24;  // not what op 12 described
      } else st = -23;
    } else if (st > 0) st = -100 - st;
  }
  section(false);
  if (st < 0) logf("store: read IR %d failed (%d)", slot, st);
  return st;
}

int irImport(int slot, const char *name, const uint8_t *data) {
  if (slot < 0 || slot >= IR_SLOTS || !data) return -20;
  uint32_t tag = irSum(data);
  if (section(true) < 0) return -21;
  int st = requestDone(hx::cfg, 9, [&](mpack_writer_t *w) {
    mpack_start_map(w, 9);
    mpack_write_uint(w, 112);
    mpack_write_uint(w, slot);
    mpack_write_uint(w, 113);
    mpack_write_uint(w, tag);
    mpack_write_uint(w, 109);
    writeName(w, name);
    mpack_write_uint(w, 114);
    mpack_write_uint(w, 1);
    mpack_write_uint(w, 115);
    mpack_write_uint(w, 3);
    mpack_write_uint(w, 123);
    mpack_write_bool(w, false);
    mpack_write_uint(w, 124);
    mpack_write_bool(w, false);
    mpack_write_uint(w, 125);
    mpack_write_uint(w, 0);
    mpack_write_uint(w, 110);
    mpack_write_str(w, (const char *)data, IR_BYTES);  // str16, as HX Edit sends it (like preset blobs)
    mpack_finish_map(w);
  }, 8000);
  section(false);
  logf("store: imported IR \"%s\" into %d -> %d", name, slot, st);
  return st;
}

int irDelete(int slot) {
  if (slot < 0 || slot >= IR_SLOTS) return -20;
  if (section(true) < 0) return -21;
  int st = requestDone(hx::cfg, 15, [&](mpack_writer_t *w) {
    mpack_start_map(w, 1);
    mpack_write_uint(w, 112);
    mpack_write_uint(w, slot);
    mpack_finish_map(w);
  }, 5000);
  section(false);
  logf("store: deleted IR %d -> %d", slot, st);
  return st;
}

// ---------------------------------------------------------------- undo log

static String pathOf(uint32_t seq) {
  char p[32];
  snprintf(p, sizeof p, "%s/%08lu.bin", DIR, (unsigned long)seq);
  return p;
}

// Flash work can take seconds on the ESP32 (opening up to 40 undo files, working out the free
// space), and the Stomp chokes when nobody reads its USB messages for that long: it then stops
// taking anything until its power is cycled (seen 2026-12-24 while it was sending ~10 setting
// notifications a second). So the flash work runs on a helper task while this one, the bridge
// task, keeps reading USB and sending keepalives; it still waits, so the order is unchanged.
// The helper runs on core 1, below the bridge task: the task watchdog (5 s) checks core 0's idle
// task and the web server's task, so neither may be held up by a long job.
static void fsJob(const std::function<void()> &fn) {
#ifdef HX_WINDOWS
  fn();  // files on a PC are quick
#else
  struct Job {
    const std::function<void()> *fn;
    volatile bool done;
  } job{&fn, false};
  auto run = [](void *p) {
    Job *j = (Job *)p;
    (*j->fn)();
    j->done = true;
    vTaskDelete(nullptr);
  };
  if (xTaskCreatePinnedToCore(run, "fs", 8192, &job, 2, nullptr, 1) != pdPASS) {
    fn();
    return;
  }
  while (!job.done) {
    hx::pump(5);
    hx::keepalives();
  }
#endif
}

// What's in the undo log, oldest first (guarded by st::lock), read from flash once at startup.
// Listing used to open every file, in the web server's task: with 40 entries that could take
// longer than the task watchdog allows, and it restarted the XIAO (2026-12-24, list_undo).
static std::vector<UndoInfo> undoIndex;

static void prune() {
  // Keeps the newest UNDO_KEEP entries, and at least 64 KB free.
  for (int round = 0; round < UNDO_KEEP + 8; round++) {
    st::lock();
    size_t count = undoIndex.size();
    uint32_t oldest = count ? undoIndex.front().seq : 0;
    st::unlock();
    if (count <= 1) return;
    if (count <= (size_t)UNDO_KEEP && LittleFS.totalBytes() - LittleFS.usedBytes() >= 64 * 1024) return;
    LittleFS.remove(pathOf(oldest));
    st::lock();
    undoIndex.erase(undoIndex.begin());
    st::unlock();
  }
}

void begin() {
  if (!LittleFS.exists(DIR)) LittleFS.mkdir(DIR);
  File d = LittleFS.open(DIR);
  std::vector<UndoInfo> found;
  if (d) {
    std::vector<String> stale;
    for (File f = d.openNextFile(); f; f = d.openNextFile()) {
      uint32_t m = 0;
      UndoInfo u;
      if (f.read((uint8_t *)&m, 4) != 4 || m != MAGIC || f.read((uint8_t *)&u, sizeof u) != sizeof u) {
        stale.push_back(String(DIR) + "/" + f.name());
        continue;
      }
      u.seq = strtoul(f.name(), nullptr, 10);
      found.push_back(u);
    }
    d.close();
    for (auto &p : stale) LittleFS.remove(p);  // an older entry format, or cut short
  }
  std::sort(found.begin(), found.end(), [](const UndoInfo &a, const UndoInfo &b) { return a.seq < b.seq; });
  nextSeq = found.empty() ? 1 : found.back().seq + 1;
  size_t n = found.size();
  st::lock();
  undoIndex.swap(found);
  st::unlock();
  logf("undo log: %u entries, next %lu", (unsigned)n, (unsigned long)nextSeq);
}

static bool saveEntry(UndoInfo &u, const uint8_t *blob) {
  u.seq = nextSeq++;
  u.group = curGroup ? curGroup : u.seq;
  u.undone = false;
  bool ok = false;
  fsJob([&] {
    File f = LittleFS.open(pathOf(u.seq), "w");
    if (!f) return;
    ok = f.write((const uint8_t *)&MAGIC, 4) == 4 && f.write((const uint8_t *)&u, sizeof u) == sizeof u;
    if (ok && u.len) ok = f.write(blob, u.len) == u.len;
    f.close();
    if (!ok) {
      LittleFS.remove(pathOf(u.seq));
      return;
    }
    st::lock();
    undoIndex.push_back(u);
    st::unlock();
    prune();
  });
  return ok;
}

static bool loadEntry(uint32_t seq, UndoInfo &u, uint8_t **blob) {
  File f = LittleFS.open(pathOf(seq), "r");
  if (!f) return false;
  uint32_t m = 0;
  bool ok = f.read((uint8_t *)&m, 4) == 4 && m == MAGIC && f.read((uint8_t *)&u, sizeof u) == sizeof u;
  if (ok && blob) {
    *blob = nullptr;
    if (u.len) {
      *blob = u.len <= MAX_BLOB || (u.kind == U_IR && u.len == IR_NAME + IR_BYTES) ? (uint8_t *)malloc(u.len) : nullptr;
      ok = *blob && f.read(*blob, u.len) == u.len;
      if (!ok && *blob) {
        free(*blob);
        *blob = nullptr;
      }
    }
  }
  f.close();
  return ok;
}

static void markUndone(uint32_t seq) {
  File f = LittleFS.open(pathOf(seq), "r+");
  if (!f) return;
  UndoInfo u;
  if (f.seek(4) && f.read((uint8_t *)&u, sizeof u) == sizeof u) {
    u.undone = true;
    f.seek(4);
    f.write((const uint8_t *)&u, sizeof u);
  }
  f.close();
  st::lock();
  for (auto &e : undoIndex)
    if (e.seq == seq) e.undone = true;
  st::unlock();
}

bool remember(int pos, const char *curName, const char *what) {
  uint8_t *blob;
  size_t len;
  if (read(pos, &blob, &len) != 0) return false;
  UndoInfo u = {};
  u.kind = U_PRESET;
  u.pos = pos;
  strlcpy(u.name, curName, sizeof u.name);
  strlcpy(u.what, what, sizeof u.what);
  u.len = len;
  bool ok = saveEntry(u, blob);
  free(blob);
  if (ok) logf("undo #%lu: kept position %d \"%s\" (%u B) before: %s", (unsigned long)u.seq, pos, u.name, (unsigned)len, what);
  else logf("undo: could not keep position %d (LittleFS full?)", pos);
  return ok;
}

bool rememberGlobal(uint16_t id, uint8_t vtype, float old, const char *what) {
  UndoInfo u = {};
  u.kind = U_GLOBAL;
  u.id = id;
  u.vtype = vtype;
  u.value = old;
  strlcpy(u.what, what, sizeof u.what);
  return saveEntry(u, nullptr);
}

bool rememberIr(int slot, const char *what, bool knownEmpty) {
  static const size_t PAYLOAD = IR_NAME + IR_BYTES;
  uint8_t *p = (uint8_t *)calloc(1, PAYLOAD);
  if (!p) return false;
  int st = knownEmpty ? 1 : irRead(slot, (char *)p, IR_NAME, p + IR_NAME);
  UndoInfo u = {};
  u.kind = U_IR;
  u.pos = slot;
  strlcpy(u.what, what, sizeof u.what);
  bool ok = false;
  if (st >= 0) {
    if (st == 0) strlcpy(u.name, (const char *)p, sizeof u.name);
    u.len = st == 0 ? PAYLOAD : 0;
    ok = saveEntry(u, p);
  }
  free(p);
  if (ok) logf("undo #%lu: kept IR slot %d (%s) before: %s", (unsigned long)u.seq, slot, u.len ? u.name : "empty", what);
  else logf("undo: could not keep IR slot %d (%d)", slot, st);
  return ok;
}

int listUndo(UndoInfo *out, int max) {
  int n = 0;
  st::lock();
  for (size_t i = undoIndex.size(); i > 0 && n < max; i--) out[n++] = undoIndex[i - 1];
  st::unlock();
  return n;
}

static void nameAt(int pos, char *out, size_t cap) {
  st::lock();
  strlcpy(out, pos >= 0 && pos < st::S.presetCount ? st::S.presets[pos] : "", cap);
  st::unlock();
}

static int undoOne(const UndoInfo &u, const uint8_t *blob, const char *what, char *msg, size_t cap) {
  int st = -1;
  if (u.kind == U_PRESET) {
    char cur[26];
    nameAt(u.pos, cur, sizeof cur);
    if (!remember(u.pos, cur, what)) {
      snprintf(msg, cap, "could not back up position %d first; nothing changed", u.pos);
      return -1;
    }
    st = write(u.pos, u.name, blob, u.len);
    if (st == 0) snprintf(msg, cap, "preset %d \"%s\"", u.pos + 1, u.name);
    else snprintf(msg, cap, "writing position %d failed (%d)", u.pos, st);
  } else if (u.kind == U_GLOBAL) {
    uint8_t vt;
    float cur;
    if (readGlobal(u.id, &vt, &cur) == 0) rememberGlobal(u.id, vt, cur, what);
    st = writeGlobal(u.id, u.vtype, u.value);
    const GlobalDef *gd = globalDef(u.id);
    const char *gn = gd ? gd->name : models::globalName(u.id);
    if (st == 0 && gd) globalDescribe(gd, u.value, msg, cap);
    else if (st == 0 && gn) snprintf(msg, cap, "%s = %g", gn, u.value);
    else if (st == 0) snprintf(msg, cap, "global setting %u = %g", u.id, u.value);
    else snprintf(msg, cap, "writing global setting %u failed (%d)", u.id, st);
  } else if (u.kind == U_IR) {
    if (!rememberIr(u.pos, what)) {
      snprintf(msg, cap, "could not back up IR slot %d first; nothing changed", u.pos + 1);
      return -1;
    }
    if (u.len == IR_NAME + IR_BYTES && blob) {
      char nm[IR_NAME];
      strlcpy(nm, (const char *)blob, sizeof nm);
      st = irImport(u.pos, nm, blob + IR_NAME);
      if (st == 0) snprintf(msg, cap, "IR %d \"%s\"", u.pos + 1, nm);
      else snprintf(msg, cap, "importing IR %d failed (%d)", u.pos + 1, st);
    } else {
      st = irDelete(u.pos);  // the slot was empty before
      if (st == 0) snprintf(msg, cap, "IR slot %d emptied", u.pos + 1);
      else snprintf(msg, cap, "emptying IR slot %d failed (%d)", u.pos + 1, st);
    }
  }
  if (st == 0) fsJob([&] { markUndone(u.seq); });
  return st;
}

int undo(uint32_t seq, char *msg, size_t cap) {
  static UndoInfo list[UNDO_KEEP];
  int n = listUndo(list, UNDO_KEEP);
  int at = -1;
  for (int i = 0; i < n && at < 0; i++) {
    if (seq ? list[i].seq == seq : (!list[i].undone && strncmp(list[i].what, "undo #", 6) != 0)) at = i;
  }
  // (with no seq: the newest change not undone; entries made by an undo are skipped, so
  // repeated undos walk back through the history instead of redoing)
  if (at < 0) {
    if (seq) snprintf(msg, cap, "undo entry #%lu not found", (unsigned long)seq);
    else snprintf(msg, cap, "nothing to undo");
    return -1;
  }
  uint32_t group = list[at].group;
  char what[40];
  snprintf(what, sizeof what, "undo #%lu", (unsigned long)list[at].seq);
  int len = snprintf(msg, cap, "put back");
  int st = 0, done = 0;
  beginGroup();
  for (int i = n - 1; i >= 0; i--) {  // oldest first
    if (list[i].group != group || list[i].undone) continue;
    UndoInfo u;
    uint8_t *blob = nullptr;
    char part[90];
    bool loaded = false;
    fsJob([&] { loaded = loadEntry(list[i].seq, u, &blob); });
    if (!loaded) {
      snprintf(part, sizeof part, "entry #%lu unreadable", (unsigned long)list[i].seq);
      st = -1;
    } else {
      int r = undoOne(u, blob, what, part, sizeof part);
      if (r != 0) st = r;
      else done++;
    }
    free(blob);
    if (len < (int)cap) len += snprintf(msg + len, cap - len, "%s %s", done + (st != 0) > 1 ? ";" : "", part);
  }
  endGroup();
  if (len < (int)cap) snprintf(msg + len, cap - len, " (undo #%lu)", (unsigned long)list[at].seq);
  return done ? (st == 0 ? 0 : -2) : (st ? st : -1);
}

// ---------------------------------------------------------------- global settings

// Ids, types and ranges were mapped on the Stomp XL itself: every Global Settings knob swept end to end
// while notification 22 logged the id and value (docs/protocol-notes.md). Labels are the screen's, in
// knob order from fully left (= min, or false). Global EQ ids follow op 76's value order (checked).
#define OFFON "Off,On"
#define OUTS "Off,MIDI,USB,MIDI/USB"
#define FSFN(n) "TAP/Tuner,Stomp " n ",Bank Up,Bank Down,Preset Up,Preset Down,Snapshot Up,Snapshot Down,All Bypass,Toggle EXP"
static const GlobalDef DEFS[] = {
    {31, "Input Level", 2, 0, 1, "", "Ins/Outs", "Inst,Line", 0},
    {94, "Output Level", 2, 0, 1, "", "Ins/Outs", "Inst,Line", 0},
    {2, "Send/Return L", 2, 0, 1, "", "Ins/Outs", "Inst,Line", 0},
    {3, "Send/Return R", 2, 0, 1, "", "Ins/Outs", "Inst,Line", 0},
    {154, "Return Type", 0, 0, 1, "", "Ins/Outs", "Return,Aux In", 0},
    {153, "USB In 1/2 Trim", 1, -60, 18, "dB", "Ins/Outs", nullptr, 0.1f},
    {158, "Phones Monitor", 0, 1, 2, "", "Ins/Outs", "Main L/R,Send", 0},
    {156, "Volume Controls", 0, 1, 2, "", "Ins/Outs", "Phones,Main+HP", 0},
    {81, "Bypass Type", 2, 0, 1, "", "Preferences", "Analog,DSP", 0},
    {73, "Snapshot Edits", 0, 0, 1, "", "Preferences", "Recall,Discard", 0},
    {65, "Tempo Pitch", 2, 0, 1, "", "Preferences", "Authentic,Transparent", 0},
    {95, "EXP/FS Tip", 2, 0, 1, "", "Preferences", "EXP 1,FS7", 0},
    {96, "EXP/FS Ring", 2, 0, 1, "", "Preferences", "EXP 2,FS8", 0},
    {68, "Tip Polarity", 0, 0, 1, "", "Preferences", "Normal,Inverted", 0},
    {69, "Ring Polarity", 0, 0, 1, "", "Preferences", "Normal,Inverted", 0},
    {27, "Preset Numbering", 2, 0, 1, "", "Preferences", "01A-32D,000-127", 0},  // false = 01A (seen on the screen)
    {103, "Snapshot Reselect", 0, 0, 1, "", "Preferences", "Reload,Toggle Previous", 0},
    {127, "Auto In-Z", 0, 0, 1, "", "Preferences", "First,Enabled", 0},
    {136, "Link Dual Cabs", 0, 0, 1, "", "Preferences", OFFON, 0},
    {17, "Stomp Select", 0, 0, 3, "", "Footswitches", "Off,Touch,Press,Both", 0},
    {19, "Stomp Mode", 0, 0, 1, "", "Footswitches", "4 Switch,6 Switch", 0},
    {18, "Preset Mode", 0, 0, 1, "", "Footswitches", "Momentary,Latching", 0},
    {67, "Snapshot Mode", 0, 0, 2, "", "Footswitches", "Momentary,Latching,Toggle", 0},
    {20, "Up/Down Switches", 0, 0, 2, "", "Footswitches", "Bank,Preset,Snapshot", 0},
    {117, "Swap Up/Down", 0, 0, 1, "", "Footswitches", OFFON, 0},
    {129, "TAP Function", 2, 0, 1, "", "Footswitches", "TAP/Tuner,All Bypass", 0},
    {130, "FS7 Function", 0, 0, 9, "", "Footswitches", FSFN("7"), 0},
    {131, "FS8 Function", 0, 0, 9, "", "Footswitches", FSFN("8"), 0},
    {66, "EXP 1 Position", 0, 0, 2, "", "EXP Pedals", "Snapshot,Preset,Global", 0},
    {71, "EXP 2 Position", 0, 0, 2, "", "EXP Pedals", "Snapshot,Preset,Global", 0},
    {9, "MIDI Base Channel", 0, 0, 16, "", "MIDI/Tempo", "1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,Omni", 0},
    {10, "MIDI Thru", 2, 0, 1, "", "MIDI/Tempo", OFFON, 0},
    {13, "Rx MIDI Clock", 0, 0, 3, "", "MIDI/Tempo", "Off,MIDI,USB,Auto", 0},
    {76, "Tx MIDI Clock", 0, 0, 3, "", "MIDI/Tempo", OUTS, 0},
    {14, "Tempo Select", 0, 0, 2, "", "MIDI/Tempo", "Snapshot,Preset,Global", 0},
    {15, "Global BPM", 1, 30, 240, "BPM", "MIDI/Tempo", nullptr, 0},  // no step: tap tempo sets any value
    {16, "Tempo", 1, 30, 240, "BPM", "MIDI/Tempo", nullptr, 0},
    {11, "USB MIDI", 2, 0, 1, "", "MIDI/Tempo", OFFON, 0},
    {12, "MIDI PC Rx", 0, 0, 3, "", "MIDI/Tempo", OUTS, 0},
    {77, "MIDI PC Tx", 0, 0, 3, "", "MIDI/Tempo", OUTS, 0},
    {25, "LED Rings", 2, 0, 1, "", "Displays", "Off/Brt,Dim/Brt", 0},
    {26, "Tap LED", 2, 0, 1, "", "Displays", OFFON, 0},
    {86, "Tuner Reference", 1, 425, 455, "Hz", "Tuner", nullptr, 1},
    {190, "Global EQ Low Freq", 1, 20, 20000, "Hz", "Global EQ", nullptr, 0},
    {191, "Global EQ Low Q", 1, 0.1f, 10, "", "Global EQ", nullptr, 0},
    {192, "Global EQ Low Gain", 1, -12, 12, "dB", "Global EQ", nullptr, 0},
    {193, "Global EQ Mid Freq", 1, 20, 20000, "Hz", "Global EQ", nullptr, 0},
    {194, "Global EQ Mid Q", 1, 0.1f, 10, "", "Global EQ", nullptr, 0},
    {195, "Global EQ Mid Gain", 1, -12, 12, "dB", "Global EQ", nullptr, 0},
    {196, "Global EQ High Freq", 1, 20, 20000, "Hz", "Global EQ", nullptr, 0},
    {197, "Global EQ High Q", 1, 0.1f, 10, "", "Global EQ", nullptr, 0},
    {198, "Global EQ High Gain", 1, -12, 12, "dB", "Global EQ", nullptr, 0},
    {199, "Global EQ Low Cut", 1, 19.9f, 20100, "Hz", "Global EQ", nullptr, 0},
    {200, "Global EQ High Cut", 1, 19.9f, 20100, "Hz", "Global EQ", nullptr, 0},
    {203, "Global EQ On", 2, 0, 1, "", "Global EQ", OFFON, 0},  // = op 76 key 63 (checked by toggling it)
};
const GlobalDef *globalDef(uint16_t id) {
  for (auto &d : DEFS)
    if (d.id == id) return &d;
  return nullptr;
}
const GlobalDef *globalDefs(int *n) {
  *n = sizeof DEFS / sizeof DEFS[0];
  return DEFS;
}

// The idx-th comma-separated label of d->choices into out; false when there is none.
static bool nthChoice(const GlobalDef *d, int idx, char *out, size_t cap) {
  if (cap) out[0] = 0;
  if (!d || !d->choices || idx < 0) return false;
  const char *p = d->choices;
  for (int i = 0; i < idx; i++) {
    p = strchr(p, ',');
    if (!p) return false;
    p++;
  }
  const char *e = strchr(p, ',');
  size_t n = e ? (size_t)(e - p) : strlen(p);
  if (n >= cap) n = cap - 1;
  memcpy(out, p, n);
  out[n] = 0;
  return true;
}
static int choiceIndex(const GlobalDef *d, float v) { return d->vtype == 2 ? (v != 0) : (int)lroundf(v - d->min); }

const char *globalLabel(const GlobalDef *d, float v, char *out, size_t cap) {
  nthChoice(d, d ? choiceIndex(d, v) : -1, out, cap);
  return out;
}

bool globalChoice(const GlobalDef *d, const char *label, float *v) {
  char c[32];
  for (int i = 0; nthChoice(d, i, c, sizeof c); i++)
    if (!strcasecmp(c, label)) {
      *v = d->vtype == 2 ? (float)(i != 0) : d->min + i;
      return true;
    }
  return false;
}

void globalDescribe(const GlobalDef *d, float v, char *out, size_t cap) {
  char l[32];
  if (*globalLabel(d, v, l, sizeof l)) snprintf(out, cap, "%s = %s", d->name, l);
  else snprintf(out, cap, "%s = %g%s%s", d->name, v, *d->unit ? " " : "", d->unit);
}

int readGlobal(uint16_t id, uint8_t *vtype, float *value) {
  int st = hx::request(hx::editor, 24, [id](mpack_writer_t *w) {
    mpack_start_map(w, 1);
    mpack_write_uint(w, 118);
    mpack_write_uint(w, id);
    mpack_finish_map(w);
  }, 3000);
  if (st != 0) return st < 0 ? st : -100 - st;
  MpTree t(hx::replyData(), hx::replyLen());
  mpack_node_t v = mpGet(mpGet(t.root, 104), 119);
  switch (mpType(v)) {
    case mpack_type_bool: *vtype = 2; *value = mpack_node_bool(v); break;
    case mpack_type_float: case mpack_type_double: *vtype = 1; *value = mpFloat(v); break;
    case mpack_type_int: case mpack_type_uint: *vtype = 0; *value = mpInt(v); break;
    default: *vtype = 3; *value = 0; break;  // nil or something else: not writable
  }
  return 0;
}

static int globalsFrom(mpack_node_t m, GlobalVal *out, int max) {
  // {group: [{id: value}, ...]}; groups 0 DSP (150-164), 1 Global EQ (190-203), 2 System (0-136).
  // Group 3 (the tuner) numbers its own ids from 0, so it is left out.
  if (!mpIsMap(m)) return -23;
  int n = 0;
  for (int g = 0; g <= 2; g++) {
    mpack_node_t a = mpGet(m, g);
    if (!mpIsArray(a)) continue;
    for (size_t i = 0; i < mpack_node_array_length(a) && n < max; i++) {
      mpack_node_t e = mpack_node_array_at(a, i);
      if (!mpIsMap(e) || mpack_node_map_count(e) != 1) continue;
      mpack_node_t k = mpack_node_map_key_at(e, 0), v = mpack_node_map_value_at(e, 0);
      GlobalVal &r = out[n];
      r.id = (uint16_t)mpInt(k);
      switch (mpType(v)) {
        case mpack_type_bool: r.vtype = 2; r.value = mpack_node_bool(v); break;
        case mpack_type_float: case mpack_type_double: r.vtype = 1; r.value = mpFloat(v); break;
        case mpack_type_int: case mpack_type_uint: r.vtype = 0; r.value = mpInt(v); break;
        default: continue;  // nil: not used on this device
      }
      n++;
    }
  }
  return n;
}

int readAllGlobals(GlobalVal *out, int max) {
  int st = hx::request(hx::editor, 85, [](mpack_writer_t *w) {
    mpack_start_map(w, 0);
    mpack_finish_map(w);
  }, 4000);
  if (st != 0) return st < 0 ? st : -100 - st;
  MpTree t(hx::replyData(), hx::replyLen());
  mpack_node_t b = mpGet(t.root, 104);
  mpack_type_t ty = mpType(b);
  if (ty == mpack_type_bin || ty == mpack_type_str) {  // the map comes packed inside a bin, as HX Edit sees it
    MpTree in((const uint8_t *)mpack_node_data(b), mpack_node_data_len(b));
    if (!in.ok) return -24;
    return globalsFrom(in.root, out, max);
  }
  return globalsFrom(b, out, max);
}

int writeGlobal(uint16_t id, uint8_t vtype, float value) {
  if (vtype > 2) return -20;
  int st = hx::request(hx::editor, 25, [&](mpack_writer_t *w) {
    mpack_start_map(w, 2);
    mpack_write_uint(w, 118);
    mpack_write_uint(w, id);
    mpack_write_uint(w, 119);
    if (vtype == 2) mpack_write_bool(w, value != 0);
    else if (vtype == 1) mpack_write_float(w, value);
    else mpack_write_int(w, lroundf(value));
    mpack_finish_map(w);
  }, 3000);
  logf("store: global %u = %g -> %d", id, value, st);
  return st == 0 ? 0 : (st < 0 ? st : -100 - st);
}

}  // namespace store

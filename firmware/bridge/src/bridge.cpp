#include "bridge.h"

#include <ArduinoJson.h>
#include <esp_task_wdt.h>

#include "hxproto.h"
#include "log.h"
#include "crumb.h"
#include "models.h"
#include "store.h"
#include "state.h"
#include "usbhost.h"
#include "web.h"

// The global settings as C_GALL last read them; notification 22 keeps them current.
static store::GlobalVal gvals[200];
static int nG = 0;

namespace st {
State S;
static SemaphoreHandle_t mux = xSemaphoreCreateMutex();
void lock() { xSemaphoreTake(mux, portMAX_DELAY); }
void unlock() { xSemaphoreGive(mux); }
Block *findBlock(int slot) {
  for (int i = 0; i < S.nblocks; i++)
    if (S.blocks[i].slot == slot) return &S.blocks[i];
  for (int i = 0; i < S.nio; i++)
    if (S.io[i].slot == slot) return &S.io[i];
  return nullptr;
}
void noteSnapOn(int slot, bool on) {
  if (!S.haveSnapOn || slot < 0 || slot >= 32 || S.snap < 0 || S.snap >= NSNAP) return;
  if (on) S.snapOn[S.snap] |= 1u << slot;
  else S.snapOn[S.snap] &= ~(1u << slot);
}
void noteSnapValue(int slot, int k, float v) {
  if (S.snap < 0 || S.snap >= NSNAP) return;
  for (int i = 0; i < S.nsnapctl; i++)
    if (S.snapctl[i].slot == slot && S.snapctl[i].k == k) S.snapctl[i].v[S.snap] = v;
}
}  // namespace st

using namespace st;

static QueueHandle_t cmdQ;
static bool needList = false;
static uint32_t currentAt = 0;  // when non-zero: re-read the current preset at this time
static uint32_t lastStats = 0;
static volatile bool shuttingDown = false;  // channels closed for a restart: don't reopen
uint8_t rawBuf[64];
volatile uint32_t reqId = 0, reqDone = 0;
int reqStatus = 0;
uint8_t reqReply[6144];
size_t reqReplyLen = 0;
uint16_t reqPad = 0;
static volatile uint16_t lastId = 0, idSeq = 0;
static int lastStatus = 0;
static char lastMsg[120] = "";
uint16_t bridgeNextId() { return ++idSeq ? idSeq : ++idSeq; }
static void finish(const Cmd &c, int status, const char *fmt, ...) {
  char m[120];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(m, sizeof m, fmt, ap);
  va_end(ap);
  logf("%s", m);
  {
    JsonDocument d;
    d["t"] = "result";
    d["ok"] = status >= 0;
    d["msg"] = m;
    String js;
    serializeJson(d, js);
    wsBroadcast(js);
  }
  if (!c.id) return;
  lock();
  lastStatus = status;
  strlcpy(lastMsg, m, sizeof lastMsg);
  lastId = c.id;
  unlock();
}
bool bridgeWait(uint16_t id, uint32_t timeoutMs, int &status, String &msg) {
  uint32_t t = millis();
  do {
    if (lastId == id) {
      lock();
      status = lastStatus;
      msg = lastMsg;
      unlock();
      return true;
    }
    if (timeoutMs) delay(10);
  } while (millis() - t < timeoutMs);
  return false;
}
bool bridgeRun(Cmd c, uint32_t timeoutMs, int &status, String &msg) {
  c.id = bridgeNextId();
  if (!bridgeCommand(c)) {
    msg = "The bridge is busy; try again.";
    return false;
  }
  uint32_t t = millis();
  while (!bridgeWait(c.id, 0, status, msg)) {
    if (millis() - t > timeoutMs) {
      msg = "No answer from the bridge in time.";
      return false;
    }
    esp_task_wdt_reset();
    delay(10);
  }
  return true;
}
static bool editSlot(int s) { return (s >= 1 && s <= 8) || (s >= 11 && s <= 18); }
static bool occupied(int s) {
  lock();
  bool o = findBlock(s) != nullptr;
  unlock();
  return o;
}
static int freeSlot(int except) {
  for (int s = 1; s <= 18; s++)
    if (editSlot(s) && s != except && !occupied(s)) return s;
  return -1;
}
static int opModel(int slot, int model) {  // op 40: replace the block's model (keeps the slot)
  return hx::request(hx::editor, 40, [&](mpack_writer_t *w) {
    mpack_start_map(w, 2);
    mpack_write_uint(w, 98);
    mpack_write_uint(w, slot);
    mpack_write_uint(w, 100);
    mpack_start_map(w, 3);
    mpack_write_uint(w, 23);
    mpack_write_bool(w, false);
    mpack_write_uint(w, 25);
    mpack_write_uint(w, model);
    mpack_write_uint(w, 26);
    mpack_write_int(w, -1);
    mpack_finish_map(w);
    mpack_finish_map(w);
  });
}
static int opSlot(uint8_t op, int slot) {  // ops that take just {98: slot}
  return hx::request(hx::editor, op, [&](mpack_writer_t *w) {
    mpack_start_map(w, 1);
    mpack_write_uint(w, 98);
    mpack_write_uint(w, slot);
    mpack_finish_map(w);
  });
}
static int opMove(int from, int to) {  // op 43: move a block to an empty slot
  return hx::request(hx::editor, 43, [&](mpack_writer_t *w) {
    mpack_start_map(w, 2);
    mpack_write_uint(w, 75);
    mpack_write_uint(w, from);
    mpack_write_uint(w, 76);
    mpack_write_uint(w, to);
    mpack_finish_map(w);
  });
}
// The device answers 0 when done; 1 means accepted, with notification 20 when finished. 255 = refused.
static bool okStatus(int st) { return st == 0 || st == 1; }
uint8_t *upBlob = nullptr;
size_t upBlobLen = 0;
static uint32_t lastAnyUp = 0;  // last time a channel was up, or when the Stomp was attached

// Param edits arrive up to ~60/s while a knob is dragged; keep only the latest per knob.
struct PendingParam {
  bool used;
  int16_t slot, k;
  float v;
};
static PendingParam pend[8];
static uint32_t lastParamSend = 0;

static void scheduleCurrent(uint32_t delayMs) { currentAt = millis() + delayMs; }

template <typename F>
static String json(F fill) {
  JsonDocument d;
  fill(d);
  String s;
  serializeJson(d, s);
  return s;
}

static void sendStatus() {
  lock();
  S.usb = usbh::ready();
  S.cfgUp = hx::cfg.up;
  S.editorUp = hx::editor.up;
  S.notifyUp = hx::notify.up;
  unlock();
  wsBroadcast(statusJson());
}

// ---------------------------------------------------------------- reads

static void writeEmptyMap(mpack_writer_t *w) {
  mpack_start_map(w, 0);
  mpack_finish_map(w);
}

static bool readPresetList() {
  int st = hx::request(hx::cfg, 1, [](mpack_writer_t *w) {
    mpack_start_map(w, 2);
    mpack_write_uint(w, 107);
    mpack_write_uint(w, 0);
    mpack_write_uint(w, 101);
    mpack_write_uint(w, 2);
    mpack_finish_map(w);
  }, 6000);
  if (st < 0) return false;
  MpTree t(hx::replyData(), hx::replyLen());
  mpack_node_t list = mpGet(t.root, 104);
  if (!mpIsArray(list)) {
    logf("preset list: unexpected reply");
    return false;
  }
  int n = min<int>(mpack_node_array_length(list), MAX_PRESETS);
  lock();
  for (int i = 0; i < n; i++) {
    mpack_node_t e = mpack_node_array_at(list, i);
    S.presets[i][0] = 0;
    if (mpIsMap(e) && mpack_node_map_count(e) >= 1) mpStr(mpGet(mpack_node_map_value_at(e, 0), 109), S.presets[i], sizeof S.presets[i]);
  }
  S.presetCount = n;
  unlock();
  logf("preset list: %d presets", n);
  wsBroadcast(presetsJson());
  return true;
}

// Parses the op 22 blob ("l6-helix" str, offset table str, then one map) into the block list.
static Block tmpBlocks[MAX_BLOCKS];
static Block tmpIo[NIO];
// A value list {2: count, 3: plain count, 4: [values]} into params.
static void readValues(mpack_node_t vals, Param *p, uint8_t &n, uint8_t &np) {
  mpack_node_t v = mpGet(vals, 4);
  int cnt = mpIsArray(v) ? min<int>(mpack_node_array_length(v), MAX_PARAMS) : 0;
  n = cnt;
  np = min<int>(mpInt(mpGet(vals, 3), cnt), cnt);
  for (int k = 0; k < cnt; k++) {
    mpack_node_t x = mpack_node_array_at(v, k);
    mpack_type_t ty = mpType(x);
    p[k].t = ty == mpack_type_bool ? V_BOOL : (ty == mpack_type_float || ty == mpack_type_double) ? V_FLOAT : V_INT;
    p[k].v = mpFloat(x);
  }
}
static bool parseBlob(const uint8_t *data, size_t len) {
  mpack_reader_t r;
  mpack_reader_init_data(&r, (const char *)data, len);
  mpack_discard(&r);
  mpack_discard(&r);
  const char *rest = nullptr;
  size_t remaining = mpack_reader_remaining(&r, &rest);
  if (mpack_reader_destroy(&r) != mpack_ok || !rest) {
    logf("blob: bad header");
    return false;
  }
  MpTree t((const uint8_t *)rest, remaining);
  if (!t.ok) {
    logf("blob: undecodable (%u B)", (unsigned)remaining);
    return false;
  }
  mpack_node_t chain = mpGet(mpGet(t.root, 0), 22);
  if (!mpIsArray(chain)) {
    logf("blob: no signal chain");
    return false;
  }
  int nb = 0, split = -1;
  size_t cnt = mpack_node_array_length(chain);
  for (size_t i = 0; i < cnt && nb < MAX_BLOCKS; i++) {
    mpack_node_t slot = mpack_node_array_at(chain, i);
    int type = mpInt(mpGet(slot, 19), -1);
    if (type == 2 && split < 0) split = i;
    if (type != 6 && type != 7) continue;
    mpack_node_t d = mpGet(slot, 20);
    Block &b = tmpBlocks[nb++];
    b.slot = i;
    b.special = type == 7;
    mpack_node_t m = mpGet(d, 24);
    b.model = b.special ? mpInt(mpGet(d, 8), 0) : mpInt(mpGet(m, 25), 0);
    b.model2 = !b.special && mpBool(mpGet(m, 23)) ? mpInt(mpGet(m, 26), 0) : 0;
    b.on = mpBool(mpGet(d, 10));
    b.pathB = split >= 0 && (int)i > split;
    readValues(mpGet(d, b.special ? 7 : 11), b.p, b.n, b.np);
    b.n2 = b.np2 = 0;
    b.io = IO_NONE;
    if (b.model2) readValues(mpGet(d, 12), b.p2, b.n2, b.np2);
  }
  // The fixed slots: input/output values in 20.7; split/merge nest the model in 20.15 / 20.17.
  int nio = 0;
  for (size_t i = 0; i < cnt && nio < NIO; i++) {
    mpack_node_t slot = mpack_node_array_at(chain, i);
    int type = mpInt(mpGet(slot, 19), -1);
    if (type < 0 || type > 3) continue;
    mpack_node_t d = mpGet(slot, 20);
    if (type == 2) d = mpGet(d, 15);
    if (type == 3) d = mpGet(d, 17);
    Block &b = tmpIo[nio++];
    b = Block{};
    b.slot = i;
    b.io = type == 0 ? IO_INPUT : type == 1 ? IO_OUTPUT : type == 2 ? IO_SPLIT : IO_JOIN;
    b.model = type == 0 ? 147 : type == 1 ? 181 : mpInt(mpGet(d, 8), 0);  // 147 Input, 181 Output
    b.on = true;
    b.pathB = type >= 2;
    readValues(mpGet(d, 7), b.p, b.n, b.np);
  }
  mpack_node_t snaps = mpGet(mpGet(t.root, 10), 10);
  // Snapshot-controlled params: the chain keeps the value the preset was saved with, and the Stomp
  // doesn't update it when the snapshot changes. The live value is in the current snapshot's
  // controller values (10.10[cur].2[assignment] = [fs_enabled, assignment, value]); the assignments
  // to controller SNAPSHOT_CTL are in 4[SNAPSHOT_CTL] = [{0: assignment, 1: {5: slot, 6: {28: cab, 29: value index}}}].
  // Every snapshot's values go to tmpCtl (for the page's comparison); the current one's also into the blocks.
  static SnapCtl tmpCtl[MAX_SNAPCTL];
  int nctl = 0;
  uint32_t snapOn[NSNAP] = {};
  int nsnap = mpIsArray(snaps) ? (int)mpack_node_array_length(snaps) : 0;
  if (nsnap > NSNAP) nsnap = NSNAP;
  {
    int cur = mpInt(mpGet(mpGet(t.root, 10), 6), -1);
    mpack_node_t ctl = mpGet(t.root, 4);
    if (cur >= 0 && cur < nsnap && mpIsArray(ctl) && SNAPSHOT_CTL < (int)mpack_node_array_length(ctl)) {
      mpack_node_t list = mpack_node_array_at(ctl, SNAPSHOT_CTL);
      size_t na = mpIsArray(list) ? mpack_node_array_length(list) : 0;
      for (size_t k = 0; k < na; k++) {
        mpack_node_t a = mpack_node_array_at(list, k);
        int idx = mpInt(mpGet(a, 0), -1);
        mpack_node_t d = mpGet(a, 1);
        int slot = mpInt(mpGet(d, 5), -1);
        mpack_node_t ref = mpGet(d, 6);
        bool cab = mpInt(mpGet(ref, 28), 0) == 1;
        int vi = mpInt(mpGet(ref, 29), -1);
        if (idx < 0 || vi < 0) continue;
        Block *b = nullptr;
        for (int j = 0; j < nb && !b; j++)
          if (tmpBlocks[j].slot == slot) b = &tmpBlocks[j];
        for (int j = 0; j < nio && !b; j++)
          if (tmpIo[j].slot == slot) b = &tmpIo[j];
        if (!b || (cab ? vi >= b->n2 : vi >= b->n)) continue;
        SnapCtl sc{(uint8_t)slot, (uint8_t)(cab ? HALF2 + vi : vi), {}};
        bool all = true;
        for (int s = 0; s < nsnap; s++) {
          mpack_node_t vals = mpGet(mpack_node_array_at(snaps, s), 2);
          mpack_node_t miss = mpack_tree_missing_node(snaps.tree);
          mpack_node_t e = mpIsArray(vals) && idx < (int)mpack_node_array_length(vals) ? mpack_node_array_at(vals, idx) : miss;
          mpack_node_t v = mpIsArray(e) && mpack_node_array_length(e) >= 3 ? mpack_node_array_at(e, 2) : miss;
          if (!mpIsNum(v) && mpType(v) != mpack_type_bool) {
            all = false;
            continue;
          }
          sc.v[s] = mpFloat(v);
          if (s == cur) {
            if (cab) b->p2[vi].v = sc.v[s];
            else b->p[vi].v = sc.v[s];
          }
        }
        if (all && nsnap == NSNAP && nctl < MAX_SNAPCTL) tmpCtl[nctl++] = sc;
      }
    }
    // Block on/off per snapshot: 10.10[s].3[slot] = [?, on].
    for (int s = 0; s < nsnap; s++) {
      mpack_node_t ss = mpGet(mpack_node_array_at(snaps, s), 3);
      int n = mpIsArray(ss) ? (int)mpack_node_array_length(ss) : 0;
      for (int i = 0; i < n && i < 32; i++) {
        mpack_node_t e = mpack_node_array_at(ss, i);
        if (mpIsArray(e) && mpack_node_array_length(e) >= 2 && mpBool(mpack_node_array_at(e, 1))) snapOn[s] |= 1u << i;
      }
    }
  }
  float tempo = mpFloat(mpGet(mpGet(t.root, 5), 16), 0);
  lock();
  memcpy(S.blocks, tmpBlocks, sizeof(Block) * nb);
  S.nblocks = nb;
  memcpy(S.io, tmpIo, sizeof(Block) * nio);
  S.nio = nio;
  memcpy(S.snapctl, tmpCtl, sizeof(SnapCtl) * nctl);
  S.nsnapctl = nctl;
  S.haveSnapOn = nsnap == NSNAP;
  memcpy(S.snapOn, snapOn, sizeof snapOn);
  for (int i = 0; i < NSNAP; i++) {
    S.snaps[i][0] = 0;
    if (mpIsArray(snaps) && i < (int)mpack_node_array_length(snaps))
      mpStr(mpGet(mpack_node_array_at(snaps, i), 4), S.snaps[i], sizeof S.snaps[i]);
  }
  if (tempo > 0) S.tempo = tempo;
  unlock();
  return true;
}

static bool readCurrent() {
  crumb("readCurrent");
  int st = hx::request(hx::editor, 23);
  if (st < 0) return false;
  {
    MpTree t(hx::replyData(), hx::replyLen());
    mpack_node_t r = mpGet(t.root, 104);
    lock();
    S.setlist = mpInt(mpGet(r, 107), 0);
    S.pos = mpInt(mpGet(r, 108), -1);
    S.snap = mpInt(mpGet(r, 92), 0);
    mpStr(mpGet(r, 109), S.name, sizeof S.name);
    unlock();
  }
  st = hx::request(hx::editor, 22, nullptr, 6000);
  if (st < 0) return false;
  bool ok;
  {
    MpTree t(hx::replyData(), hx::replyLen());
    mpack_node_t b = mpGet(t.root, 104);
    mpack_type_t ty = mpType(b);
    if (ty != mpack_type_str && ty != mpack_type_bin) {
      logf("blob: unexpected reply type %d", (int)ty);
      return false;
    }
    ok = parseBlob((const uint8_t *)mpack_node_data(b), mpack_node_data_len(b));
  }
  lock();
  S.havePreset = ok;
  S.loading = false;
  logf("current preset: %d \"%s\", snapshot %d, %d blocks", S.pos, S.name, S.snap, S.nblocks);
  unlock();
  wsBroadcast(presetJson());
  return ok;
}

// ---------------------------------------------------------------- notifications

static void onNotify(int ev, mpack_node_t p, mpack_node_t whole) {
  // 22 without a setting id comes about 13 times a second while there is signal. It means nothing
  // to us, and logging it pushed everything else out of the log within seconds.
  if (ev == 22 && mpInt(mpGet(p, 118), -1) < 0) {
    static bool seen = false;
    if (!seen) logf("notify 22 without a setting (signal present); not logged again");
    seen = true;
    return;
  }
  // Knob turns (30) and block focus (39) come in bursts: log only the first of each burst.
  static uint32_t lastBurst = 0;
  bool burst = ev == 30 || ev == 39;
  if (!burst || millis() - lastBurst > 1000) {
    if (burst) lastBurst = millis();
    String s;
    mpToText(whole, s, 240);
    logf("notify %d: %s", ev, s.c_str());
  }
  if (ev == 1 || ev == 20) store::onNotify(ev, mpInt(mpGet(p, 102), 0), mpInt(mpGet(p, 103), 0));
  switch (ev) {
    case 8:  // preset change starting
      lock();
      S.loading = true;
      S.pos = mpInt(mpGet(p, 108), S.pos);
      unlock();
      wsBroadcast(json([&](JsonDocument &d) {
        d["t"] = "loading";
        d["pos"] = S.pos;
      }));
      break;
    case 4:  // preset change finished
      lock();
      S.pos = mpInt(mpGet(p, 108), S.pos);
      unlock();
      scheduleCurrent(80);
      break;
    case 42: {  // snapshot change starting
      int n = mpInt(mpGet(p, 92), 0);
      lock();
      S.snap = n;
      unlock();
      wsBroadcast(json([&](JsonDocument &d) {
        d["t"] = "snap";
        d["n"] = n;
      }));
      break;
    }
    case 46:  // snapshot change finished: values may differ per snapshot
      scheduleCurrent(80);
      break;
    case 49:
      if (mpHas(p, 59)) {  // block on/off
        int slot = mpInt(mpGet(p, 98), -1);
        bool on = mpBool(mpGet(p, 59));
        lock();
        if (Block *b = findBlock(slot)) b->on = on;
        noteSnapOn(slot, on);
        unlock();
        wsBroadcast(json([&](JsonDocument &d) {
          d["t"] = "block";
          d["s"] = slot;
          d["on"] = on;
        }));
      } else {
        scheduleCurrent(150);  // block added, removed, moved or model changed
      }
      break;
    case 30: {  // parameter changed (knob on the Stomp, or HX Edit)
      int slot = mpInt(mpGet(p, 98), -1), idx = mpInt(mpGet(p, 28), -1);
      bool plain = mpBool(mpGet(p, 29), true);
      mpack_node_t val = mpGet(p, 119);
      int k = -1;
      float v = 0;
      bool half2 = mpInt(mpGet(p, 26), 0) == 1;
      lock();
      if (Block *b = findBlock(slot)) {
        k = plain ? idx : (half2 ? b->np2 : b->np) + idx;
        if (half2) k += HALF2;
        if (Param *pr = param(*b, k)) {
          pr->v = pr->t == V_BOOL ? (mpBool(val) ? 1 : 0) : mpFloat(val);
          v = pr->v;
          noteSnapValue(slot, k, v);
        } else {
          k = -1;
        }
      }
      unlock();
      if (k >= 0)
        wsBroadcast(json([&](JsonDocument &d) {
          d["t"] = "param";
          d["s"] = slot;
          d["k"] = k;
          d["v"] = v;
        }));
      break;
    }
    case 22: {  // setting changed (from here, HX Edit or the Stomp's own Global Settings screens)
      int id = mpInt(mpGet(p, 118), -1);
      mpack_node_t val = mpGet(p, 119);
      const char *gn = models::globalName(id);
      char vs[24];
      switch (mpType(val)) {
        case mpack_type_bool: strlcpy(vs, mpack_node_bool(val) ? "true" : "false", sizeof vs); break;
        case mpack_type_float: case mpack_type_double: snprintf(vs, sizeof vs, "%g", mpFloat(val)); break;
        case mpack_type_int: case mpack_type_uint: snprintf(vs, sizeof vs, "%ld", mpInt(val)); break;
        default: strlcpy(vs, "?", sizeof vs); break;
      }
      logf("setting %d %s = %s", id, gn ? gn : "(unnamed)", vs);
      lock();
      for (int i = 0; i < nG; i++)
        if (gvals[i].id == id) gvals[i].value = atof(vs[0] == 't' ? "1" : vs[0] == 'f' ? "0" : vs);
      unlock();
    }
      if (mpInt(mpGet(p, 118), -1) == 16) {
        float tempo = mpFloat(mpGet(p, 119));
        lock();
        S.tempo = tempo;
        unlock();
        wsBroadcast(json([&](JsonDocument &d) {
          d["t"] = "tempo";
          d["v"] = tempo;
        }));
      }
      break;
    case 39: {  // block focus: the block selected on the Stomp (or by a footswitch press)
      int slot = mpInt(mpGet(p, 98), -1);
      wsBroadcast(json([&](JsonDocument &d) {
        d["t"] = "focus";
        d["s"] = slot;
      }));
      break;
    }
    case 43:  // snapshot renamed {92 n, 109 name}
      scheduleCurrent(80);
      break;
    case 20:  // async completion
      break;
    case 21:
    case 26:
    case 31:
    case 33:
    case 34:
      scheduleCurrent(150);  // layout/assignment changes
      break;
  }
}

// ---------------------------------------------------------------- commands

static void flushParams(bool force) {
  if (!force && millis() - lastParamSend < 25) return;
  for (auto &pp : pend) {
    if (!pp.used) continue;
    pp.used = false;
    lock();
    Block *b = findBlock(pp.slot);
    Param *pr = b ? param(*b, pp.k) : nullptr;
    bool ok = pr != nullptr;
    bool half2 = pp.k >= HALF2;
    int k0 = half2 ? pp.k - HALF2 : pp.k;
    Param prm = ok ? *pr : Param{};
    int np = ok ? (half2 ? b->np2 : b->np) : 0;
    if (ok) pr->v = prm.t == V_BOOL ? (pp.v != 0) : prm.t == V_INT ? roundf(pp.v) : pp.v;
    float v = ok ? pr->v : 0;
    if (ok) noteSnapValue(pp.slot, pp.k, v);
    unlock();
    if (!ok) continue;
    bool plain = k0 < np;
    int idx = plain ? k0 : k0 - np;
    int16_t slot = pp.slot;
    uint8_t ty = prm.t;
    int st = hx::request(hx::editor, 30, [&](mpack_writer_t *w) {
      mpack_start_map(w, 5);
      mpack_write_uint(w, 98);
      mpack_write_uint(w, slot);
      mpack_write_uint(w, 29);
      mpack_write_bool(w, plain);
      mpack_write_uint(w, 26);
      mpack_write_uint(w, half2 ? 1 : 0);  // which model of a dual block
      mpack_write_uint(w, 28);
      mpack_write_uint(w, idx);
      mpack_write_uint(w, 119);
      if (ty == V_BOOL) mpack_write_bool(w, v != 0);
      else if (ty == V_INT) mpack_write_int(w, (int64_t)v);
      else mpack_write_float(w, v);
      mpack_finish_map(w);
    }, 1500);
    if (st < 0) logf("set param slot %d #%d failed (%d)", slot, pp.k, st);
    wsBroadcast(json([&](JsonDocument &d) {
      d["t"] = "param";
      d["s"] = slot;
      d["k"] = pp.k;
      d["v"] = v;
    }));
    lastParamSend = millis();
  }
}

// ---------------------------------------------------------------- stored presets

bool cleanName(const char *in, char *out, size_t cap, size_t maxLen) {
  size_t n = 0;
  for (const char *p = in; *p && n + 1 < cap && n < maxLen; p++)
    if (*p >= 32 && *p < 127) out[n++] = *p;
  while (n && out[n - 1] == ' ') n--;
  out[n] = 0;
  return n > 0;
}

static void nameAt(int pos, char *out, size_t cap) {
  lock();
  strlcpy(out, pos >= 0 && pos < S.presetCount ? S.presets[pos] : "", cap);
  unlock();
}

// After a stored preset changed: refresh the list now, so the next command checks against it.
// (When the loaded preset's slot is written, the Stomp reloads it by itself.)
static void afterWrite() {
  readPresetList();
  scheduleCurrent(300);
}

static bool checkTarget(const Cmd &c, int pos, const char *expect) {
  char cur[26];
  if (pos < 0 || pos >= MAX_PRESETS) { finish(c, -1, "position %d is out of range (0-%d)", pos, MAX_PRESETS - 1); return false; }
  nameAt(pos, cur, sizeof cur);
  if (!*expect) { finish(c, -1, "refused: say which preset you expect at position %d (it holds \"%s\")", pos, cur); return false; }
  if (strcmp(cur, expect) != 0) { finish(c, -1, "refused: position %d holds \"%s\", not \"%s\"; nothing changed", pos, cur, expect); return false; }
  return true;
}

uint8_t *xferBlob = nullptr;
size_t xferLen = 0;

// ---- IRs
static store::IrInfo irs[store::IR_SLOTS];
static int nIrs = -1;

int globalCache(store::GlobalVal *out, int max) {
  lock();
  int n = min(nG, max);
  memcpy(out, gvals, sizeof(store::GlobalVal) * n);
  unlock();
  return n;
}

int irCache(store::IrInfo *out, int max) {
  lock();
  int n = min(nIrs, max);
  for (int i = 0; i < n; i++) out[i] = irs[i];
  unlock();
  return n;
}

static int refreshIrs() {
  static store::IrInfo tmp[store::IR_SLOTS];
  int n = store::irList(tmp, store::IR_SLOTS);
  if (n < 0) return n;
  lock();
  memcpy(irs, tmp, sizeof(store::IrInfo) * n);
  nIrs = n;
  unlock();
  wsBroadcast("{\"t\":\"irs\"}");  // pages reload the list
  return n;
}

static const store::IrInfo *irAt(int slot) {
  for (int i = 0; i < nIrs; i++)
    if (irs[i].slot == slot) return &irs[i];
  return nullptr;
}

// Stored presets whose blocks use this IR (by md5): count, and "N name, ..." into out.
static int irUsers(const char *md5, char *out, size_t cap) {
  int n = 0, count;
  *out = 0;
  lock();
  count = S.presetCount;
  unlock();
  size_t ml = strlen(md5);
  if (ml < 16) return 0;
  for (int pos = 0; pos < count; pos++) {
    uint8_t *blob;
    size_t len;
    if (store::read(pos, &blob, &len) != 0) return -1;
    bool hit = false;
    for (size_t i = 0; !hit && i + ml <= len; i++) hit = blob[i] == md5[0] && !memcmp(blob + i, md5, ml);
    free(blob);
    if (!hit) continue;
    char nm[26], one[40];
    nameAt(pos, nm, sizeof nm);
    snprintf(one, sizeof one, "%s%d %s", n ? ", " : "", pos + 1, nm);
    strlcat(out, one, cap);
    n++;
  }
  return n;
}

// Checks before replacing or deleting the IR in a slot. False (and finished) if refused.
static bool irCheck(const Cmd &c, const store::IrInfo *cur, bool needExisting) {
  if (!cur) {
    if (needExisting) { finish(c, -1, "IR slot %d is empty", c.a + 1); return false; }
    if (c.expect[0]) { finish(c, -1, "refused: IR slot %d is empty, not \"%s\"; nothing changed", c.a + 1, c.expect); return false; }
    return true;
  }
  if (strcmp(cur->name, c.expect) != 0) {
    finish(c, -1, "refused: IR slot %d holds \"%s\"%s; nothing changed", c.a + 1, cur->name, c.expect[0] ? ", not what you named" : " (say so in expect)");
    return false;
  }
  if (c.b == 1) return true;
  char users[100];
  int n = irUsers(cur->md5, users, sizeof users);
  if (n < 0) { finish(c, -1, "could not read the presets to check who uses IR %d; nothing changed", c.a + 1); return false; }
  if (n > 0) { finish(c, -1, "refused: %d preset(s) use IR %d: %s (force to go ahead)", n, c.a + 1, users); return false; }
  return true;
}

static void runIrCmd(const Cmd &c) {
  if ((nIrs < 0 || c.kind == C_IRLIST) && refreshIrs() < 0) { finish(c, -1, "could not read the IR list"); return; }
  if (c.kind == C_IRLIST) { finish(c, 0, "%d IRs", nIrs); return; }
  if (c.a < 0 || c.a >= store::IR_SLOTS) { finish(c, -1, "IR slot %d is out of range (1-%d)", c.a + 1, store::IR_SLOTS); return; }
  store::IrInfo cur;
  const store::IrInfo *p = irAt(c.a);
  if (p) cur = *p;
  if (c.kind == C_IRDEL) {
    if (!irCheck(c, p ? &cur : nullptr, true)) return;
    char what[40];
    snprintf(what, sizeof what, "delete IR %d", c.a + 1);
    if (!store::rememberIr(c.a, what)) { finish(c, -1, "could not back up IR %d first; nothing changed", c.a + 1); return; }
    int st = store::irDelete(c.a);
    refreshIrs();
    if (st == 0) finish(c, 0, "deleted IR %d \"%s\" (undo keeps it)", c.a + 1, cur.name);
    else finish(c, -1, "delete of IR %d failed (%d)", c.a + 1, st);
    return;
  }
  // C_IRPUT
  lock();
  uint8_t *data = xferBlob;
  size_t len = xferLen;
  xferBlob = nullptr;
  xferLen = 0;
  unlock();
  char nm[store::IR_NAME];
  if (!data || len != store::IR_BYTES) { free(data); finish(c, -1, "import: need %u bytes of samples", (unsigned)store::IR_BYTES); return; }
  if (!cleanName(c.name, nm, sizeof nm, store::IR_NAME - 1)) { free(data); finish(c, -1, "import: the IR needs a name"); return; }
  if (!irCheck(c, p ? &cur : nullptr, false)) { free(data); return; }
  char what[40];
  snprintf(what, sizeof what, "import IR %d", c.a + 1);
  if (!store::rememberIr(c.a, what, !p)) { free(data); finish(c, -1, "could not back up IR slot %d first; nothing changed", c.a + 1); return; }
  int st = store::irImport(c.a, nm, data);
  free(data);
  refreshIrs();
  const store::IrInfo *now = irAt(c.a);
  if (st == 0 && now) finish(c, 0, "imported IR %d \"%s\"%s", c.a + 1, now->name, p ? " (undo keeps the old one)" : "");
  else finish(c, -1, "import into IR slot %d failed (%d)", c.a + 1, st);
}

static void runPresetCmd(const Cmd &c) {
  char what[40], nm[17], from[26];
  int pos = c.a;
  switch (c.kind) {
    case C_PSAVE: {
      if (!checkTarget(c, pos, c.expect)) return;
      if (!cleanName(c.name, nm, sizeof nm)) strlcpy(nm, c.expect, sizeof nm);
      snprintf(what, sizeof what, "save over (as %s)", nm);
      if (!store::remember(pos, c.expect, what)) { finish(c, -1, "could not back up position %d first; nothing changed", pos); return; }
      int st = store::saveEdit(pos, nm);
      afterWrite();
      if (st == 0) finish(c, 0, "saved the edit buffer to preset %d as \"%s\" (it held \"%s\"; undo keeps it)", pos + 1, nm, c.expect);
      else finish(c, -1, "save to position %d failed (%d)", pos, st);
      return;
    }
    case C_PRENAME: {
      if (!checkTarget(c, pos, c.expect)) return;
      if (!cleanName(c.name, nm, sizeof nm)) { finish(c, -1, "rename: the new name is empty"); return; }
      snprintf(what, sizeof what, "rename to %s", nm);
      if (!store::remember(pos, c.expect, what)) { finish(c, -1, "could not back up position %d first; nothing changed", pos); return; }
      int st = store::rename(pos, nm);
      afterWrite();
      if (st == 0) finish(c, 0, "renamed preset %d \"%s\" to \"%s\"", pos + 1, c.expect, nm);
      else finish(c, -1, "rename failed (%d)", st);
      return;
    }
    case C_PCOPY: {
      int to = c.b;
      if (pos < 0 || pos >= MAX_PRESETS || pos == to) { finish(c, -1, "copy: bad source position %d", pos); return; }
      if (!checkTarget(c, to, c.expect)) return;
      nameAt(pos, from, sizeof from);
      if (!cleanName(c.name, nm, sizeof nm)) strlcpy(nm, from, sizeof nm);
      uint8_t *blob;
      size_t len;
      if (store::read(pos, &blob, &len) != 0) { finish(c, -1, "copy: could not read position %d; nothing changed", pos); return; }
      snprintf(what, sizeof what, "copy of %d over it", pos + 1);
      if (!store::remember(to, c.expect, what)) { free(blob); finish(c, -1, "could not back up position %d first; nothing changed", to); return; }
      int st = store::write(to, nm, blob, len);
      free(blob);
      afterWrite();
      if (st == 0) finish(c, 0, "copied preset %d \"%s\" over preset %d \"%s\" as \"%s\"", pos + 1, from, to + 1, c.expect, nm);
      else finish(c, -1, "copy: writing position %d failed (%d)", to, st);
      return;
    }
    case C_PSWAP: {
      int b = c.b;
      if (pos == b) { finish(c, -1, "swap: same position"); return; }
      if (!checkTarget(c, pos, c.expect) || !checkTarget(c, b, c.name)) return;
      uint8_t *ba, *bb;
      size_t la, lb;
      if (store::read(pos, &ba, &la) != 0) { finish(c, -1, "swap: could not read position %d; nothing changed", pos); return; }
      if (store::read(b, &bb, &lb) != 0) { free(ba); finish(c, -1, "swap: could not read position %d; nothing changed", b); return; }
      snprintf(what, sizeof what, "swap with %d", b + 1);
      store::beginGroup();
      bool ok = store::remember(pos, c.expect, what);
      snprintf(what, sizeof what, "swap with %d", pos + 1);
      ok = ok && store::remember(b, c.name, what);
      store::endGroup();
      int st = -1;
      if (!ok) finish(c, -1, "swap: could not back up both slots first; nothing changed");
      else {
        st = store::write(pos, c.name, bb, lb);
        if (st == 0) st = store::write(b, c.expect, ba, la);
        afterWrite();
        if (st == 0) finish(c, 0, "swapped preset %d \"%s\" and preset %d \"%s\"", pos + 1, c.expect, b + 1, c.name);
        else finish(c, -1, "swap failed part way (%d); both slots are in the undo log", st);
      }
      free(ba);
      free(bb);
      return;
    }
    case C_PREAD: {
      uint8_t *blob;
      size_t len;
      int st = store::read(pos, &blob, &len);
      if (st != 0) { finish(c, -1, "read of position %d failed (%d)", pos, st); return; }
      lock();
      free(xferBlob);
      xferBlob = blob;
      xferLen = len;
      unlock();
      finish(c, 0, "%u", (unsigned)len);
      return;
    }
    case C_PWRITE: {
      lock();
      uint8_t *blob = xferBlob;
      size_t len = xferLen;
      xferBlob = nullptr;
      xferLen = 0;
      unlock();
      if (!blob) { finish(c, -1, "write: no blob"); return; }
      if (!checkTarget(c, pos, c.expect)) { free(blob); return; }
      if (!cleanName(c.name, nm, sizeof nm)) strlcpy(nm, c.expect, sizeof nm);
      if (len < 16 || memcmp(blob + 1, "l6-helix", 8) != 0) { free(blob); finish(c, -1, "write: that isn't a preset blob"); return; }
      snprintf(what, sizeof what, "restore from file");
      if (!store::remember(pos, c.expect, what)) { free(blob); finish(c, -1, "could not back up position %d first; nothing changed", pos); return; }
      int st = store::write(pos, nm, blob, len);
      free(blob);
      afterWrite();
      if (st == 0) finish(c, 0, "wrote %u B into preset %d as \"%s\" (it held \"%s\"; undo keeps it)", (unsigned)len, pos + 1, nm, c.expect);
      else finish(c, -1, "write to position %d failed (%d)", pos, st);
      return;
    }
    default:
      return;
  }
}

// A preset blob as the Stomp writes it: fixstr "l6-helix\0", str16 of 12 u32 offsets, then one map
// holding at least the chain (0) and the snapshots (10), and nothing after it. Checked before op 21,
// because a malformed long message can wedge the Stomp until its power is cycled.
static bool blobLooksRight(const uint8_t *b, size_t n, char *why, size_t cap) {
  if (n < 64 || n > store::MAX_BLOB) return snprintf(why, cap, "%u B is not a preset blob's size", (unsigned)n), false;
  if (b[0] != 0xA9 || memcmp(b + 1, "l6-helix", 9) != 0 || b[10] != 0xDA || b[11] != 0 || b[12] != 48)
    return snprintf(why, cap, "no l6-helix header"), false;
  MpTree t(b + 61, n - 61);
  if (!t.ok || mpack_node_type(t.root) != mpack_type_map) return snprintf(why, cap, "the preset map doesn't parse"), false;
  if (mpack_tree_size(&t.t) != n - 61) return snprintf(why, cap, "bytes after the preset map"), false;
  if (mpack_node_type(mpGet(t.root, 0)) != mpack_type_map || mpack_node_type(mpGet(t.root, 10)) != mpack_type_map)
    return snprintf(why, cap, "no chain or snapshots in it"), false;
  mpack_node_t ch = mpGet(mpGet(t.root, 0), 22);
  if (mpack_node_type(ch) != mpack_type_array || mpack_node_array_length(ch) != 20)
    return snprintf(why, cap, "the chain isn't 20 slots"), false;
  return true;
}

static void runPreview(const Cmd &c) {
  lock();
  uint8_t *blob = xferBlob;
  size_t len = xferLen;
  xferBlob = nullptr;
  xferLen = 0;
  int cur = S.pos, setlist = S.setlist;
  unlock();
  char why[60];
  if (!blob) { finish(c, -1, "preview: no blob"); return; }
  if (!blobLooksRight(blob, len, why, sizeof why)) { free(blob); finish(c, -1, "preview refused: %s", why); return; }
  if (c.a < 0 || c.a >= MAX_PRESETS) { free(blob); finish(c, -1, "preview: position %d", c.a); return; }
  if (cur != c.a) {  // load the target preset first, so the preview replaces its edit buffer and no other's
    logf("preview: loading preset %d first", c.a + 1);
    hx::request(hx::editor, 20, [&](mpack_writer_t *w) {
      mpack_start_map(w, 2);
      mpack_write_uint(w, 107);
      mpack_write_uint(w, setlist);
      mpack_write_uint(w, 108);
      mpack_write_uint(w, c.a);
      mpack_finish_map(w);
    });
    for (int i = 0; i < 30 && cur != c.a; i++) {
      delay(100);
      if (readCurrent()) {
        lock();
        cur = S.pos;
        unlock();
      }
    }
    if (cur != c.a) { free(blob); finish(c, -1, "preview: preset %d didn't load; nothing sent", c.a + 1); return; }
  }
  int st = hx::request(hx::editor, 21, [&](mpack_writer_t *w) {
    mpack_start_map(w, 1);
    mpack_write_uint(w, 110);
    mpack_write_str(w, (const char *)blob, len);  // str16, as HX Edit sends it (bin is refused with 111: -3)
    mpack_finish_map(w);
  }, 6000);
  free(blob);
  scheduleCurrent(400);
  if (st < 0) finish(c, -1, "preview: the Stomp didn't take it (%d)", st);
  else finish(c, 0, "loaded %u B into preset %d's edit buffer (not saved; select another preset to drop it)", (unsigned)len, c.a + 1);
}

static void runCommand(const Cmd &c) {
  crumb("cmd %d a %d b %d", (int)c.kind, c.a, c.b);
  switch (c.kind) {
    case C_PREVIEW:
      runPreview(c);
      break;
    case C_SELECT: {
      int pos = c.a, setlist;
      lock();
      setlist = S.setlist;
      S.loading = true;
      unlock();
      logf("select preset %d", pos);
      int st = hx::request(hx::editor, 20, [&](mpack_writer_t *w) {
        mpack_start_map(w, 2);
        mpack_write_uint(w, 107);
        mpack_write_uint(w, setlist);
        mpack_write_uint(w, 108);
        mpack_write_uint(w, pos);
        mpack_finish_map(w);
      });
      if (st < 0) logf("select preset failed (%d)", st);
      scheduleCurrent(1500);  // fallback in case the "loaded" notification is missed
      break;
    }
    case C_SNAP: {
      int n = c.a;
      logf("select snapshot %d", n);
      int st = hx::request(hx::editor, 88, [&](mpack_writer_t *w) {
        mpack_start_map(w, 1);
        mpack_write_uint(w, 92);
        mpack_write_uint(w, n);
        mpack_finish_map(w);
      });
      if (st < 0) logf("select snapshot failed (%d)", st);
      scheduleCurrent(600);
      break;
    }
    case C_SNAPNAME: {
      int n = c.a;
      char name[SNAPNAME_MAX + 1];
      if (n < 0 || n >= NSNAP) { finish(c, -1, "rename snapshot: no snapshot %d", n); break; }
      if (!cleanName(c.name, name, sizeof name, SNAPNAME_MAX)) { finish(c, -1, "rename snapshot: the name is empty"); break; }
      int st = hx::request(hx::editor, 89, [&](mpack_writer_t *w) {
        mpack_start_map(w, 2);
        mpack_write_uint(w, 92);
        mpack_write_uint(w, n);
        mpack_write_uint(w, 109);
        mpack_write_str(w, name, strlen(name) + 1);  // with the trailing NUL, as HX Edit sends it
        mpack_finish_map(w);
      });
      scheduleCurrent(150);
      if (okStatus(st)) finish(c, 0, "renamed snapshot %d to \"%s\" (edit buffer; save the preset to keep it)", n, name);
      else finish(c, -1, "rename snapshot: device refused (%d)", st);
      break;
    }
    case C_TOGGLE: {
      int slot = c.a;
      bool on = c.b;
      int st = hx::request(hx::editor, 41, [&](mpack_writer_t *w) {
        mpack_start_map(w, 2);
        mpack_write_uint(w, 98);
        mpack_write_uint(w, slot);
        mpack_write_uint(w, 59);
        mpack_write_bool(w, on);
        mpack_finish_map(w);
      });
      logf("block %d %s: %d", slot, on ? "on" : "off", st);
      if (st >= 0) {
        lock();
        if (Block *b = findBlock(slot)) b->on = on;
        noteSnapOn(slot, on);
        unlock();
        wsBroadcast(json([&](JsonDocument &d) {
          d["t"] = "block";
          d["s"] = slot;
          d["on"] = on;
        }));
      }
      break;
    }
    case C_PARAM: {
      PendingParam *slotFor = nullptr;
      for (auto &pp : pend)
        if (pp.used && pp.slot == c.a && pp.k == c.b) slotFor = &pp;
      if (!slotFor)
        for (auto &pp : pend)
          if (!pp.used) {
            slotFor = &pp;
            break;
          }
      if (!slotFor) {
        flushParams(true);
        slotFor = &pend[0];
      }
      *slotFor = {true, c.a, c.b, c.v};
      break;
    }
    case C_ADD: {
      int slot = c.a, model = c.b, m2 = (int)c.v - 1;
      if (!editSlot(slot) || occupied(slot)) { finish(c, -1, "add: slot %d is not an empty block slot", slot); break; }
      lock();
      int nb = S.nblocks;
      unlock();
      if (nb >= 8) { finish(c, -1, "The Stomp holds at most 8 blocks; delete one first"); break; }
      int k = models::kind(model), k2 = m2 >= 0 ? models::kind(m2) : -1;
      if (models::ready() && k < 0) { finish(c, -1, "add: unknown model %d", model); break; }
      int fam = 0;  // 0 = add a plain effect, then op 40
      bool dual = m2 >= 0;
      if (dual) {
        if (!models::ready()) { finish(c, -1, "add: dual blocks need the model table (upload models.tsv)"); break; }
        if (k == 2 && k2 == 15) fam = 18;
        else if (k == 2 && k2 == 31) fam = 33;
        else if (k == 15 && k2 == 15) fam = 16;
        else if (k == 32 && k2 == 32) fam = 32;
        else { finish(c, -1, "add: %d + %d is not a dual block (amp+cab, amp+IR cab, cab+cab or pan IR cab pair)", model, m2); break; }
      } else if (k == 15 || k == 31 || k == 9 || k == 25) {
        fam = k;
      } else if (k == 0 || k == 32) {
        finish(c, -1, "add: model %d can't be added on its own%s", model, k == 32 ? " (pan IR cabs only come as a dual cab pair)" : "");
        break;
      }
      // Like HX Edit: a plain effect (Optical Trem, family 1) that op 40 then switches.
      static const int BASE = 163;
      int first = fam ? model : BASE;
      int st = hx::request(hx::editor, 39, [&](mpack_writer_t *w) {
        mpack_start_map(w, 2);
        mpack_write_uint(w, 98);
        mpack_write_uint(w, slot);
        mpack_write_uint(w, 99);
        mpack_start_map(w, 2);
        mpack_write_uint(w, 19);
        mpack_write_uint(w, 6);
        mpack_write_uint(w, 20);
        mpack_start_map(w, 3);
        mpack_write_uint(w, 24);
        mpack_start_map(w, 3);
        mpack_write_uint(w, 23);
        mpack_write_bool(w, dual);
        mpack_write_uint(w, 25);
        mpack_write_uint(w, first);
        mpack_write_uint(w, 26);
        mpack_write_int(w, dual ? m2 : -1);
        mpack_finish_map(w);
        mpack_write_uint(w, 9);
        mpack_write_uint(w, fam ? fam : 1);
        mpack_write_uint(w, 10);
        mpack_write_bool(w, true);
        mpack_finish_map(w);
        mpack_finish_map(w);
        mpack_finish_map(w);
      });
      if (!okStatus(st)) { finish(c, -1, "The Stomp refused model %d in slot %d (%d): not enough DSP left?", first, slot, st); break; }
      if (!fam && model != BASE) {
        int st2 = opModel(slot, model);
        if (!okStatus(st2)) {
          opSlot(28, slot);  // take the placeholder away again
          scheduleCurrent(150);
          finish(c, -1, "The Stomp refused model %d in slot %d (%d): not enough DSP left?", model, slot, st2);
          break;
        }
      }
      scheduleCurrent(150);
      if (dual) finish(c, 0, "added model %d + %d in slot %d", model, m2, slot);
      else finish(c, 0, "added model %d in slot %d", model, slot);
      break;
    }
    case C_MODEL: {
      if (!occupied(c.a)) { finish(c, -1, "model: no block in slot %d", c.a); break; }
      int st = opModel(c.a, c.b);
      scheduleCurrent(150);
      if (okStatus(st)) finish(c, 0, "slot %d is now model %d", c.a, c.b);
      else finish(c, -1, "model: device refused model %d in slot %d (%d)", c.b, c.a, st);
      break;
    }
    case C_DEL: {
      if (!occupied(c.a)) { finish(c, -1, "delete: no block in slot %d", c.a); break; }
      int st = opSlot(28, c.a);
      scheduleCurrent(150);
      if (okStatus(st)) finish(c, 0, "deleted the block in slot %d", c.a);
      else finish(c, -1, "delete: device refused (%d)", st);
      break;
    }
    case C_MOVE: {
      int from = c.a, to = c.b;
      if (!occupied(from) || !editSlot(to) || from == to) { finish(c, -1, "move: bad slots %d -> %d", from, to); break; }
      int st;
      if (!occupied(to)) {
        st = opMove(from, to);
      } else {  // swap through a free slot
        int t = freeSlot(from);
        if (t < 0) { finish(c, -1, "move: no free slot to swap through"); break; }
        st = opMove(to, t);
        if (okStatus(st)) st = opMove(from, to);
        if (okStatus(st)) st = opMove(t, from);
      }
      scheduleCurrent(150);
      if (okStatus(st)) finish(c, 0, "moved slot %d to %d", from, to);
      else finish(c, -1, "move: device refused (%d)", st);
      break;
    }
    case C_PSAVE:
    case C_PRENAME:
    case C_PCOPY:
    case C_PSWAP:
    case C_PREAD:
    case C_PWRITE:
      runPresetCmd(c);
      break;
    case C_IRLIST:
    case C_IRPUT:
    case C_IRDEL:
      runIrCmd(c);
      break;
    case C_UNDO: {
      char m[120];
      int st = store::undo((uint32_t)c.v, m, sizeof m);
      afterWrite();
      if (strstr(m, "IR ")) refreshIrs();  // an IR entry was put back
      finish(c, st == 0 ? 0 : -1, "%s", m);
      break;
    }
    case C_GALL: {
      static store::GlobalVal tmp[200];
      int n = store::readAllGlobals(tmp, 200);
      if (n >= 0) {
        lock();
        memcpy(gvals, tmp, sizeof(store::GlobalVal) * n);
        nG = n;
        unlock();
        finish(c, 0, "%d global settings", n);
      } else finish(c, -1, "reading the global settings failed (%d)", n);
      break;
    }
    case C_GREAD: {
      uint8_t vt;
      float v;
      int st = store::readGlobal(c.a, &vt, &v);
      if (st == 0) finish(c, 0, "%d %u %g", c.a, vt, v);
      else finish(c, -1, "global setting %d: read failed (%d)", c.a, st);
      break;
    }
    case C_GSET: {
      const store::GlobalDef *d = store::globalDef(c.a);
      if (!d) { finish(c, -1, "global setting %d is not in the bridge's table of writable settings", c.a); break; }
      float want = d->vtype == 1 && d->step > 0 ? roundf(c.v / d->step) * d->step : c.v;
      if (!(want >= d->min && want <= d->max)) { finish(c, -1, "%s: %g is outside %g..%g", d->name, want, d->min, d->max); break; }
      if (d->vtype != 1 && want != floorf(want)) { finish(c, -1, "%s: %g is not a whole number", d->name, want); break; }
      uint8_t vt;
      float old;
      if (store::readGlobal(c.a, &vt, &old) != 0) { finish(c, -1, "%s: could not read the current value; nothing changed", d->name); break; }
      if (vt != d->vtype) { finish(c, -1, "%s: the Stomp reports type %u, expected %u; nothing changed", d->name, vt, d->vtype); break; }
      char what[40];
      snprintf(what, sizeof what, "set %s", d->name);
      if (!store::rememberGlobal(c.a, vt, old, what)) { finish(c, -1, "%s: could not write the undo entry; nothing changed", d->name); break; }
      int st = store::writeGlobal(c.a, vt, want);
      float now = old;
      store::readGlobal(c.a, &vt, &now);
      char lo[32], ln[32];
      if (st == 0 && *store::globalLabel(d, old, lo, sizeof lo) && *store::globalLabel(d, now, ln, sizeof ln))
        finish(c, 0, "%s: %s -> %s", d->name, lo, ln);
      else if (st == 0) finish(c, 0, "%s: %g -> %g %s", d->name, old, now, d->unit);
      else finish(c, -1, "%s: the Stomp refused %g (%d)", d->name, want, st);
      break;
    }
    case C_REFRESH:
      logf("refresh requested");
      needList = true;
      nIrs = -1;  // re-read the IR list on first use
      scheduleCurrent(0);
      break;
    case C_DEBUG: {
      hx::Channel *chs[] = {&hx::cfg, &hx::editor, &hx::notify};
      if (c.a < 0 || c.a > 2) break;
      hx::Channel &ch = *chs[c.a];
      if (c.b == 2) {
        logf("debug: restarting without closing the channels");
        delay(300);
        ESP.restart();
      } else if (c.b == 3) {
        usbh::recover("debug");
      } else if (c.b == 4) {
        logf("debug: ignoring the Stomp for 10 s");
        delay(10000);
      } else if (c.b == 1) {
        logf("debug: no more keepalives on %s", ch.name);
        ch.mute = true;
      } else {
        logf("debug: reopening %s", ch.name);
        ch.up = false;
        ch.retryAt = millis();
      }
      break;
    }
    case C_RAW:
      hx::sendRaw(rawBuf, c.a, 400);
      break;
    case C_ECHOBLOB: {
      size_t len = 0;
      uint8_t *blob = nullptr;
      if (upBlob && upBlobLen) {  // a blob posted to /api/blob21 instead of the current preset
        blob = upBlob;
        len = upBlobLen;
        upBlob = nullptr;
        upBlobLen = 0;
      } else {
        int st = hx::request(hx::editor, 22, nullptr, 6000);
        if (st < 0) { logf("echo blob: op 22 failed (%d)", st); break; }
        MpTree t(hx::replyData(), hx::replyLen());
        mpack_node_t b = mpGet(t.root, 104);
        len = mpack_node_data_len(b);
        blob = (uint8_t *)malloc(len);
        if (blob) memcpy(blob, mpack_node_data(b), len);
      }
      if (!blob) { logf("echo blob: no memory for %u B", (unsigned)len); break; }
      int st = hx::request(hx::editor, 21, [&](mpack_writer_t *w) {
        mpack_start_map(w, 1);
        mpack_write_uint(w, 110);
        mpack_write_str(w, (const char *)blob, len);  // str16, as HX Edit sends it (bin is refused with 111: -3)
        mpack_finish_map(w);
      }, 6000);
      free(blob);
      String rs;
      if (st >= 0) {
        MpTree t(hx::replyData(), hx::replyLen());
        mpToText(t.root, rs, 200);
      }
      logf("echo blob: op 21 with the %u B blob -> status %d %s", (unsigned)len, st, rs.c_str());
      break;
    }
    case C_REQ: {
      size_t n = (size_t)c.v;
      hx::Channel &ch = c.a == 0 ? hx::cfg : hx::editor;
      uint16_t pad = reqPad;
      int st = hx::request(ch, (uint8_t)c.b, [n, pad](mpack_writer_t *w) {
        if (pad) {
          mpack_start_map(w, 2);
          mpack_write_uint(w, 107);
          mpack_write_uint(w, 0);
          mpack_write_uint(w, 120);
          mpack_start_str(w, pad);
          for (uint16_t i = 0; i < pad; i++) mpack_write_bytes(w, "x", 1);
          mpack_finish_str(w);
          mpack_finish_map(w);
        } else if (n) mpack_write_object_bytes(w, (const char *)rawBuf, n);
        else { mpack_start_map(w, 0); mpack_finish_map(w); }
      });
      reqStatus = st;
      reqReplyLen = 0;
      if (st >= 0) {
        reqReplyLen = min(hx::replyLen(), sizeof reqReply);
        memcpy(reqReply, hx::replyData(), reqReplyLen);
      }
      reqDone = reqId;
      break;
    }
    case C_SHUTDOWN:
      hx::closeAll();
      shuttingDown = true;
      break;
  }
}

bool bridgeCommand(const Cmd &c) { return xQueueSend(cmdQ, &c, 0) == pdTRUE; }

void bridgeShutdown(uint32_t timeoutMs) {
  Cmd c;
  c.kind = C_SHUTDOWN;
  if (!usbh::ready() || !bridgeCommand(c)) return;
  uint32_t t0 = millis();
  while (!shuttingDown && millis() - t0 < timeoutMs) delay(10);
}

// ---------------------------------------------------------------- connection management

static bool openChannel(hx::Channel &c) {
  bool ok = hx::open(c);
  if (ok && &c == &hx::cfg) {
    // OpenHX's session start on the storage channel.
    ok = hx::request(hx::cfg, 254, writeEmptyMap) >= 0;
    if (!ok) hx::cfg.up = false;
    needList = true;
    nIrs = -1;
  }
  // After the editor or notify channel (re)opens, changes may have been missed: re-read.
  if (ok && &c != &hx::cfg) scheduleCurrent(200);
  c.retryAt = millis() + (ok ? 0 : 3000);
  return ok;
}

static void health() {
  uint32_t now = millis();
  bool changed = false;
  // Every open channel hears from the Stomp at least once a second. All of them silent: its USB side
  // froze (seen 2026-12-24, both directions within 0.2 s). Starting the endpoints over clears that.
  bool anyOpen = false, allSilent = true;
  for (hx::Channel *c : {&hx::cfg, &hx::editor, &hx::notify})
    if (c->up) {
      anyOpen = true;
      if ((int32_t)(now - c->lastRx) < 4000) allSilent = false;
    }
  if (anyOpen && allSilent) {
    usbh::recover("nothing received for 4 s");
    return;
  }
  for (hx::Channel *c : {&hx::cfg, &hx::editor, &hx::notify}) {
    // The device answers each of our keepalives with its own; silence or repeated request
    // failures mean the channel is gone. (Opening another channel pumps packets, so take the
    // time again per channel.)
    now = millis();
    int32_t silent = (int32_t)(now - c->lastRx);
    if (c->up && (c->fails >= 2 || (c->keepalivesIn > 0 && silent > 8000))) {
      logf("%s channel stopped answering (fails %d, silent %ld ms, seq %u, rx %lu, device has %lu, sent %lu); reopening", c->name, c->fails,
           (long)silent, c->seq, (unsigned long)c->rx, (unsigned long)(c->devGot - 0x200), (unsigned long)c->txCount);
      c->up = false;
      c->retryAt = now;
      changed = true;
    }
    if (!c->up && (int32_t)(now - c->retryAt) >= 0) {
      // Nothing open: only try the first channel, so a Stomp that doesn't answer holds up the
      // rest of the bridge (and with it the web page) as little as possible.
      if (c != &hx::cfg && !hx::cfg.up && !hx::editor.up && !hx::notify.up) continue;
      openChannel(*c);
      changed = true;
    }
  }
  // Attached but nothing answers: the Stomp's USB side is stuck (seen after the bridge reset
  // without closing its sessions). Only a replug clears that; the page says so.
  now = millis();
  bool anyUp = hx::cfg.up || hx::editor.up || hx::notify.up;
  if (anyUp) lastAnyUp = now;
  bool stuck = !anyUp && now - lastAnyUp > 15000;
  lock();
  if (S.stuck != stuck) changed = true;
  S.stuck = stuck;
  unlock();
  if (changed) sendStatus();
  if (now - lastStats > 60000) {
    lastStats = now;
    uint32_t in, drop;
    usbh::stats(in, drop);
    logf("stats: usb in %u (dropped %u); keepalives from device cfg %u editor %u notify %u; heap %u", in, drop,
         hx::cfg.keepalivesIn, hx::editor.keepalivesIn, hx::notify.keepalivesIn, ESP.getFreeHeap());
  }
}

static void task(void *) {
  bool wasReset = false;
  for (;;) {
#ifndef HX_WINDOWS
    static uint32_t hungLogged = 0;
    uint32_t hung = hungSeconds();
    if (hung && hung != hungLogged) logf("watchdog: a task has not answered for %lu s", (unsigned long)hung);
    hungLogged = hung;
    if (hung >= 15) {
      logf("watchdog: closing the channels and restarting");
      if (usbh::ready()) hx::closeAll();
      delay(100);
      ESP.restart();
    }
#endif
    if (usbh::releaseRequested()) {  // Windows: handing the Stomp to HX Edit; close our sessions first
      if (usbh::ready()) hx::closeAll();
      usbh::release();
    }
    usbh::Event e = usbh::service();
    if (e == usbh::ATTACHED) {
      // Full speed: host packets must stay short, 44 data bytes (60-byte packets), windows of
      // 44 x 11 + 28. High speed: HX Edit's way, up to 496 per packet (a full 512-byte packet)
      // and at most 512 bytes unacked, see hxproto.cpp.
      bool hs = usbh::maxPacket() > 64;
      hx::tune.piece = hs ? usbh::maxPacket() - 16 : 44;
      hx::tune.fullData = hs ? hx::tune.piece : 0;
      hx::tune.credit = hs;
      hx::markAllDown(wasReset);
      wasReset = false;
      lastAnyUp = millis();
      delay(300);
      openChannel(hx::cfg);
      openChannel(hx::editor);
      openChannel(hx::notify);
      sendStatus();
    } else if (e == usbh::DETACHED || e == usbh::RESET) {
      wasReset = e == usbh::RESET;
      hx::markAllDown(wasReset);
      lock();
      S.stuck = false;
      S.havePreset = false;
      S.nblocks = 0;
      S.presetCount = 0;
      unlock();
      sendStatus();
      wsBroadcast(presetJson());
    }
    if (!usbh::ready()) {
      Cmd c;
      if (xQueueReceive(cmdQ, &c, pdMS_TO_TICKS(100)) == pdTRUE) logf("command ignored: no Stomp connected");
      continue;
    }
    hx::pump(10);
    hx::keepalives();
    if (!shuttingDown) health();
    Cmd c;
    while (xQueueReceive(cmdQ, &c, 0) == pdTRUE) runCommand(c);
    flushParams(false);
    if (needList && hx::cfg.up) needList = !readPresetList();
    if (currentAt && (int32_t)(millis() - currentAt) >= 0 && hx::editor.up) {
      currentAt = 0;
      if (!readCurrent()) scheduleCurrent(2000);
    }
  }
}

void bridgeBegin() {
  cmdQ = xQueueCreate(32, sizeof(Cmd));
  hx::begin(onNotify);
  usbh::begin();
  xTaskCreatePinnedToCore(task, "hx", 12288, nullptr, 5, nullptr, 1);
}

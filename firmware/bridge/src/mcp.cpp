// MCP endpoint (Model Context Protocol, Streamable HTTP transport): POST /mcp with one JSON-RPC
// message, answered with application/json. Stateless: no sessions, no server-to-client stream.
// Tools work on the edit buffer like the phone page, plus stored presets and global settings.
// Every stored-preset write names the preset the caller expects in the target slot (refused
// otherwise), and the bridge keeps what it replaces in the undo log (list_undo / undo).
#include "mcp.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>

#include <map>
#include <vector>

#include "bridge.h"
#include "log.h"
#include "models.h"
#include "state.h"
#include "store.h"
#include "web.h"

using namespace st;

namespace {

const char *PROTO_DEFAULT = "2025-06-18";
const char *PROTOS[] = {"2025-06-18", "2025-03-26", "2024-11-05"};

// ---- model table helpers -------------------------------------------------------------------

struct PRow {
  String name, disp;
  int vt = 1;
  float lo = 0, hi = 1;
};
struct MInfo {
  String name, cat;
  int kind = -1, np = 0;
  std::vector<PRow> p;
};
struct DInfo {
  float scale = 1, offset = 0;
  String unit;
  std::vector<String> choices;
};

std::vector<String> split(const String &s, char sep) {
  std::vector<String> out;
  int a = 0;
  while (true) {
    int b = s.indexOf(sep, a);
    if (b < 0) {
      out.push_back(s.substring(a));
      return out;
    }
    out.push_back(s.substring(a, b));
    a = b + 1;
  }
}

bool parseM(const String &l, int &id, MInfo &m) {
  auto f = split(l, '\t');
  if (f.size() < 7 || f[0] != "M") return false;
  id = f[1].toInt();
  m.kind = f[2].toInt();
  m.cat = f[3];
  m.name = f[4];
  m.np = f[5].toInt();
  m.p.clear();
  if (f[6].length())
    for (auto &ps : split(f[6], '|')) {
      auto q = split(ps, '~');
      PRow r;
      r.name = q.size() > 0 ? q[0] : "";
      r.vt = q.size() > 1 && q[1].length() && q[1] != "None" ? q[1].toInt() : 1;
      r.lo = q.size() > 2 ? (q[2] == "True" ? 1 : q[2].toFloat()) : 0;
      r.hi = q.size() > 3 ? (q[3] == "True" ? 1 : q[3].toFloat()) : 1;
      r.disp = q.size() > 4 ? q[4] : "";
      m.p.push_back(r);
    }
  return true;
}

// One pass over models.tsv: the M lines for these ids, then the D lines they use.
void loadInfo(const std::vector<int> &ids, std::map<int, MInfo> &ms, std::map<String, DInfo> &ds) {
  File f = LittleFS.open(models::PATH, "r");
  if (!f) return;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    if (l.length() < 3) continue;
    if (l[0] == 'M') {
      int a = l.indexOf('\t', 2);
      int id = l.substring(2, a).toInt();
      bool want = false;
      for (int x : ids) want |= x == id;
      if (!want) continue;
      MInfo m;
      if (parseM(l, id, m)) {
        for (auto &r : m.p)
          if (r.disp.length()) ds[r.disp];
        ms[id] = m;
      }
    } else if (l[0] == 'D') {
      auto fd = split(l, '\t');
      if (fd.size() < 6 || !ds.count(fd[1])) continue;
      DInfo &d = ds[fd[1]];
      d.scale = fd[2].toFloat();
      d.offset = fd[3].toFloat();
      d.unit = fd[4];
      if (fd[5].length()) d.choices = split(fd[5], '|');
    }
  }
}

// Catalog row for value index k of a block (blocks saved by older firmware have fewer plain
// params; the "@" params follow the block's own plain count).
const PRow *rowFor(const Block &b, const MInfo &m, int k) {
  int idx = k < b.np ? k : m.np + (k - b.np);
  return idx >= 0 && idx < (int)m.p.size() ? &m.p[idx] : nullptr;
}

String display(const PRow &r, const DInfo *d, float v) {
  char buf[48];
  if (d && d->choices.size()) {
    int n = d->choices.size(), i = (int)lroundf(v);
    if (n == (int)lroundf(r.hi - r.lo) + 1 && r.lo != 0) i -= (int)lroundf(r.lo);
    if (i >= 0 && i < n) return d->choices[i];
  }
  if (r.vt == 2) return v != 0 ? "On" : "Off";
  float x = v * (d ? d->scale : 1) + (d ? d->offset : 0);
  if (r.vt == 0) snprintf(buf, sizeof buf, "%d", (int)lroundf(x));
  else snprintf(buf, sizeof buf, fabsf(x) >= 100 ? "%.0f" : fabsf(x) >= 10 ? "%.1f" : "%.2f", x);
  String s(buf);
  if (d && d->unit.length()) s += " " + d->unit;
  return s;
}

// ---- tools -----------------------------------------------------------------------------------

struct Ctx {
  JsonObjectConst args;
  String text;  // tool result text
  bool error = false;
  void fail(const String &m) {
    text = m;
    error = true;
  }
};

void wdtYield() {
  esp_task_wdt_reset();
  delay(10);
}

bool runCmd(Cmd c, Ctx &x, uint32_t timeoutMs = 4000) {
  int st = 0;
  String msg;
  if (!bridgeRun(c, timeoutMs, st, msg)) {
    x.fail(msg + " Check get_preset.");
    return false;
  }
  x.text = msg;
  if (st < 0) x.error = true;
  return st >= 0;
}

bool live(Ctx &x) {
  lock();
  bool ok = S.usb && S.editorUp && S.havePreset;
  unlock();
  if (!ok) x.fail("The Stomp is not connected to the bridge right now.");
  return ok;
}

void waitSettled(uint32_t ms) {  // the bridge re-reads the preset shortly after a change
  uint32_t t = millis();
  while (millis() - t < ms) wdtYield();
}

String presetText() {
  std::vector<Block> bl;
  char name[32];
  int pos, snap, n;
  float tempo;
  char snaps[NSNAP][20];
  lock();
  pos = S.pos;
  snap = S.snap;
  tempo = S.tempo;
  strlcpy(name, S.name, sizeof name);
  memcpy(snaps, S.snaps, sizeof snaps);
  n = S.nblocks;
  for (int i = 0; i < n; i++) bl.push_back(S.blocks[i]);
  unlock();
  std::vector<int> ids;
  for (auto &b : bl) ids.push_back(b.model);
  std::map<int, MInfo> ms;
  std::map<String, DInfo> ds;
  loadInfo(ids, ms, ds);

  JsonDocument d;
  d["preset"] = pos + 1;
  d["position"] = pos;
  d["name"] = name;
  d["snapshot"] = snap;
  JsonArray sn = d["snapshots"].to<JsonArray>();
  for (int i = 0; i < NSNAP; i++) sn.add(snaps[i]);
  if (tempo > 0) d["tempo_bpm"] = tempo;
  JsonArray arr = d["blocks"].to<JsonArray>();
  for (auto &b : bl) {
    JsonObject o = arr.add<JsonObject>();
    o["slot"] = b.slot;
    o["path"] = b.pathB ? "B" : "A";
    o["model"] = b.model;
    auto it = ms.find(b.model);
    if (it != ms.end()) {
      o["name"] = it->second.name;
      o["category"] = it->second.cat;
    }
    o["on"] = b.on;
    JsonArray ps = o["params"].to<JsonArray>();
    for (int k = 0; k < b.n && k < MAX_PARAMS; k++) {
      JsonObject p = ps.add<JsonObject>();
      p["i"] = k;
      const PRow *r = it != ms.end() ? rowFor(b, it->second, k) : nullptr;
      float v = b.p[k].v;
      if (b.p[k].t == V_BOOL) p["value"] = v != 0;
      else if (b.p[k].t == V_INT) p["value"] = (int)lroundf(v);
      else p["value"] = roundf(v * 10000) / 10000;
      if (r) {
        p["name"] = r->name;
        p["min"] = r->lo;
        p["max"] = r->hi;
        auto di = ds.find(r->disp);
        p["shown"] = display(*r, di != ds.end() ? &di->second : nullptr, v);
      }
    }
  }
  String s;
  serializeJson(d, s);
  return s;
}

void tGetPreset(Ctx &x) {
  if (!live(x)) return;
  x.text = presetText();
}

void tListPresets(Ctx &x) {
  String q = x.args["query"] | "";
  q.toLowerCase();
  JsonDocument d;
  JsonArray a = d.to<JsonArray>();
  lock();
  int n = S.presetCount, cur = S.pos;
  for (int i = 0; i < n; i++) {
    String nm = S.presets[i];
    String l = nm;
    l.toLowerCase();
    if (q.length() && l.indexOf(q) < 0) continue;
    JsonObject o = a.add<JsonObject>();
    o["position"] = i;
    o["preset"] = i + 1;
    o["name"] = nm;
    if (i == cur) o["current"] = true;
  }
  unlock();
  serializeJson(d, x.text);
}

void tSelectPreset(Ctx &x) {
  if (!live(x)) return;
  int pos = x.args["position"] | -1;
  if (pos < 0 || pos >= MAX_PRESETS) return x.fail("position must be 0-127 (preset number minus 1)");
  Cmd c;
  c.kind = C_SELECT;
  c.a = pos;
  bridgeCommand(c);
  uint32_t t = millis();
  bool done = false;
  while (millis() - t < 4000 && !done) {
    wdtYield();
    lock();
    done = S.pos == pos && !S.loading && S.havePreset;
    unlock();
  }
  if (!done) return x.fail("Asked the Stomp to load it, but it did not confirm in time.");
  waitSettled(300);
  x.text = presetText();
}

void tSelectSnapshot(Ctx &x) {
  if (!live(x)) return;
  int n = x.args["snapshot"] | -1;
  if (n < 0 || n >= NSNAP) return x.fail("snapshot must be 0-3");
  Cmd c;
  c.kind = C_SNAP;
  c.a = n;
  bridgeCommand(c);
  waitSettled(900);
  x.text = presetText();
}

Block *blockAt(int slot, Block &copy) {
  lock();
  Block *b = findBlock(slot);
  if (b) copy = *b;
  unlock();
  return b ? &copy : nullptr;
}

void tSetBlock(Ctx &x) {
  if (!live(x)) return;
  int slot = x.args["slot"] | -1;
  Block b;
  if (!blockAt(slot, b)) return x.fail("No block in that slot; see get_preset.");
  Cmd c;
  c.kind = C_TOGGLE;
  c.a = slot;
  c.b = (x.args["on"] | false) ? 1 : 0;
  bridgeCommand(c);
  waitSettled(200);
  x.text = String("Block in slot ") + slot + (c.b ? " is on." : " is off.");
}

void tSetParam(Ctx &x) {
  if (!live(x)) return;
  int slot = x.args["slot"] | -1;
  Block b;
  if (!blockAt(slot, b)) return x.fail("No block in that slot; see get_preset.");
  std::map<int, MInfo> ms;
  std::map<String, DInfo> ds;
  loadInfo({(int)b.model}, ms, ds);
  MInfo *m = ms.count(b.model) ? &ms[b.model] : nullptr;
  int k = -1;
  JsonVariantConst pv = x.args["param"];
  if (pv.is<int>()) k = pv.as<int>();
  else if (pv.is<const char *>() && m) {
    String want = pv.as<const char *>();
    for (int i = 0; i < b.n; i++) {
      const PRow *r = rowFor(b, *m, i);
      if (r && r->name.equalsIgnoreCase(want)) k = i;
    }
  }
  if (k < 0 || k >= b.n) return x.fail("Unknown param; use its name or index i from get_preset.");
  const PRow *r = m ? rowFor(b, *m, k) : nullptr;
  const DInfo *di = r && ds.count(r->disp) ? &ds[r->disp] : nullptr;
  JsonVariantConst vv = x.args["value"];
  float v;
  if (vv.is<bool>()) v = vv.as<bool>() ? 1 : 0;
  else if (vv.is<float>()) v = vv.as<float>();
  else if (vv.is<const char *>()) {
    String s = vv.as<const char *>();
    int found = -1;
    if (di)
      for (size_t i = 0; i < di->choices.size(); i++)
        if (di->choices[i].equalsIgnoreCase(s)) found = i;
    if (found >= 0) {
      v = found;
      if (r && (int)di->choices.size() == (int)lroundf(r->hi - r->lo) + 1 && r->lo != 0) v += r->lo;
    } else if (s.equalsIgnoreCase("on") || s.equalsIgnoreCase("true")) v = 1;
    else if (s.equalsIgnoreCase("off") || s.equalsIgnoreCase("false")) v = 0;
    else return x.fail("value must be a number (raw, as in get_preset), true/false, or one of the choice names");
  } else return x.fail("value is missing");
  if (r && r->vt != 2 && (v < r->lo - 1e-4 || v > r->hi + 1e-4)) {
    char e[96];
    snprintf(e, sizeof e, "%s takes %g to %g (raw value, as in get_preset)", r->name.c_str(), r->lo, r->hi);
    return x.fail(e);
  }
  Cmd c;
  c.kind = C_PARAM;
  c.a = slot;
  c.b = k;
  c.v = v;
  bridgeCommand(c);
  waitSettled(250);
  x.text = (r ? r->name : String("param ") + k) + " = " + (r ? display(*r, di, v) : String(v));
}

void tFindModels(Ctx &x) {
  String q = x.args["query"] | "";
  String cat = x.args["category"] | "";
  JsonDocument d;
  JsonArray a = d.to<JsonArray>();
  int n = 0;
  models::search(q.c_str(), [&](const String &l) {
    int id;
    MInfo m;
    if (!parseM(l, id, m)) return true;
    if (cat.length() && !m.cat.equalsIgnoreCase(cat)) return true;
    if (m.kind == 0) return true;
    JsonObject o = a.add<JsonObject>();
    o["model"] = id;
    o["name"] = m.name;
    o["category"] = m.cat;
    if (m.kind == 32) o["dual_only"] = true;
    return ++n < 40;
  });
  if (!models::ready()) return x.fail("The model table is not on the bridge (run tools/make_catalog.py --upload).");
  serializeJson(d, x.text);
  if (n >= 40) x.text += "\n(first 40 matches; narrow the query)";
}

void tModelInfo(Ctx &x) {
  int id = x.args["model"] | -1;
  String l;
  MInfo m;
  if (!models::line('M', String(id).c_str(), l) || !parseM(l, id, m)) return x.fail("Unknown model id.");
  JsonDocument d;
  d["model"] = id;
  d["name"] = m.name;
  d["category"] = m.cat;
  JsonArray ps = d["params"].to<JsonArray>();
  for (auto &r : m.p) {
    JsonObject o = ps.add<JsonObject>();
    o["name"] = r.name;
    o["min"] = r.lo;
    o["max"] = r.hi;
    o["type"] = r.vt == 0 ? "int" : r.vt == 2 ? "bool" : "float";
  }
  serializeJson(d, x.text);
}

void tAddBlock(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_ADD;
  c.a = x.args["slot"] | -1;
  c.b = x.args["model"] | -1;
  c.v = (x.args["model2"] | -1) + 1;
  if (c.a < 0 || c.b < 0) return x.fail("slot and model are required");
  if (runCmd(c, x)) waitSettled(400);
}

void tReplace(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_MODEL;
  c.a = x.args["slot"] | -1;
  c.b = x.args["model"] | -1;
  if (runCmd(c, x)) waitSettled(400);
}

void tDelete(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_DEL;
  c.a = x.args["slot"] | -1;
  if (runCmd(c, x)) waitSettled(400);
}

void tMove(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_MOVE;
  c.a = x.args["slot"] | -1;
  c.b = x.args["to"] | -1;
  if (runCmd(c, x, 6000)) waitSettled(400);
}

// Copies a string argument into a fixed field (truncated; the bridge cleans names).
void strArg(Ctx &x, const char *key, char *out, size_t cap) { strlcpy(out, x.args[key] | "", cap); }

bool posArg(Ctx &x, const char *key, int16_t &out) {
  if (!x.args[key].is<int>()) {
    x.fail(String(key) + " (0-127) is required");
    return false;
  }
  int v = x.args[key].as<int>();
  if (v < 0 || v >= MAX_PRESETS) {
    x.fail(String(key) + " must be 0-127");
    return false;
  }
  out = v;
  return true;
}

void tSave(Ctx &x) {  // save_to_scratch: position 13, whatever it is called now
  if (!live(x)) return;
  Cmd c;
  c.kind = C_PSAVE;
  c.a = SCRATCH_POS;
  lock();
  strlcpy(c.expect, S.presets[SCRATCH_POS], sizeof c.expect);
  unlock();
  strArg(x, "name", c.name, sizeof c.name);
  if (!c.name[0]) strlcpy(c.name, "CLAUDE TEST", sizeof c.name);
  runCmd(c, x, 15000);
}

void tSavePreset(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_PSAVE;
  if (!posArg(x, "position", c.a)) return;
  strArg(x, "expect_name", c.expect, sizeof c.expect);
  strArg(x, "name", c.name, sizeof c.name);
  runCmd(c, x, 15000);
}

void tRename(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_PRENAME;
  if (!posArg(x, "position", c.a)) return;
  strArg(x, "expect_name", c.expect, sizeof c.expect);
  strArg(x, "name", c.name, sizeof c.name);
  runCmd(c, x, 15000);
}

void tCopy(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_PCOPY;
  if (!posArg(x, "from", c.a) || !posArg(x, "to", c.b)) return;
  strArg(x, "expect_name", c.expect, sizeof c.expect);
  strArg(x, "name", c.name, sizeof c.name);
  runCmd(c, x, 20000);
}

void tSwap(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_PSWAP;
  if (!posArg(x, "a", c.a) || !posArg(x, "b", c.b)) return;
  strArg(x, "expect_name_a", c.expect, sizeof c.expect);
  strArg(x, "expect_name_b", c.name, sizeof c.name);
  runCmd(c, x, 25000);
}

void tListUndo(Ctx &x) { x.text = undoJson(); }

void tUndo(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_UNDO;
  c.v = x.args["seq"] | 0;
  runCmd(c, x, 20000);
}

void tGetGlobals(Ctx &x) {
  if (!live(x)) return;
  x.text = globalsJson();
}

void tSetGlobal(Ctx &x) {
  if (!live(x)) return;
  Cmd c;
  c.kind = C_GSET;
  c.a = x.args["id"] | -1;
  if (!x.args["value"].is<float>() && !x.args["value"].is<bool>()) {
    x.fail("value (a number) is required");
    return;
  }
  c.v = x.args["value"].is<bool>() ? (x.args["value"].as<bool>() ? 1.f : 0.f) : x.args["value"].as<float>();
  runCmd(c, x, 6000);
}

struct Tool {
  const char *name, *desc, *schema;
  void (*fn)(Ctx &);
  bool readOnly;
  bool destructive;  // replaces stored data (kept in the undo log)
};

const char *S_NONE = R"({"type":"object","properties":{}})";
const char *S_SLOT = R"({"type":"object","properties":{"slot":{"type":"integer","description":"Block slot from get_preset: 1-8 path A, 11-18 path B"}},"required":["slot"]})";

const Tool TOOLS[] = {
    {"get_preset",
     "The preset loaded on the HX Stomp right now: name, snapshots, and every block with its slot, model, on/off and "
     "params. Each param has its raw value (what set_param takes), its min/max, and 'shown', the value as the "
     "Stomp displays it.",
     S_NONE, tGetPreset, true},
    {"list_presets", "Stored presets (position 0-127, shown on the Stomp as position+1). Optional name filter.",
     R"({"type":"object","properties":{"query":{"type":"string"}}})", tListPresets, true},
    {"select_preset",
     "Load a stored preset into the edit buffer (position 0-127). Unsaved edits to the current preset are discarded. "
     "Returns the new preset like get_preset.",
     R"({"type":"object","properties":{"position":{"type":"integer","minimum":0,"maximum":127}},"required":["position"]})",
     tSelectPreset, false},
    {"select_snapshot", "Switch to snapshot 0-3 of the current preset.",
     R"({"type":"object","properties":{"snapshot":{"type":"integer","minimum":0,"maximum":3}},"required":["snapshot"]})",
     tSelectSnapshot, false},
    {"set_block_enabled", "Turn a block on or off (edit buffer).",
     R"({"type":"object","properties":{"slot":{"type":"integer"},"on":{"type":"boolean"}},"required":["slot","on"]})",
     tSetBlock, false},
    {"set_param",
     "Set one block parameter in the edit buffer. param = name or index i from get_preset. value = raw number in "
     "the param's min..max (e.g. Mix 0.35 shows as 35 %), true/false, or a choice name such as '1/8 Dotted'.",
     R"({"type":"object","properties":{"slot":{"type":"integer"},"param":{"type":["string","integer"]},"value":{"type":["number","string","boolean"]}},"required":["slot","param","value"]})",
     tSetParam, false},
    {"find_models",
     "Search the model list by name or category (amp, cab, cabmicirs, delay, reverb, distortion, modulation, "
     "compressor, eq, filter, wah, pitch-synth, volumepan, gate, sendreturn, preamp). Returns model ids.",
     R"({"type":"object","properties":{"query":{"type":"string"},"category":{"type":"string"}}})", tFindModels, true},
    {"model_info", "Names and raw ranges of a model's params.",
     R"({"type":"object","properties":{"model":{"type":"integer"}},"required":["model"]})", tModelInfo, true},
    {"add_block",
     "Add a block in an empty slot (1-8 path A, 11-18 path B; at most 8 blocks per preset). For an amp+cab or "
     "dual cab block, also give model2 (the cab). Edit buffer only.",
     R"({"type":"object","properties":{"slot":{"type":"integer"},"model":{"type":"integer"},"model2":{"type":"integer"}},"required":["slot","model"]})",
     tAddBlock, false},
    {"replace_model", "Change the model of the block in a slot, keeping its place. Edit buffer only.",
     R"({"type":"object","properties":{"slot":{"type":"integer"},"model":{"type":"integer"}},"required":["slot","model"]})",
     tReplace, false},
    {"delete_block", "Remove the block in a slot. Edit buffer only.", S_SLOT, tDelete, false},
    {"move_block", "Move a block to another slot; if that slot has a block, the two swap. Edit buffer only.",
     R"({"type":"object","properties":{"slot":{"type":"integer"},"to":{"type":"integer"}},"required":["slot","to"]})",
     tMove, false},
    {"save_to_scratch",
     "Save the edit buffer into position 13 (shown as 14), the scratch slot for experiments ('CLAUDE TEST'). Its "
     "old content goes to the undo log.",
     R"({"type":"object","properties":{"name":{"type":"string","maxLength":16,"description":"Optional name; default CLAUDE TEST"}}})",
     tSave, false, true},
    {"save_preset",
     "Save the edit buffer over a stored preset. expect_name must be the name that position holds now (from "
     "list_presets), or the save is refused; this guards against a stale or wrong position. The old content goes "
     "to the undo log. name: the new name (default: keep expect_name). Max 16 ASCII characters.",
     R"({"type":"object","properties":{"position":{"type":"integer","minimum":0,"maximum":127},"expect_name":{"type":"string"},"name":{"type":"string","maxLength":16}},"required":["position","expect_name"]})",
     tSavePreset, false, true},
    {"rename_preset", "Rename a stored preset. expect_name = its name now (refused otherwise). Kept in the undo log.",
     R"({"type":"object","properties":{"position":{"type":"integer","minimum":0,"maximum":127},"expect_name":{"type":"string"},"name":{"type":"string","maxLength":16}},"required":["position","expect_name","name"]})",
     tRename, false, true},
    {"copy_preset",
     "Copy stored preset 'from' over position 'to' (as stored; unsaved edits aren't included). expect_name = the "
     "name at 'to' now (refused otherwise); its old content goes to the undo log. name: optional new name for the "
     "copy. If 'to' is the loaded preset, it is reloaded and unsaved edits are lost.",
     R"({"type":"object","properties":{"from":{"type":"integer","minimum":0,"maximum":127},"to":{"type":"integer","minimum":0,"maximum":127},"expect_name":{"type":"string"},"name":{"type":"string","maxLength":16}},"required":["from","to","expect_name"]})",
     tCopy, false, true},
    {"swap_presets",
     "Swap two stored presets. expect_name_a / expect_name_b = their names now (refused otherwise). Both go to the "
     "undo log first. The loaded preset is reloaded (unsaved edits are lost).",
     R"({"type":"object","properties":{"a":{"type":"integer","minimum":0,"maximum":127},"b":{"type":"integer","minimum":0,"maximum":127},"expect_name_a":{"type":"string"},"expect_name_b":{"type":"string"}},"required":["a","b","expect_name_a","expect_name_b"]})",
     tSwap, false, true},
    {"list_undo",
     "The undo log, newest first: every stored-preset and global-setting change the bridge made, with what it "
     "replaced. seq identifies an entry for undo.",
     S_NONE, tListUndo, true},
    {"undo",
     "Put back what an undo-log entry replaced (seq; default: the newest change not undone yet, so repeated calls "
     "walk back through the history). The current content is logged first, so an undo can be undone by its seq.",
     R"({"type":"object","properties":{"seq":{"type":"integer","minimum":1}}})", tUndo, false, true},
    {"get_globals",
     "The global settings the bridge can change, with their current values, ranges and units.",
     S_NONE, tGetGlobals, true},
    {"set_global",
     "Change a global setting (id from get_globals; only those are allowed, within their range). The old value goes "
     "to the undo log. Global settings affect every preset.",
     R"({"type":"object","properties":{"id":{"type":"integer"},"value":{"type":["number","boolean"]}},"required":["id","value"]})",
     tSetGlobal, false, true},
};

String rpcResult(JsonVariantConst id, const std::function<void(JsonObject)> &fill) {
  JsonDocument d;
  d["jsonrpc"] = "2.0";
  d["id"] = id;
  fill(d["result"].to<JsonObject>());
  String s;
  serializeJson(d, s);
  return s;
}

String rpcError(JsonVariantConst id, int code, const char *msg) {
  JsonDocument d;
  d["jsonrpc"] = "2.0";
  d["id"] = id;
  d["error"]["code"] = code;
  d["error"]["message"] = msg;
  String s;
  serializeJson(d, s);
  return s;
}

// Returns the response body, or "" for a notification (HTTP 202).
String handle(const char *body, size_t len) {
  JsonDocument in;
  if (deserializeJson(in, body, len)) return rpcError(JsonVariantConst(), -32700, "parse error");
  if (in.is<JsonArray>()) return rpcError(JsonVariantConst(), -32600, "batches are not supported");
  JsonVariantConst id = in["id"];
  String method = in["method"] | "";
  if (id.isNull()) return "";  // notifications (initialized, cancelled, ...)
  if (method == "initialize") {
    String want = in["params"]["protocolVersion"] | "";
    const char *ver = PROTO_DEFAULT;
    for (const char *p : PROTOS)
      if (want == p) ver = p;
    return rpcResult(id, [&](JsonObject r) {
      r["protocolVersion"] = ver;
      r["capabilities"]["tools"]["listChanged"] = false;
      r["serverInfo"]["name"] = "hx-bridge";
      r["serverInfo"]["version"] = __DATE__;
      r["instructions"] =
          "Controls a Line 6 HX Stomp XL through the HX bridge. Read get_preset first. Edits change the edit buffer "
          "only (selecting another preset discards them) until saved: save_preset writes over a stored preset "
          "(name the preset you expect there), save_to_scratch uses position 13 'CLAUDE TEST' for experiments. "
          "Every stored-preset and global-setting change is kept in the undo log (list_undo, undo). Prefer the "
          "scratch slot unless the user asked to change a particular preset.";
    });
  }
  if (method == "ping") return rpcResult(id, [](JsonObject) {});
  if (method == "tools/list")
    return rpcResult(id, [](JsonObject r) {
      JsonArray a = r["tools"].to<JsonArray>();
      for (auto &t : TOOLS) {
        JsonObject o = a.add<JsonObject>();
        o["name"] = t.name;
        o["description"] = t.desc;
        JsonDocument sd;
        deserializeJson(sd, t.schema);
        o["inputSchema"] = sd;
        o["annotations"]["readOnlyHint"] = t.readOnly;
        if (!t.readOnly) o["annotations"]["destructiveHint"] = t.destructive;
      }
    });
  if (method == "tools/call") {
    String name = in["params"]["name"] | "";
    for (auto &t : TOOLS)
      if (name == t.name) {
        Ctx x;
        x.args = in["params"]["arguments"].as<JsonObjectConst>();
        logf("mcp: %s", t.name);
        t.fn(x);
        return rpcResult(id, [&](JsonObject r) {
          JsonObject c = r["content"].to<JsonArray>().add<JsonObject>();
          c["type"] = "text";
          c["text"] = x.text;
          r["isError"] = x.error;
        });
      }
    return rpcError(id, -32602, "unknown tool");
  }
  return rpcError(id, -32601, "method not found");
}

}  // namespace

// A handler of its own: MCP clients send "Accept: application/json, text/event-stream", which
// makes the web library treat the request as an event stream and skip ordinary handlers.
class McpHandler : public AsyncWebHandler {
public:
  bool canHandle(AsyncWebServerRequest *r) const override {
    return r->url() == "/mcp" && (r->method() == HTTP_POST || r->method() == HTTP_GET || r->method() == HTTP_DELETE);
  }
  bool isRequestHandlerTrivial() const override { return false; }  // we need the body
  void handleBody(AsyncWebServerRequest *r, uint8_t *data, size_t len, size_t index, size_t total) override {
    if (total > 16384) return;
    if (!index) {
      free(r->_tempObject);
      r->_tempObject = calloc(total + 1, 1);
    }
    char *buf = (char *)r->_tempObject;
    if (buf && index + len <= total) memcpy(buf + index, data, len);
  }
  void handleRequest(AsyncWebServerRequest *r) override {
    if (r->method() != HTTP_POST) return r->send(405, "text/plain", "POST JSON-RPC to /mcp\n");
    char *buf = (char *)r->_tempObject;  // freed by the request (free())
    if (!buf) return r->send(400, "text/plain", "empty or too large body\n");
    String out = handle(buf, strlen(buf));
    if (!out.length()) return r->send(202);
    r->send(200, "application/json", out);
  }
};

void mcpBegin(AsyncWebServer &server) { server.addHandler(new McpHandler()); }

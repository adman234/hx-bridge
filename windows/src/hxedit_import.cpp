// The model catalog, built from the HX Edit installed on this PC: the same two files that
// tools/make_catalog.py makes for the XIAO (its header explains where each piece comes from and how
// it was checked). Everything read here belongs to Line 6, so it is read from the user's own install
// and never shipped with the exe.
#include "hxedit_import.h"

#include <windows.h>
#include <shlobj.h>

#include <ArduinoJson.h>
#include <Preferences.h>

#include <algorithm>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <vector>

#include "log.h"
#include "platform_win.h"

namespace {

const char *IMPORT_VERSION = "1";  // raise it when the output changes: every PC imports again
const uint32_t STOMP_XL = 0x0021000B;

// Plain-param counts the Stomp reports for models whose HX Edit files leave some params out
// (measured with tools/map_models.py sweep; every other model matches its files).
const struct {
  const char *symbol;
  int np;
} NP_FROM_STOMP[] = {
    {"HD2_DL4MultiheadStereo", 13},
    {"HD2_ReverbNonLinearMono", 18},
    {"HD2_ReverbNonLinearStereo", 19},
    {"VIC_FeedbackSimMono", 13},
};

const char *SPEC_KEYS[] = {"format", "formatUnits", "minimumValue", "maximumValue", "dspToDisplayScale", "dspToDisplayIntegerOffset", "isDiscrete"};

std::wstring hxEditDir() {
  PWSTR p = nullptr;
  std::wstring d;
  if (SHGetKnownFolderPath(FOLDERID_ProgramFilesX86, 0, nullptr, &p) == S_OK) d = std::wstring(p) + L"\\Line6\\HX Edit";
  CoTaskMemFree(p);
  return d;
}

bool readFile(const std::wstring &path, std::string &out) {
  FILE *f = nullptr;
  if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
  char buf[65536];
  out.clear();
  for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) out.append(buf, n);
  bool ok = !ferror(f);
  fclose(f);
  return ok;
}

bool writeFile(const std::string &name, const std::string &data) {  // in the data folder, all or nothing
  std::wstring path = win::widen(win::dataDir() + "\\" + name), tmp = path + L".tmp";
  FILE *f = nullptr;
  if (_wfopen_s(&f, tmp.c_str(), L"wb") || !f) return false;
  bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
  ok = !fclose(f) && ok;
  return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

bool parseJson(const std::wstring &path, JsonDocument &d) {
  std::string s;
  if (!readFile(path, s)) return false;
  size_t skip = s.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
  return !deserializeJson(d, s.data() + skip, s.size() - skip, DeserializationOption::NestingLimit(40));
}

std::string text(JsonVariantConst v) {  // as Python's str(): what the bridge's table reader expects
  if (v.isNull()) return "None";
  if (v.is<bool>()) return v.as<bool>() ? "True" : "False";
  if (v.is<const char *>()) return v.as<const char *>();
  std::string s;
  serializeJson(v, s);
  return s;
}

std::string clean(std::string s) {
  for (auto &c : s) {
    if (c == '\t' || c == '\n') c = ' ';
    if (c == '|') c = '/';
    if (c == '~') c = '-';
  }
  return s;
}

bool endsWith(const std::string &s, const char *suffix) {
  size_t n = strlen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

struct Param {
  JsonObjectConst o;  // null: a param the Stomp has and HX Edit's files don't describe
  std::string name;
};
struct Model {
  JsonObjectConst o;
  std::string file;
};

std::string sym(JsonObjectConst o) { return o["symbolicID"] | ""; }

// The params in value order for one variant (make_catalog.py, variant_params).
void variantParams(JsonObjectConst m, bool stereo, JsonArrayConst symParams, int wantNp, std::vector<Param> &plainOut, std::vector<Param> &atOut) {
  std::vector<JsonObjectConst> plain;
  std::map<std::string, JsonObjectConst> byId;
  for (JsonObjectConst p : m["params"].as<JsonArrayConst>()) {
    std::string id = sym(p);
    if (id.compare(0, 1, "@")) {
      plain.push_back(p);
      byId[id] = p;
    } else if (id != "@enabled" && id != "@bypassvolume" && id != "@stereo" && (stereo || !(p["stereo-only"] | false))) {
      atOut.push_back({p, p["name"] | ""});
    }
  }
  for (JsonVariantConst s : symParams) {
    auto it = byId.find(s.as<const char *>());
    if (it != byId.end()) plainOut.push_back({it->second, it->second["name"] | ""});
  }
  if (wantNp < 0 || wantNp == (int)plainOut.size()) return;
  struct Ext {
    std::string id;
    Param p;
  };
  std::vector<Ext> ext;
  std::set<std::string> listed;
  for (JsonVariantConst s : symParams) {
    std::string id = s.as<const char *>();
    listed.insert(id);
    auto it = byId.find(id);
    ext.push_back({id, it != byId.end() ? Param{it->second, it->second["name"] | ""} : Param{JsonObjectConst(), id}});
  }
  for (size_t i = 0; i < plain.size(); i++) {
    if (listed.count(sym(plain[i])) || (!stereo && (plain[i]["stereo-only"] | false))) continue;
    size_t pos = ext.size();
    if (i)
      for (size_t j = 0; j < ext.size(); j++)
        if (ext[j].id == sym(plain[i - 1])) {
          pos = j + 1;
          break;
        }
    ext.insert(ext.begin() + pos, {sym(plain[i]), {plain[i], plain[i]["name"] | ""}});
  }
  if ((int)ext.size() == wantNp) {
    plainOut.clear();
    for (auto &e : ext) plainOut.push_back(e.p);
    return;
  }
  if ((int)plainOut.size() > wantNp) plainOut.resize(wantNp);
  while ((int)plainOut.size() < wantNp) plainOut.push_back({JsonObjectConst(), "#" + std::to_string(plainOut.size() + 1)});
}

// How the bridge adds a block of this category (make_catalog.py, kind_of).
int kindOf(const std::string &c, const std::string &n) {
  if (c == "amp") return 2;
  if (c == "cab") return 15;
  if (c == "cabmicirs") return 31;
  if (c == "cabmicirswithpan") return 32;
  if (c == "sendreturn") return n.compare(0, 7, "FX Loop") == 0 ? 9 : 25;
  if (c == "io" || c == "fixed") return 0;
  return 1;
}

void unitOf(JsonObjectConst spec, std::string &unit, std::string &choices) {
  auto str = [](JsonObjectConst o) -> std::string {
    std::string u = o["formatUnits"] | "";
    return u.empty() ? std::string(o["format"] | "") : u;
  };
  JsonVariantConst fmt = spec["format"];
  std::string f = str(spec);
  if (fmt.is<JsonArrayConst>()) {
    JsonArrayConst a = fmt.as<JsonArrayConst>();
    if (a.size() && a[0].is<const char *>()) {
      for (JsonVariantConst c : a) choices += (choices.empty() ? "" : "|") + clean(text(c));
      return;
    }
    f = "";
    for (JsonObjectConst r : a) {
      std::string u = str(r);
      if (u.find('%') == std::string::npos) continue;
      f = u;
      break;
    }
  }
  static const std::regex number("%[-+ #0]*\\d*(\\.\\d+)?[a-zA-Z]");
  f = std::regex_replace(f, number, "");
  for (size_t p; (p = f.find("%%")) != std::string::npos;) f.erase(p, 1);
  size_t a = f.find_first_not_of(" \t"), b = f.find_last_not_of(" \t");
  unit = a == std::string::npos ? "" : clean(f.substr(a, b - a + 1));
}

// The Stomp XL's global setting names, from tables inside HX Edit.exe (make_catalog.py, load_globals).
struct Global {
  uint32_t id, type, flags;
  std::string name;
};

std::vector<Global> loadGlobals(const std::string &d) {
  auto u32 = [&](size_t o) -> uint32_t {
    uint32_t v = 0;
    if (o + 4 <= d.size()) memcpy(&v, d.data() + o, 4);
    return v;
  };
  auto u16 = [&](size_t o) { return u32(o) & 0xFFFF; };
  struct Sec {
    uint32_t va, raw, size;
  };
  std::vector<Sec> secs;
  size_t pe = u32(0x3C);
  uint32_t nsec = u16(pe + 6), opt = u16(pe + 20), base = u32(pe + 24 + 28);
  for (uint32_t i = 0; i < nsec && i < 96; i++) {
    size_t o = pe + 24 + opt + 40 * i;
    secs.push_back({u32(o + 12), u32(o + 20), u32(o + 16)});
  }
  auto at = [&](uint32_t va) -> size_t {  // file offset of a virtual address, or 0
    for (auto &s : secs)
      if (va >= base + s.va && va - base - s.va < s.size) return (size_t)s.raw + (va - base - s.va);
    return 0;
  };
  auto name = [&](uint32_t va) -> std::string {
    size_t f = at(va), n = 0;
    if (!f) return "";
    while (f + n < d.size() && n < 42 && (isalnum((unsigned char)d[f + n]) || d[f + n] == '_')) n++;
    if (n < 2 || n > 41 || f + n >= d.size() || d[f + n] || !isalpha((unsigned char)d[f])) return "";
    return d.substr(f, n);
  };
  auto table = [&](uint32_t va) {
    std::vector<Global> out;
    size_t f = at(va);
    while (f && f + 24 <= d.size() && out.size() < 300) {
      if (u32(f + 4) == 0xFFFF) return out;
      std::string n = name(u32(f));
      if (n.empty()) break;
      out.push_back({u32(f + 4), u32(f + 8), u32(f + 20), n});
      f += 24;
    }
    return std::vector<Global>();
  };
  // "cmp edi, device; mov edi, table" (System) and "cmp edi, device; jnz; mov edi, table" (DSP)
  std::string cmp("\x81\xff", 2);
  cmp.append((const char *)&STOMP_XL, 4);
  std::vector<Global> all;
  for (bool dsp : {false, true}) {
    std::vector<Global> found;
    for (size_t p = 0; found.empty() && (p = d.find(cmp, p)) != std::string::npos; p++) {
      size_t q = p + cmp.size();
      if (dsp) {
        if (q + 7 > d.size() || d[q] != '\x75') continue;
        q += 2;
      }
      if (q + 5 <= d.size() && d[q] == '\xbf') found = table(u32(q + 1));
    }
    if (found.empty()) {
      logf("names: no %s settings table in this version of HX Edit", dsp ? "DSP" : "System");
      return {};
    }
    all.insert(all.end(), found.begin(), found.end());
  }
  return all;
}

// The page is served the catalog as gzip (the XIAO stores it compressed). On a PC size doesn't matter,
// so this is a gzip file of stored blocks and needs no compression library.
std::string gzipStored(const std::string &s) {
  uint32_t crc = 0xFFFFFFFF;
  for (unsigned char c : s) {
    crc ^= c;
    for (int k = 0; k < 8; k++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
  }
  crc = ~crc;
  std::string o("\x1f\x8b\x08\0\0\0\0\0\0\xff", 10);
  size_t p = 0;
  do {
    uint16_t n = (uint16_t)std::min<size_t>(65535, s.size() - p), inv = ~n;
    o += (char)(p + n == s.size());
    o.append((const char *)&n, 2).append((const char *)&inv, 2).append(s, p, n);
    p += n;
  } while (p < s.size());
  uint32_t len = (uint32_t)s.size();
  o.append((const char *)&crc, 4).append((const char *)&len, 4);
  return o;
}

bool build(const std::wstring &dir, std::string &catalog, std::string &tsv, int &count) {
  std::wstring res = dir + L"\\res\\";
  std::vector<std::wstring> files;
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((res + L"*.models").c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE) return false;
  do files.push_back(fd.cFileName);
  while (FindNextFileW(h, &fd));
  FindClose(h);
  std::sort(files.begin(), files.end(), [](const std::wstring &a, const std::wstring &b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });

  std::vector<JsonDocument> docs(files.size());
  std::map<std::string, Model> models;
  for (size_t i = 0; i < files.size(); i++) {
    if (!parseJson(res + files[i], docs[i])) {
      logf("names: skipped %s", win::narrow(files[i]).c_str());
      continue;
    }
    std::string stem = win::narrow(files[i].substr(0, files[i].rfind(L'.')));
    for (JsonObjectConst m : docs[i].as<JsonArrayConst>()) models.insert({sym(m), {m, stem}});
  }
  JsonDocument symbols, controls;
  if (!parseJson(res + L"Helix.sym", symbols) || !parseJson(res + L"HelixControls.json", controls)) return false;

  JsonDocument out;
  out["v"] = 2;
  JsonObject cat = out["m"].to<JsonObject>();
  std::set<std::string> used;
  tsv = "#hx-models 1\n";
  int mid = -1;
  for (JsonObjectConst e : symbols.as<JsonArrayConst>()) {
    mid++;
    std::string s = e["symbol"] | "", baseId;
    bool stereo = false;
    if (models.count(s)) {
      baseId = s;
      stereo = !(models[s].o["mono"] | true);
    } else if (endsWith(s, "Stereo") && models.count(s.substr(0, s.size() - 6))) {
      baseId = s.substr(0, s.size() - 6);
      stereo = true;
    } else if (endsWith(s, "Mono") && models.count(s.substr(0, s.size() - 4))) {
      baseId = s.substr(0, s.size() - 4);
    } else {
      continue;
    }
    const Model &m = models[baseId];
    int want = -1;
    for (auto &x : NP_FROM_STOMP)
      if (s == x.symbol) want = x.np;
    std::vector<Param> params, at;
    variantParams(m.o, stereo, e["parameters"].as<JsonArrayConst>(), want, params, at);
    int np = (int)params.size();
    params.insert(params.end(), at.begin(), at.end());

    std::string name = stereo ? std::string(m.o["name_stereo"] | "") : "";
    if (name.empty()) name = m.o["name"] | "";
    bool pair = stereo && endsWith(s, "Stereo");
    JsonObject o = cat[std::to_string(mid)].to<JsonObject>();
    o["n"] = name;
    o["c"] = m.file;
    o["np"] = np;
    if (pair) o["s"] = 1;
    JsonArray rows = o["p"].to<JsonArray>();
    std::string cells;
    for (auto &p : params) {
      auto pick = [&](const char *key) -> JsonVariantConst {
        JsonVariantConst st = p.o[std::string(key) + "_stereo"];
        return stereo && !st.isNull() ? st : p.o[key];
      };
      std::string dt = p.o.isNull() ? "" : std::string(pick("displayType") | "");
      if (!dt.empty()) used.insert(dt);
      JsonArray r = rows.add<JsonArray>();
      r.add(p.name);
      r.add(p.o["valueType"]);
      r.add(p.o["min"]);
      r.add(pick("max"));
      r.add(dt);
      r.add(pick("default"));
      if (!cells.empty()) cells += '|';
      cells += clean(p.name) + "~" + clean(text(p.o["valueType"])) + "~" + clean(text(p.o["min"])) + "~" + clean(text(pick("max"))) + "~" + clean(dt);
    }
    tsv += "M\t" + std::to_string(mid) + "\t" + std::to_string(kindOf(m.file, name)) + "\t" + m.file + "\t" + clean(name + (pair ? " (stereo)" : "")) + "\t" +
           std::to_string(np) + "\t" + cells + "\n";
  }
  count = (int)cat.size();

  JsonObject specs = out["d"].to<JsonObject>();
  for (auto &dt : used) {
    JsonObjectConst spec = controls[dt];
    for (int depth = 0; depth < 8 && spec["alias"].is<const char *>(); depth++) spec = controls[spec["alias"].as<const char *>()];
    if (!spec.isNull() && spec.size()) specs[dt] = spec;
    std::string unit, choices;
    unitOf(spec, unit, choices);
    JsonVariantConst scale = spec["dspToDisplayScale"], offset = spec["dspToDisplayIntegerOffset"];
    tsv += "D\t" + dt + "\t" + (scale.isNull() ? "1" : text(scale)) + "\t" + (offset.isNull() ? "0" : text(offset)) + "\t" + unit + "\t" + choices + "\n";
    JsonDocument keep;
    for (const char *k : SPEC_KEYS)
      if (!spec[k].isNull()) keep[k] = spec[k];
    if (keep.size()) tsv += "J\t" + dt + "\t" + text(keep.as<JsonVariantConst>()) + "\n";
  }

  std::string exe;
  std::set<std::string> seen;
  if (readFile(dir + L"\\HX Edit.exe", exe))
    for (auto &g : loadGlobals(exe)) {
      if (seen.count(g.name)) g.name += "_" + std::to_string(g.id);
      seen.insert(g.name);
      tsv += "G\t" + std::to_string(g.id) + "\t" + g.name + "\t" + std::to_string(g.type) + "\t" + std::to_string(g.flags) + "\n";
    }
  serializeJson(out, catalog);
  return count > 0 && !out.overflowed();
}

std::string installStamp(const std::wstring &dir) {  // changes when HX Edit is updated
  std::string s = IMPORT_VERSION;
  for (const wchar_t *f : {L"\\HX Edit.exe", L"\\res\\Helix.sym"}) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW((dir + f).c_str(), GetFileExInfoStandard, &a)) return "";
    s += ":" + std::to_string(a.nFileSizeLow) + "." + std::to_string(a.ftLastWriteTime.dwHighDateTime) + "." + std::to_string(a.ftLastWriteTime.dwLowDateTime);
  }
  return s;
}

bool haveFiles() {
  for (const char *f : {"\\models.tsv", "\\catalog.json.gz"})
    if (GetFileAttributesW(win::widen(win::dataDir() + f).c_str()) == INVALID_FILE_ATTRIBUTES) return false;
  return true;
}

}  // namespace

bool hxEditInstalled() { return !installStamp(hxEditDir()).empty(); }

bool importNames() {
  std::wstring dir = hxEditDir();
  std::string stamp = installStamp(dir);
  if (stamp.empty()) return false;  // no HX Edit: keep what is there
  Preferences p;
  p.begin("win", false);
  if (haveFiles() && stamp == p.getString("names", "").c_str()) return false;
  uint32_t t = millis();
  std::string catalog, tsv;
  int count = 0;
  try {
    if (!build(dir, catalog, tsv, count)) {
      logf("names: could not read HX Edit's model files");
      return false;
    }
  } catch (const std::exception &e) {
    logf("names: could not read HX Edit's model files: %s", e.what());
    return false;
  }
  if (!writeFile("catalog.json.gz", gzipStored(catalog)) || !writeFile("models.tsv", tsv)) {
    logf("names: could not write to the data folder");
    return false;
  }
  p.putString("names", stamp.c_str());
  logf("names: %d models read from HX Edit in %u ms", count, (unsigned)(millis() - t));
  return true;
}

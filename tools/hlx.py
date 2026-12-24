"""Convert between the Stomp's preset blob and HX Edit's .hlx preset file, and move presets
through the bridge.

    hlx.py export --pos 13 [out.hlx]            stored preset 14 -> .hlx (from the bridge)
    hlx.py export file.blob [out.hlx]           a blob from tools/backup_presets.py -> .hlx
    hlx.py preview file.hlx [--pos 13]          load preset pos (default CLAUDE TEST) and replace its
                                                edit buffer with the .hlx: nothing is saved
    hlx.py import file.hlx --pos N --expect NAME [--name NEW]
                                                write it into stored position N (undoable)
    hlx.py convert file.hlx out.blob            offline
    hlx.py test <backup folder> <hxb presets json>          export vs HX Edit's .hlx
    hlx.py test-import <backup folder> <hxb presets json>   import vs the Stomp's blob
    hlx.py test-roundtrip <backup folder>                   blob -> .hlx -> blob
    (--host hx-bridge.local by default; positions count from 0, like the bridge's API)

Known losses, all checked against 128 stored presets and HX Edit's backup of them: an .hlx keeps
floats at 6 significant digits; it doesn't keep the order of the 2nd+ assignments on one footswitch,
the firmware version that made the preset, or a snapshot counter (blob 10.7). Command
Center types other than looper (16) and program change (19) keep their values unnamed.

The model and parameter names come from HX Edit's own files (Helix.sym, *.models), read from the
local install as tools/make_catalog.py does; nothing of Line 6's is stored here. `test` pairs a
backup of all 128 blobs (tools/backup_presets.py) with the presets of an HX Edit backup (.hxb part
with "presets") taken at the same time, and checks both directions.
"""
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import blob  # noqa: E402
import make_catalog as mc  # noqa: E402


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def short(x: float) -> float:
    """A float32 the way HX Edit writes it: 6 significant digits (C++'s default stream precision), so
    0.099999994 comes out as 0.1. The .hlx is therefore slightly lossy against the Stomp's own value."""
    return float(f"{f32(x):.6g}")


class Catalog:
    def __init__(self):
        models = mc.load_models()
        nps = mc.sweep_np()
        self.by_id = {}
        self.by_sym = {}
        for mid, e in enumerate(mc.load_sym()):
            base, var = mc.variant_of(e["symbol"], models)
            if not base:
                continue
            plain, at = mc.variant_params(models[base], var, e["parameters"], nps.get(mid))
            m = dict(id=mid, sym=e["symbol"], base=base, var=var, cat=models[base]["_file"],
                     plain=[p["symbolicID"] for p in plain], at=[p["symbolicID"] for p in at],
                     types=[p.get("valueType") for p in plain + at],
                     defaults={p["symbolicID"]: p.get("default") for p in plain + at if not p.get("placeholder")},
                     # a mono variant's .hlx block still lists the stereo-only params, at their defaults
                     extra={p["symbolicID"]: p.get("default") for p in models[base].get("params", [])
                            if var == "mono" and p.get("stereo-only")})
            self.by_id[mid] = m
            self.vars = getattr(self, "vars", {})
            self.vars.setdefault(base, set()).add(var)
            self.by_sym.setdefault((base, var), m)
            self.by_sym.setdefault((e["symbol"], var), m)


def _s(b):
    return b.decode("utf-8", "replace").rstrip("\0") if isinstance(b, bytes) else b


def _val(v):
    return short(v) if isinstance(v, float) else v


# ---------------------------------------------------------------- blob -> hlx

# Slot data key 9 (the block's kind) -> the .hlx @type. 18/33 are amp+cab, 16/32 cab+cab, 19 IR,
# 8/9 delay and reverb (they have @trails), 24/25 seen on looper and preamp-like blocks.
TYPE9 = {1: 0, 8: 7, 9: 7, 15: 2, 16: 4, 17: 1, 18: 3, 19: 5, 24: 0, 25: 0, 31: 2, 32: 4, 33: 3}
AMPS = {17, 18, 33}


def params_to_hlx(m, vals, out, np=None):
    """Values by position -> names. np is the blob's own count of plain values (11.3): Helix.sym can
    list more plain params than the firmware stores; HX Edit then writes its other params at their
    defaults."""
    if not m:
        return
    np = len(m["plain"]) if np is None else np
    for n, v in zip(m["plain"][:np] + m["at"], vals):
        out[n] = _val(v)
    for n in m["plain"][np:]:
        if n in m["defaults"]:
            out.setdefault(n, _val(m["defaults"][n]))
    for n, v in m["extra"].items():
        out.setdefault(n, _val(v) if v is not None else v)


def stereo_flag(cat, m, out):
    if m and len(cat.vars.get(m["base"], ())) > 1:  # only models that come in mono and stereo
        out["@stereo"] = m["var"] == "stereo"


def model_to_hlx(cat, mid, enabled, vals, extra):
    m = cat.by_id.get(mid)
    out = {"@enabled": enabled, "@model": m["base"] if m else f"#{mid}", "@no_snapshot_bypass": False}
    out.update(extra)
    params_to_hlx(m, vals[4], out, vals[3])
    return out, m


INPUT_DEF = [False, -48.0, 0.5]
SPLIT_Y, JOIN = 257, 151  # HD2_AppDSPFlowSplitY and HD2_AppDSPFlowJoin, the defaults
# model id -> plain values the firmware stores, where Helix.sym lists more (seen in stored presets)
NP_FIX = {766: 13, 786: 12}  # HD2_ReverbNonLinearMono, VIC_FeedbackSimMono  # noiseGate, threshold, decay


def io_to_hlx(d, model, keyname):
    vals = d[7][4]
    if model.endswith("Input"):
        names, defs = ["noiseGate", "threshold", "decay"], INPUT_DEF
    elif model.endswith("Main"):
        names, defs = ["pan", "gain"], [0.5, 0.0]
    else:
        names, defs = ["Type", "pan", "gain"], [True, 0.5, 0.0]
    out = {keyname: d[5 if keyname == "@input" else 6], "@model": model}
    for n, dv, v in zip(names, defs, list(vals) + defs[len(vals):]):
        out[n] = _val(v)
    return out


def block_to_hlx(cat, sd, path, pos, cabs):
    mid = sd[24][25]
    m = cat.by_id.get(mid)
    out = {"@enabled": sd[10], "@model": m["base"] if m else f"#{mid}", "@no_snapshot_bypass": False,
           "@path": path, "@position": pos, "@type": TYPE9.get(sd[9], 0)}
    params_to_hlx(m, sd[11][4], out, sd[11][3])
    if sd[9] in AMPS:
        out["@bypassvolume"] = 1.0  # not in the blob; HX Edit writes 1.0 for every amp
    stereo_flag(cat, m, out)
    if 27 in sd:
        out["@uuid"] = _s(sd[27])  # IR block: the md5 of the IR it uses
    if sd[24][23]:  # a second model: the cab of an amp+cab or cab+cab block
        c = cat.by_id.get(sd[24][26])
        cab = {"@enabled": True, "@model": c["base"] if c else f"#{sd[24][26]}"}
        params_to_hlx(c, sd[12][4], cab, sd[12][3])
        name = f"cab{len(cabs)}"
        cabs[name] = cab
        out["@cab"] = name
    return out


def to_hlx(cat, raw: dict, preset_name=None, device_version=58720256) -> dict:
    """device_version: HX Edit writes the Stomp's current firmware here (58720256 on 3.71), not the
    version that made the preset (blob 7.35)."""
    dev = raw[7]
    chain = raw[0][22]
    dsp0 = {}
    blocks = []
    cabs = {}
    for j, s in enumerate(chain):
        t, sd = s[19], s[20]
        path, pos = (0, j - 1) if j < 10 else (1, j - 11)
        if t == 6:
            blocks.append(block_to_hlx(cat, sd, path, pos, cabs))
        elif t == 7:  # looper
            b, m = model_to_hlx(cat, sd[8], sd[10], sd[7], {"@path": path, "@position": pos, "@type": 6})
            stereo_flag(cat, m, b)
            blocks.append(b)
        elif t == 0:
            dsp0["inputA"] = io_to_hlx(sd, "HelixStomp_AppDSPFlowInput", "@input")
        elif t == 1:
            dsp0["outputA"] = io_to_hlx(sd, "HelixStomp_AppDSPFlowOutputMain", "@output")
        elif t == 2:
            dsp0["inputB"] = io_to_hlx(sd[14], "HelixStomp_AppDSPFlowInput", "@input")
            sp = sd[15]
            dsp0["split"], _ = model_to_hlx(cat, sp[8], sp[10], sp[7], {"@position": sp[13] - 1 if sd[18] else 0})
        elif t == 3:
            dsp0["outputB"] = io_to_hlx(sd[16], "HelixStomp_AppDSPFlowOutputSend", "@output")
            jn = sd[17]
            dsp0["join"], _ = model_to_hlx(cat, jn[8], jn[10], jn[7], {"@position": jn[13] - 1 if sd[18] else 8})
    for n, b in enumerate(blocks):
        dsp0[f"block{n}"] = b
    dsp0.update(cabs)
    # slot index -> (hlx name, param names by value index) for the sections that point at slots
    slots = {}
    cabslots = {}
    for j, s in enumerate(chain):
        t, sd = s[19], s[20]
        if t in (6, 7):
            path, pos = (0, j - 1) if j < 10 else (1, j - 11)
            name = next(k for k, b in dsp0.items() if k.startswith("block") and b["@path"] == path and b["@position"] == pos)
            m = cat.by_id.get(sd[24][25] if t == 6 else sd[8])
            np = (sd[11] if t == 6 else sd[7])[3]
            slots[j] = (name, m["plain"][:np] + m["at"] if m else [])
            if t == 6 and sd[24][23]:
                c = cat.by_id.get(sd[24][26])
                cabslots[j] = (dsp0[name]["@cab"], c["plain"][:sd[12][3]] + c["at"] if c else [])
        elif t in (2, 3):
            m = cat.by_id.get(sd[15 if t == 2 else 17][8])
            slots[j] = ("split" if t == 2 else "join", m["plain"] + m["at"] if m else [])
        elif t == 0:
            slots[j] = ("inputA", ["noiseGate", "threshold", "decay"])
        elif t == 1:
            slots[j] = ("outputA", ["pan", "gain"])
    blockslots = [j for j, s in enumerate(chain) if s[19] in (6, 7)]
    slots = Slots(slots, cabslots)
    tone = {"dsp0": dsp0, "dsp1": {}}
    ctl = controllers_to_hlx(raw, slots)
    if ctl:
        tone["controller"] = ctl
    fs = footswitch_to_hlx(raw, slots)
    if fs:
        tone["footswitch"] = fs
    tone["global"] = global_to_hlx(raw, slots)
    for k, sn in enumerate(raw[10][10]):
        tone[f"snapshot{k}"] = snapshot_to_hlx(raw, sn, slots, blockslots)
    tone["variax"] = variax_to_hlx(raw[5])
    if raw.get(12):
        tone["irUuidTable"] = {f"{n:03}": _s(u) for n, u in enumerate(raw[12])}
    tone.update(commands_to_hlx(raw))
    return {"device": 2162699, "device_version": device_version,
            "meta": {"build_sha": _s(dev[37]), "name": preset_name}, "tone": tone}


class Slots(dict):
    def __init__(self, main, cabs):
        super().__init__(main)
        self.cabs = cabs


def param_name(slots, slot, ref):
    """ref = {28: 0 the block's own model / 1 its cab, 29: value index}."""
    name, names = (slots.cabs if ref[28] == 1 else slots).get(slot, (f"#slot{slot}", []))
    idx = ref[29]
    return name, names[idx] if idx < len(names) else f"#{idx}"


def fs_entries(raw):
    """(footswitch number, entry) for every footswitch assignment (blob key 3)."""
    return [(k, dict(e, first=n == 0)) for k, lst in enumerate((raw.get(3) or {}).get(8) or [])
            for n, e in enumerate(lst or [])]


def fs_fields(e):
    i = e[11]
    out = {}
    if e[13]:
        out["@fs_customlabel"] = _s(e[14])
    out.update({"@fs_enabled": i[7], "@fs_label": _s(i[5]), "@fs_ledcolor": i[6], "@fs_momentary": e[12]})
    if e["first"]:  # the first assignment on its switch
        out["@fs_primary"] = True
    return out


def footswitch_to_hlx(raw, slots):
    out = {}
    for k, e in fs_entries(raw):
        i = e[11]
        if i[0] == 1:  # block bypass
            name = slots.get(i[8], (f"#slot{i[8]}",))[0]
            f = {"@fs_index": k + 1}
            f.update(fs_fields(e))
            out.setdefault("dsp0", {})[name] = dict(sorted(f.items()))
    return out


def assignments(raw):
    """(assignment index, controller number, data) for every controller assignment (blob key 4)."""
    out = []
    for c, lst in enumerate(raw.get(4) or []):
        for a in lst or []:
            out.append((a[0], c, a[1]))
    return out


def controllers_to_hlx(raw, slots):
    out = {}
    for idx, c, a in assignments(raw):
        name, pn = param_name(slots, a[5], a[6])
        d = {"@controller": c, "@max": _val(a[3]), "@min": _val(a[2]), "@snapshot_disable": a[13]}
        for k, e in fs_entries(raw):  # a footswitch on a parameter: controller = footswitch + 3
            i = e[11]
            if i[0] == 2 and k + 3 == c and i[8] == a[5] and i[9][28] == a[6][28] and i[9][29] == a[6][29]:
                d.update(fs_fields(e))
        out.setdefault("dsp0", {}).setdefault(name, {})[pn] = dict(sorted(d.items()))
    return out


def snapshot_to_hlx(raw, sn, slots, blockslots):
    out = {"@custom_name": sn[14], "@ledcolor": sn[12], "@name": _s(sn[4]), "@pedalstate": 0,
           "@tempo": _val(sn[5]), "@valid": sn[0]}
    blocks = {slots[j][0]: sn[3][j][1] for j in blockslots}
    if raw[0][21]:  # split path: the split's on/off is per snapshot too
        blocks["split"] = sn[3][10][1]
    if blocks:
        out["blocks"] = {"dsp0": blocks}
    ctl = {}
    for idx, c, a in assignments(raw):
        v = sn[2][idx]
        name, pn = param_name(slots, a[5], a[6])
        ctl.setdefault("dsp0", {}).setdefault(name, {})[pn] = {"@fs_enabled": v[0], "@value": _val(v[2])}
    if ctl:
        out["controllers"] = ctl
    cmds = snapshot_commands(raw, sn)
    if cmds:
        out["commands"] = cmds
    return out


# Command Center (blob key 2): 2.0[n] = command type of slot n, 2.1[n] = its 7 values; each snapshot
# keeps its own values in snapshot key 1 as [slot, fs_enabled, values]. Slots 0-5 are Inst1-6,
# 6-13 FS1-8. Only the types seen in Adam's presets are named; others keep their values as "@v0".."@v6".
CMD_SLOTS = [f"Inst{n}" for n in range(1, 7)] + [f"FS{n}" for n in range(1, 9)] + ["EXP1", "EXP2"]
CMD_PARAMS = {16: [(0, "@behavior"), (2, "@press"), (3, "@relhold")],  # looper
              19: [(1, "@bank0"), (2, "@bank32"), (3, "@channel"), (4, "@program"), (5, "@waittime")]}  # program change


def cmd_values(t, v):
    return {n: v[k] for k, n in CMD_PARAMS.get(t, [(k, f"@v{k}") for k in range(7)])}


def commands_to_hlx(raw):
    out = {}
    c2 = raw.get(2) or {}
    fs = {k: e for k, e in fs_entries(raw) if e[11][0] == 3}
    for n, t in enumerate(c2.get(0) or []):
        if not t:
            continue
        d = {"@command": t}
        d.update(cmd_values(t, c2[1][n]))
        k = n - 6  # FS slots: the footswitch's own entry in blob key 3 carries label and colour
        if k in fs:
            d.update(fs_fields(fs[k]))
        out["command" + CMD_SLOTS[n]] = dict(sorted(d.items()))
    return out


def snapshot_commands(raw, sn):
    out = {}
    types = (raw.get(2) or {}).get(0) or []
    for slot, en, v in sn.get(1) or []:
        if slot < len(types) and types[slot]:
            d = {"@fs_enabled": en}
            d.update(cmd_values(types[slot], v))
            out["command" + CMD_SLOTS[slot]] = dict(sorted(d.items()))
    return out


def global_to_hlx(raw, slots):
    g5, cur = raw[5], raw[6][98]
    out = {"@DtSelect": g5.get(380, 2), "@PowercabMode": g5.get(252, 0), "@PowercabSelect": g5.get(381, 2),
           "@PowercabVoicing": g5.get(253, 0), "@current_snapshot": raw[10][6], "@cursor_dsp": 0}
    out["@cursor_group"] = slots[cur][0] if cur in slots else ""
    if cur not in (0, 9, 10, 19):
        out["@cursor_path"], out["@cursor_position"] = (0, cur - 1) if cur < 10 else (1, cur - 11)
    out.update({"@guitarinputZ": g5[30], "@guitarpad": g5[134], "@model": "@global_params",
                "@pedalstate": (raw.get(3) or {}).get(7, 2),
                "@tempo": _val(g5[16]), "@topology0": "SABJ" if raw[0][21] else "A", "@topology1": 0})
    return out


VARIAX = [(45, "@variax_model"), (46, "@variax_toneknob"), (47, "@variax_volumeknob"), (49, "@variax_customtuning"),
          (56, "@variax_magmode")] + [(50 + k, f"@variax_str{k + 1}tuning") for k in range(6)] + \
         [(111 + k, f"@variax_str{k + 1}level") for k in range(6)]


def variax_to_hlx(g5):
    out = {n: _val(g5[k]) for k, n in VARIAX if k in g5}
    out["@variax_lockctrls"] = g5.get(48, 0)
    return out


# ---------------------------------------------------------------- hlx -> blob

class HlxError(ValueError):
    pass


def _b(x):
    return (x or "").encode() + b"\0"


def _num(v):
    """An .hlx value as the blob stores it: floats become float32 (encode() writes them as such)."""
    return float(v) if isinstance(v, float) else v


# key 9 (block kind) from the model's category, for a block without / with a second model (cab)
KIND = {"amp": 17, "preamp": 17, "cab": 15, "cabmicirs": 31, "cabmicirswithpan": 31, "ir": 19}
KIND_DUAL = {("amp", 15): 18, ("amp", 31): 33, ("preamp", 15): 18, ("preamp", 31): 33,
             ("cab", 15): 16, ("cabmicirs", 31): 32, ("cabmicirswithpan", 31): 32}


def find_model(cat, hb):
    sym = hb["@model"]
    var = "stereo" if hb.get("@stereo") else "mono"
    m = cat.by_sym.get((sym, var)) or cat.by_sym.get((sym, "mono")) or cat.by_sym.get((sym, "stereo"))
    if not m:
        for mm in cat.by_id.values():
            if mm["base"] == sym:
                return mm
        raise HlxError(f"unknown model {sym}")
    return m


def values_from_hlx(m, hb, np=None):
    np = len(m["plain"]) if np is None else np
    names = m["plain"][:np] + m["at"]
    vals = []
    for n in names:
        if n in hb:
            vals.append(_num(hb[n]))
        elif n in m["defaults"] and m["defaults"][n] is not None:
            vals.append(_num(m["defaults"][n]))
        else:
            raise HlxError(f"{m['base']}: no value for {n}")
    return {2: len(vals), 3: np, 4: vals}


def kind_of(m, cab):
    c = m["cat"]
    if cab:
        k = KIND_DUAL.get((c, KIND.get(cab["cat"], 15)))
        if k:
            return k
    if c in KIND:
        return KIND[c]
    if m["sym"].startswith("VIC_DelayStutterEdit"):
        return 1  # a delay without trails
    if c in ("delay", "reverb"):
        return 8
    if c == "sendreturn":
        return 9 if "FXLoop" in m["sym"] else 25
    return 1


def to_blob_raw(cat, h: dict, np_fix=None) -> dict:
    """The preset map for blob.encode() from an .hlx (dict). np_fix: {model id: plain count} for
    models whose firmware stores fewer plain values than Helix.sym lists."""
    np_fix = np_fix or NP_FIX
    tone = h["tone"]
    dsp = tone.get("dsp0") or {}
    if any(v for v in (tone.get("dsp1") or {}).values()):
        raise HlxError("this preset uses a second DSP (made for Helix): the Stomp has one")
    g = tone.get("global") or {}
    sabj = g.get("@topology0", "A") != "A"
    chain = [{19: 8, 20: None} for _ in range(20)]
    names = {}  # hlx name -> slot
    blocks = {k: v for k, v in dsp.items() if k.startswith("block")}
    for k, b in blocks.items():
        path, pos = b.get("@path", 0), b.get("@position", 0)
        if not 0 <= pos <= 7 or path not in (0, 1):
            raise HlxError(f"{k}: position {path}/{pos} doesn't fit the Stomp (8 per path)")
        j = (1 if path == 0 else 11) + pos
        if chain[j][19] != 8:
            raise HlxError(f"{k}: two blocks at path {path} position {pos}")
        names[k] = j
        m = find_model(cat, b)
        if b.get("@type") == 6 or m["base"] == "HD2_Looper":
            chain[j] = {19: 7, 20: {8: m["id"], 9: 22, 10: b.get("@enabled", True),
                                    7: values_from_hlx(m, b, np_fix.get(m["id"]))}}
            continue
        cab = None
        if b.get("@cab"):
            cab = find_model(cat, dsp[b["@cab"]])
        sd = {24: {23: cab is not None, 25: m["id"], 26: cab["id"] if cab else -1},
              9: 19 if b.get("@type") == 5 else kind_of(m, cab), 10: b.get("@enabled", True),
              11: values_from_hlx(m, b, np_fix.get(m["id"]))}
        if b.get("@uuid") is not None or b.get("@type") == 5:
            sd[27] = _b(b.get("@uuid", ""))
        else:
            sd[12] = values_from_hlx(cab, dsp[b["@cab"]], np_fix.get(cab["id"])) if cab else {2: 0, 3: 0, 4: []}
        chain[j] = {19: 6, 20: sd}

    def io(d, model, key):
        d = d or {}
        if model == "in":
            vals = [d.get("noiseGate", False), _num(d.get("threshold", -48.0)), _num(d.get("decay", 0.5))]
        elif model == "main":
            vals = [_num(d.get("pan", 0.5)), _num(d.get("gain", 0.0))]
        else:
            vals = [d.get("Type", True), _num(d.get("pan", 0.5)), _num(d.get("gain", 0.0))]
        n = d.get(key, 0 if model in ("in", "send") and key else 1)
        return {5 if key == "@input" else 6: n, 7: {2: len(vals), 3: len(vals), 4: vals} if n else {2: 0, 3: 0, 4: []}}

    def flow(d, defpos, mid_default):
        d = d or {"@model": None}
        m = find_model(cat, d) if d.get("@model") else cat.by_id[mid_default]
        # without a split path the .hlx shows 0/8 but the Stomp keeps 1/9
        return {8: m["id"], 13: d.get("@position", defpos) + 1 if sabj else defpos + 1, 10: d.get("@enabled", True),
                7: values_from_hlx(m, d)}

    ina = io(dsp.get("inputA"), "in", "@input")
    if not ina[7][2]:
        ina[7] = {2: 3, 3: 3, 4: [False, -48.0, 0.5]}
    chain[0] = {19: 0, 20: ina}
    chain[9] = {19: 1, 20: io(dsp.get("outputA"), "main", "@output")}
    chain[10] = {19: 2, 20: {14: io(dsp.get("inputB"), "in", "@input"), 15: flow(dsp.get("split"), 0, SPLIT_Y), 18: sabj}}
    chain[19] = {19: 3, 20: {16: io(dsp.get("outputB"), "send", "@output"), 17: flow(dsp.get("join"), 8, JOIN), 18: sabj}}
    names.update({"inputA": 0, "outputA": 9, "split": 10, "join": 19})

    def pindex(bname, pname):
        """(slot, {28: model, 29: value index}) for a parameter of a named block/cab/flow item."""
        for k, b in blocks.items():
            if b.get("@cab") == bname:
                c = find_model(cat, dsp[bname])
                nm = c["plain"][:np_fix.get(c["id"], len(c["plain"]))] + c["at"]
                return names[k], {28: 1, 29: nm.index(pname), 41: False}
        j = names[bname]
        sd = chain[j][20]
        if j == 0:
            nm = ["noiseGate", "threshold", "decay"]
        elif j == 9:
            nm = ["pan", "gain"]
        else:
            mid = sd[24][25] if chain[j][19] == 6 else (sd[8] if chain[j][19] == 7 else sd[15 if j == 10 else 17][8])
            m = cat.by_id[mid]
            nm = m["plain"][:np_fix.get(mid, len(m["plain"]))] + m["at"]
        if pname not in nm:
            raise HlxError(f"{bname}: no parameter {pname}")
        return j, {28: 0, 29: nm.index(pname), 41: False}

    # controllers (blob key 4) and their footswitches
    ctl = []
    for bname, params in ((tone.get("controller") or {}).get("dsp0") or {}).items():
        for pname, c in params.items():
            j, ref = pindex(bname, pname)
            ctl.append((c["@controller"], j, ref, c, bname, pname))
    ctl.sort(key=lambda x: x[0])
    c4 = [None] * 13
    fs_lists = [[] for _ in range(8)]
    for n, (cn, j, ref, c, bname, pname) in enumerate(ctl):
        if not 0 <= cn < 13:
            raise HlxError(f"{bname} {pname}: controller {cn} isn't one the Stomp has")
        a = {0: n, 1: {0: cn, 1: 4, 2: _num(c.get("@min", 0.0)), 3: _num(c.get("@max", 1.0)), 4: 0, 5: j, 6: ref, 7: ref[28],
                       13: c.get("@snapshot_disable", False)}}
        c4[cn] = (c4[cn] or []) + [a]
        if "@fs_label" in c and 3 <= cn < 11:
            fs_lists[cn - 3].append((not c.get("@fs_primary"), {0: 2, 5: _b(c["@fs_label"]), 6: c.get("@fs_ledcolor", 0),
                                    7: c.get("@fs_enabled", False), 8: j, 2: 0, 9: ref}, c))
    for bname, f in ((tone.get("footswitch") or {}).get("dsp0") or {}).items():
        k = f["@fs_index"] - 1
        if not 0 <= k < 8:
            raise HlxError(f"{bname}: footswitch {k + 1} isn't one the Stomp XL has")
        fs_lists[k].append((not f.get("@fs_primary"), {0: 1, 5: _b(f.get("@fs_label", "")), 6: f.get("@fs_ledcolor", 0),
                            7: f.get("@fs_enabled", False), 8: names[bname], 2: 0}, f))
    # command center
    c2 = {0: [0] * 16, 1: [[0] * 7 for _ in range(16)]}
    for key, cmd in tone.items():
        if key.startswith("command"):
            n = CMD_SLOTS.index(key[7:])
            t = cmd["@command"]
            c2[0][n] = t
            c2[1][n] = cmd_from_hlx(t, cmd)
            if n >= 6 and "@fs_label" in cmd:
                fs_lists[n - 6].append((not cmd.get("@fs_primary"), {0: 3, 5: _b(cmd["@fs_label"]), 6: cmd.get("@fs_ledcolor", 0),
                                        7: cmd.get("@fs_enabled", False)}, cmd))
    c3 = []
    for lst in fs_lists:
        lst.sort(key=lambda x: x[0])
        out = []
        for n, (_, i, f) in enumerate(lst):
            e = {10: n, 11: i, 12: f.get("@fs_momentary", False), 13: "@fs_customlabel" in f,
                 14: _b(f.get("@fs_customlabel", "")), 15: False, 16: 0}
            if i[0] == 3:
                e[10] = 7
            out.append(e)
        c3.append(out or None)
    # snapshots
    snaps = []
    for k in range(4):
        sn = tone.get(f"snapshot{k}") or {}
        st = [[None, False], [None, False]] + [[None, True]] * 0
        states = []
        for j in range(20):
            t = chain[j][19]
            if t in (6, 7):
                bn = next(n for n, jj in names.items() if jj == j)
                states.append([None, ((sn.get("blocks") or {}).get("dsp0") or {}).get(bn, chain[j][20][10])])
            elif t == 2:
                states.append([None, ((sn.get("blocks") or {}).get("dsp0") or {}).get("split", True) if sabj else True])
            elif t in (0, 1, 3):
                states.append([None, False])
            else:
                states.append([None, True])
        vals = [[False, 64, None] for _ in range(64)]
        sc = (sn.get("controllers") or {}).get("dsp0") or {}
        for n, (cn, j, ref, c, bname, pname) in enumerate(ctl):
            v = (sc.get(bname) or {}).get(pname)
            if v is not None:
                vals[n] = [v.get("@fs_enabled", False), n, _num(v["@value"])]
        cmds = [[16, False, [0] * 7] for _ in range(16)]
        for key, cmd in (sn.get("commands") or {}).items():
            n = CMD_SLOTS.index(key[7:])
            cmds[n] = [n, cmd.get("@fs_enabled", False), cmd_from_hlx(c2[0][n], cmd, True)]
        snaps.append({0: sn.get("@valid", k == 0), 1: cmds, 2: vals, 3: states, 4: _b(sn.get("@name", f"SNAPSHOT {k + 1}")),
                      5: _num(sn.get("@tempo", g.get("@tempo", 120.0))), 12: sn.get("@ledcolor", 0),
                      14: sn.get("@custom_name", False)})
    vx = tone.get("variax") or {}
    g5 = {16: _num(g.get("@tempo", 120.0))}
    for key, n in VARIAX[:3]:
        g5[key] = _num(vx.get(n, 0 if key == 45 else -0.1))
    g5[48] = vx.get("@variax_lockctrls", 0)
    g5[49] = vx.get("@variax_customtuning", False)
    for k in range(6):
        g5[50 + k] = vx.get(f"@variax_str{k + 1}tuning", 0)
    g5[56] = vx.get("@variax_magmode", True)
    g5[30] = g.get("@guitarinputZ", 0)
    for k in range(6):
        g5[111 + k] = _num(vx.get(f"@variax_str{k + 1}level", 1.0))
    g5.update({380: g.get("@DtSelect", 2), 381: g.get("@PowercabSelect", 2), 252: g.get("@PowercabMode", 0),
               253: g.get("@PowercabVoicing", 0), 134: g.get("@guitarpad", 0)})
    cur = 1
    cg = g.get("@cursor_group")
    if cg in names:
        cur = names[cg]
    elif "@cursor_position" in g:
        cur = (1 if g.get("@cursor_path", 0) == 0 else 11) + g["@cursor_position"]
    raw = {7: {36: b"P36\0", 35: h.get("device_version", 58720256), 37: _b((h.get("meta") or {}).get("build_sha", ""))},
           0: {21: 1 if sabj else 0, 22: chain}, 1: None,
           3: {7: g.get("@pedalstate", 2), 8: c3}, 4: c4, 2: c2, 5: g5, 6: {98: cur, 26: 0},
           # 10.8 = number of controller assignments. If it is too low, the Stomp takes an edited parameter
           # for a new assignment and gives every snapshot the same value.
           10: {6: g.get("@current_snapshot", 0), 7: 0, 8: len(ctl), 9: 20, 10: snaps, 13: [True] * 20}}
    if tone.get("irUuidTable"):
        t = tone["irUuidTable"]
        raw[12] = [_b(t.get(f"{n:03}", "")) for n in range(128)]
    return raw


def cmd_from_hlx(t, cmd, snapshot=False):
    v = [0] * 7
    if t == 19 and not snapshot:
        v[0] = 19  # the Stomp repeats the type here for program change (seen once)
    for k, n in CMD_PARAMS.get(t, [(k, f"@v{k}") for k in range(7)]):
        v[k] = cmd.get(n, 0)
    return v


def to_blob(cat, h: dict) -> bytes:
    return blob.encode(to_blob_raw(cat, h))


# ---------------------------------------------------------------- test

def diff(a, b, path, out, tol=True):
    if isinstance(a, dict) and isinstance(b, dict):
        for k in set(a) | set(b):
            if k not in a:
                out.append((path + "." + str(k), "missing"))
            elif k not in b:
                out.append((path + "." + str(k), "extra"))
            else:
                diff(a[k], b[k], path + "." + str(k), out)
    elif isinstance(a, list) and isinstance(b, list) and len(a) == len(b):
        for i, (x, y) in enumerate(zip(a, b)):
            diff(x, y, path + "[]", out)
    elif a != b and not (isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool)
                         and not isinstance(b, bool) and f32(a) == f32(b) and type(a) is type(b)):
        out.append((path, f"{a!r} != {b!r}"))


def _norm(o, path=()):
    """For comparing an imported blob with the Stomp's: floats at HX Edit's 6 digits, bytes as str."""
    if isinstance(o, dict):
        return {k: _norm(v, path + (k,)) for k, v in o.items()}
    if isinstance(o, list):
        return [_norm(v, path) for v in o]
    if isinstance(o, float):
        return short(o)
    return o


IGNORE = [(7, 35), (10, 7)]  # not in an .hlx: firmware that made it, a snapshot counter


def test_import(folder: Path, hxb: Path):
    import collections
    cat = Catalog()
    H = json.loads(hxb.read_text(encoding="utf-8"))["data"]["presets"]
    agg, ex, same, n = collections.Counter(), {}, 0, 0
    for i, f in enumerate(sorted(folder.glob("*.blob"))):
        b = f.read_bytes()
        want = blob.decode_raw(b)
        if len(want[10][10][0][1]) != 16:
            continue  # older blob generation (fw before 3.x): the import writes the current one
        n += 1
        try:
            got = to_blob_raw(cat, H[i])
        except Exception as e:  # noqa: BLE001
            agg[f"error {e}"] += 1
            continue
        for a, k in IGNORE:
            got[a][k] = want[a][k]
        for lst in (want.get(3) or {}).get(8) or []:  # the order field of footswitch entries (also not in an .hlx)
            for e in lst or []:
                e[10] = 0
        for lst in got[3][8]:
            for e in lst or []:
                e[10] = 0
        d = []
        diff(_norm(got), _norm(want), "", d)
        for p, what in d:
            agg[p + " " + (what if what in ("missing", "extra") else "value")] += 1
            ex.setdefault(p + " " + (what if what in ("missing", "extra") else "value"), (i, what))
        if not d:
            same += 1
    for k, c in agg.most_common(40):
        print(f"{c:5} {k}   e.g. {ex.get(k)}")
    print(f"{same}/{n} current-format presets import to the same blob (floats at 6 digits)")


def test(folder: Path, hxb: Path, only=None):
    import collections
    import re
    cat = Catalog()
    H = json.loads(hxb.read_text(encoding="utf-8"))["data"]["presets"]
    files = sorted(folder.glob("*.blob"))
    agg = collections.Counter()
    ex = {}
    for i, f in enumerate(files):
        raw = blob.decode_raw(f.read_bytes())
        got = to_hlx(cat, raw, H[i]["meta"]["name"])
        want = H[i]
        if only:
            got, want = eval("got" + only, {"got": got}), eval("want" + only, {"want": want})
        d = []
        diff(got, want, "", d)
        for p, what in d:
            key = re.sub(r"block\d+", "blockN", p) + " " + (what if what in ("missing", "extra") else "value")
            agg[key] += 1
            ex.setdefault(key, (i, p, what))
    for k, c in agg.most_common(60):
        print(f"{c:5} {k}   e.g. {ex[k][0]} {ex[k][2][:90]}")
    print(f"{sum(agg.values())} differences")


def test_roundtrip(folder: Path):
    cat = Catalog()
    same = n = 0
    for f in sorted(folder.glob("*.blob")):
        want = blob.decode_raw(f.read_bytes())
        got = to_blob_raw(cat, to_hlx(cat, want, "x"))
        current = len(want[10][10][0][1]) == 16
        for a_, k in IGNORE:
            got[a_][k] = want[a_][k]
        if current:
            for lst in list((want.get(3) or {}).get(8) or []) + list(got[3][8]):
                for e in lst or []:
                    e[10] = 0
        d = []
        diff(_norm(got), _norm(want), "", d)
        n += 1
        if not d:
            same += 1
        elif current:
            print(f.name, d[:3])
    print(f"{same}/{n} blobs survive blob -> .hlx -> blob (floats at 6 digits; older-format blobs come back in the current format)")


def bridge_get(host, path):
    import urllib.request
    with urllib.request.urlopen(f"http://{host}{path}", timeout=30) as r:
        return r.read(), r.headers


def bridge_post(host, path, data):
    import urllib.error
    import urllib.request
    req = urllib.request.Request(f"http://{host}{path}", data=data, method="POST",
                                 headers={"Content-Type": "application/octet-stream"})
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            return r.status, r.read().decode(errors="replace")
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode(errors="replace")


def main():
    import argparse
    import urllib.parse
    a = sys.argv[1:]
    if a and a[0] in ("export", "preview", "import", "convert"):
        ap = argparse.ArgumentParser()
        ap.add_argument("cmd")
        ap.add_argument("file", nargs="?")
        ap.add_argument("out", nargs="?")
        ap.add_argument("--pos", type=int)
        ap.add_argument("--expect")
        ap.add_argument("--name")
        ap.add_argument("--host", default="hx-bridge.local")
        o = ap.parse_args(a)
        cat = Catalog()
        if o.cmd == "export":
            if o.pos is not None:
                b, hdr = bridge_get(o.host, f"/api/stored?pos={o.pos}")
                name = hdr.get("X-Preset-Name", f"Preset {o.pos + 1}")
                out = Path(o.file or f"{o.pos + 1:03} {name}.hlx".replace("/", "_").replace(":", "_"))
            else:
                b = Path(o.file).read_bytes()
                name = Path(o.file).stem.split(" ", 1)[-1]
                out = Path(o.out or Path(o.file).with_suffix(".hlx"))
            h = {"data": to_hlx(cat, blob.decode_raw(b), name), "meta": {"original": 0, "pbn": 0, "premium": 0},
                 "schema": "L6Preset", "version": 6}
            out.write_text(json.dumps(h, indent=1, ensure_ascii=False), encoding="utf-8")
            print(f"wrote {out}")
            return
        h = json.loads(Path(o.file).read_text(encoding="utf-8-sig"))
        h = h.get("data", h)
        b = to_blob(cat, h)
        if o.cmd == "convert":
            Path(o.out).write_bytes(b)
            print(f"wrote {o.out} ({len(b)} B)")
        elif o.cmd == "preview":
            pos = 13 if o.pos is None else o.pos
            st, msg = bridge_post(o.host, f"/api/preview?pos={pos}", b)
            print(st, msg.strip())
        else:
            if o.pos is None or o.expect is None:
                sys.exit("import needs --pos and --expect (the name stored there now)")
            q = urllib.parse.urlencode({"pos": o.pos, "expect": o.expect, "name": o.name or h["meta"]["name"]})
            st, msg = bridge_post(o.host, f"/api/stored?{q}", b)
            print(st, msg.strip())
        return
    if a and a[0] == "test-roundtrip":
        test_roundtrip(Path(a[1]))
    elif a and a[0] == "test-import":
        test_import(Path(a[1]), Path(a[2]))
    elif a and a[0] == "test":
        test(Path(a[1]), Path(a[2]), a[3] if len(a) > 3 else None)
    else:
        print(__doc__)


if __name__ == "__main__":
    main()

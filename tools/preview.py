#!/usr/bin/env python3
"""preview.py - rough mock-up of every Seedbank tab from skins/TUI.json (writes /tmp/seedbank_<tab>.png).
Values come from the parameter defaults in params.json (plus a few demo values)."""
import json, os, sys, math, re
from PIL import Image, ImageDraw, ImageFont
HERE = os.path.dirname(os.path.abspath(__file__)); SK = os.path.join(HERE, "..", "skins")
params = json.load(open(os.path.join(HERE, "params.json")))["params"]
def last_wins(pairs):
    d = {}
    for k, v in pairs: d[k] = v
    return d
tui = json.load(open(os.path.join(SK, "TUI.json")), object_pairs_hook=last_wins)
defs = {d["key"]: d["value"] for d in tui["pageData"]["componentDefinitions"]["localComponentDefinitions"]}
NAME = {p["index"]: p for p in params}
val = {p["index"]: p["default"] for p in params}           # normalised
demo = {}
import math as _m
for _y in range(12):
    for _x in range(32):
        _v = 0
        _h = (_x * 7 + _y * 13) % 17
        if _y >= 11 - int(4 + 3 * _m.sin(_x * 0.5)) and _x % 2 == 0: _v = 1 + (_x // 7) % 5
        elif _h == 0: _v = 1 + (_x + _y) % 5
        demo["Px %d %d" % (_x, _y)] = _v / 5
import random as _r
_rr = _r.Random(5)
for p in params:
    if p["name"] in demo: val[p["index"]] = demo[p["name"]]
local = {}
def font(s): return ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", max(7, int(s)))
def resolve(h, remaps):
    for m in remaps:
        if h in m: h = m[h]
    return h
def inc(v, r):
    mm = re.search(r"\{Increment:Base=(\d+)\}", v)
    return v if not mm else v.replace(mm.group(0), str(int(mm.group(1)) + r))
def handle_val(h):
    if h.startswith("Local/"): return local.get(h, 0), int(h.split("/")[1])
    if h.startswith("Parameter "): i = int(h.split()[1]); return val[i], None
    return 0, None
def visible(b, remaps):
    if b.get("whenVisible") == "WhenFocussed": return False
    for h in b.get("additionalInvalidatingHandles", []) or []:
        m = re.match(r"(Indexed|Ranged)Enabling/(.*)", h)
        if not m: continue
        parts = m.group(2).split("/")
        if m.group(1) == "Indexed":
            idx, n, hh = int(parts[0]), int(parts[1]), "/".join(parts[2:])
            hh = resolve(hh, remaps)
            v, rng = handle_val(hh)
            step = int(v) if rng else int(round(v * (n - 1)))
            if step != idx: return False
        else:
            lo, hi, n, hh = int(parts[0]), int(parts[1]), int(parts[2]), "/".join(parts[3:])
            v, _ = handle_val(resolve(hh, remaps)); step = int(round(v * (n - 1)))
            if not (lo <= step <= hi): return False
    return True
def disp(i):
    p = NAME[i]; v = val[i]
    if p["choices"]: return p["choices"][int(round(v * (len(p["choices"]) - 1)))]
    if p["kind"] == "bool": return "On" if v >= 0.5 else "Off"
    t = {"Idea": "GLITTER CRUSH   ·   Hyperpop", "Seed": "SEED 5EEDBA4C", "Key Info": "E Mixolydian", "Chord Info": "E  Bm  C#m  A",
         "Lead Info": "Chip  ·  Chip Arp", "Chords Info": "SuperSaw  ·  Chops", "Bass Info": "808  ·  808 Slides", "Texture Info": "Vox  ·  Vox Chops", "Drums Info": "Kit  ·  Hyperpop"}
    if p["name"] in t: return t[p["name"]]
    return p.get("display") or "%.2f" % v
def draw(img, comp, ox, oy, remaps):
    reps = comp.get("repeats", 1) if comp.get("version", 2) >= 3 else 1
    if reps > 1:
        for r in range(reps):
            sub = dict(comp); sub["version"] = 2
            kids = []
            for e in comp["componentsData"]:
                e2 = json.loads(json.dumps(e))
                for m in e2.get("handle remapping", {}).get("map", []): m["value"] = inc(m["value"], r)
                kids.append(e2)
            sub["componentsData"] = kids
            w = float(comp["componentsData"][0]["bounds"]["bounds"].split()[2])
            draw(img, sub, ox + r * w, oy, remaps)
        return
    d = ImageDraw.Draw(img)
    for e in comp["componentsData"]:
        b = e["bounds"]; cd = e["componentData"]; typ = cd["type"]; data = cd["data"]
        rm = {m["key"]: m["value"] for m in e.get("handle remapping", {}).get("map", [])}
        chain = [rm] + remaps
        if not visible(b, chain): continue
        x, y, w, h = [float(v) for v in b["bounds"].split()]; X, Y = int(ox + x), int(oy + y)
        def H(name="handleName"):
            return resolve(data.get(name, "Data"), chain)
        if typ in defs: draw(img, defs[typ], X, Y, chain); continue
        if typ == "Image":
            img.alpha_composite(Image.open(os.path.join(SK, data["image"])).convert("RGBA").resize((int(w), int(h))), (X, Y))
        elif typ in ("Button", "Indicator"):
            hh = H(); v, rng = handle_val(hh)
            n = data.get("numButtonsInGroup", data.get("numIndicatorsInGroup", 1)); bid = data.get("buttonId", data.get("indicatorId", 1))
            step = int(v) if rng else int(round(v * (max(n, 2) - 1)))
            im = Image.open(os.path.join(SK, data["onImage" if step == bid else "offImage"])).convert("RGBA")
            img.alpha_composite(im, (X, Y))
        elif typ == "HaloDisplay":
            v, _ = handle_val(H()); d.arc([X, Y, X + w, Y + h], 135, 135 + 270 * v, fill=(60, 240, 255), width=int(data["lineWidth"]))
        elif typ == "Knob" and data["knobType"] == "RotatingImage":
            v, _ = handle_val(H())
            img.alpha_composite(Image.open(os.path.join(SK, data["backgroundImage"])).convert("RGBA"), (X, Y))
            img.alpha_composite(Image.open(os.path.join(SK, data["foregroundImage"])).convert("RGBA").rotate(-(-135 + 270 * v), resample=Image.BICUBIC), (X, Y))
        elif typ == "Knob":
            hh = H(); i = int(hh.split()[1])
            d.text((X, Y + h / 2), disp(i), font=font(data["textStyle"]["font"]["height"] * 0.8), fill=(232, 240, 255), anchor="lm")
        elif typ == "Slider":
            v, _ = handle_val(H()); c = data["valueColour"]; col = (int(c[2:4], 16), int(c[4:6], 16), int(c[6:], 16))
            d.rectangle([X, Y, X + w, Y + h], fill=(20, 16, 40), outline=(70, 60, 110))
            if data.get("isBipolar"):
                mid = Y + h / 2; top = Y + h * (1 - v)
                d.rectangle([X + 1, min(mid, top), X + w - 1, max(mid, top)], fill=col)
            else: d.rectangle([X + 1, Y + h * (1 - v), X + w - 1, Y + h - 1], fill=col)
        elif typ == "Label":
            ts = data["textStyle"]; col = ts["colour"]; c = (int(col[2:4], 16), int(col[4:6], 16), int(col[6:], 16), int(col[:2], 16))
            if data["type"] == "Text": t = data["text"]
            else:
                hh = H(); t = disp(int(hh.split()[1])) if hh.startswith("Parameter") else "?"
            if ts.get("case") == "Upper Case": t = t.upper()
            f = font(ts["font"]["height"] * 0.78); j = ts["justification"]
            if "horizontallyCentred" in j: d.text((X + w / 2, Y + h / 2), t, font=f, fill=c, anchor="mm")
            elif "right" in j: d.text((X + w, Y + h / 2), t, font=f, fill=c, anchor="rm")
            else: d.text((X, Y + h / 2), t, font=f, fill=c, anchor="lm")
for t in tui["pageData"]["tabs"]:
    img = Image.new("RGBA", (1280, 628), (0, 0, 0, 255)); draw(img, t["componentDefinition"], 0, 0, [])
    out = "/tmp/seedbank_%s.png" % re.sub(r"[^a-z0-9]+", "_", t["tabName"].lower()); img.convert("RGB").save(out); print(out)

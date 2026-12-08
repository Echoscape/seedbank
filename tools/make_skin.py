#!/usr/bin/env python3
"""make_skin.py - draws Seedbank's pixel-screen artwork and writes its MPC skin (skins/TUI.json, Q-Links.json, PNGs).

Run:  python3 plugins/Seedbank/tools/make_skin.py
Needs tools/params.json (regenerate after parameter changes):
    .sdk-tools/host_sim plugins/Seedbank/build/native/seedbank.so dump > plugins/Seedbank/tools/params.json

Look: a black instrument with a 32 x 12 live pixel screen (each pixel is a parameter the plugin's
worker thread lights up), a monospace control table, a big white ROLL button and minimal pixel-ring
knobs. Original artwork, generated here.
"""
import json, math, os, random
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "skins"); os.makedirs(OUT, exist_ok=True)
PARAMS = json.load(open(os.path.join(HERE, "params.json")))["params"]
IDX = {p["name"]: p["index"] for p in PARAMS}
def P(name): return "Parameter %d" % IDX[name]

WHITE = (240, 240, 236); INK = (5, 5, 6); DIM = (150, 150, 146); GREY = (70, 70, 70)
PXC = [None, (255, 64, 160), (40, 220, 255), (255, 184, 40), (150, 255, 70), (245, 245, 245)]   # lead chords bass texture drums
CYAN = (235, 235, 230); YEL = (255, 184, 40); PINK = WHITE; VIOLET = WHITE; LIME = WHITE   # names the shared helpers use

def hx(c, a=255): return "%02x%02x%02x%02x" % (a, c[0], c[1], c[2])
def font(sz, kind="mono"):
    f = {"bold": "DejaVuSans-Bold.ttf", "mono": "DejaVuSansMono.ttf", "monob": "DejaVuSansMono-Bold.ttf"}[kind]
    return ImageFont.truetype("/usr/share/fonts/truetype/dejavu/" + f, sz)
SS = 3
def save(img, name): img.save(os.path.join(OUT, name), optimize=True); return name

# screen geometry
SX, SY, CELL, PW_, PH_ = 22, 58, 22, 32, 12
TX = 22 + PW_ * CELL + 24      # control table x

# ================================================================ artwork
def scene(W=1280, H=628, seed=1):
    img = Image.new("RGBA", (W, H), INK + (255,)); d = ImageDraw.Draw(img)
    for y in range(0, H, 4):
        for x in range((y // 4) % 2 * 2, W, 4):
            d.point((x, y), fill=(14, 14, 15, 255))
    return img

def bubble(img, box, title=None, col=WHITE, r=0):
    x0, y0, x1, y1 = box
    d = ImageDraw.Draw(img, "RGBA")
    d.rectangle(box, fill=(9, 9, 10, 255), outline=GREY + (255,), width=1)
    if title:
        f = font(13, "mono")
        tw = d.textlength(title, font=f)
        d.rectangle((x0 + 10, y0 - 8, x0 + 30 + tw, y0 + 8), fill=INK + (255,))
        d.rectangle((x0 + 14, y0 - 4, x0 + 22, y0 + 4), fill=col + (255,))
        d.text((x0 + 26, y0), title, font=f, fill=DIM + (255,), anchor="lm")

def pixel_text(txt, scale=6, col=WHITE, fs=11):
    f = font(fs, "bold")
    tmp = Image.new("L", (10, 10)); bb = ImageDraw.Draw(tmp).textbbox((0, 0), txt, font=f)
    w, h = bb[2] - bb[0] + 2, bb[3] - bb[1] + 2
    m = Image.new("L", (w, h), 0); ImageDraw.Draw(m).text((1 - bb[0], 1 - bb[1]), txt, font=f, fill=255)
    m = m.point(lambda v: 255 if v > 120 else 0)
    out = Image.new("RGBA", (w * scale, h * scale), (0, 0, 0, 0)); d = ImageDraw.Draw(out)
    for y in range(h):
        for x in range(w):
            if m.getpixel((x, y)): d.rectangle([x * scale, y * scale, x * scale + scale - 2, y * scale + scale - 2], fill=col + (255,))
    return out

def cell_img(c, on=True, CELL=CELL):
    img = Image.new("RGBA", (CELL, CELL), (0, 0, 0, 0)); d = ImageDraw.Draw(img)
    col = PXC[c]
    g = Image.new("RGBA", (CELL, CELL), (0, 0, 0, 0)); ImageDraw.Draw(g).rectangle([2, 2, CELL - 3, CELL - 3], fill=col + (200,))
    img.alpha_composite(g.filter(ImageFilter.GaussianBlur(2)))
    m = 3 if CELL > 16 else 2
    d.rectangle([m, m, CELL - m - 1, CELL - m - 1], fill=col + (255,))
    if CELL > 16: d.rectangle([4, 4, CELL - 9, 6], fill=(255, 255, 255, 110))
    return img

def knob_bg(size):
    S = size * SS; img = Image.new("RGBA", (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(img); c = S / 2
    for k in range(19):
        a = math.radians(135 + 270 * k / 18); r = S * 0.46; q = S * 0.022
        x, y = c + math.cos(a) * r, c + math.sin(a) * r
        d.rectangle([x - q, y - q, x + q, y + q], fill=(64, 64, 64, 255))
    R = S * 0.37
    d.ellipse([c - R, c - R, c + R, c + R], fill=(16, 16, 17, 255), outline=(90, 90, 90, 255), width=SS * 2)
    return img.resize((size, size), Image.LANCZOS)

def knob_fg(size):
    S = size * SS; img = Image.new("RGBA", (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(img); c = S / 2; R = S * 0.30
    d.ellipse([c - R, c - R, c + R, c + R], fill=(28, 28, 30, 255))
    d.rectangle([c - S * 0.03, c - R * 0.95, c + S * 0.03, c - R * 0.35], fill=WHITE + (255,))
    return img.resize((size, size), Image.LANCZOS)

def pill(on, w, h, col):
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0)); d = ImageDraw.Draw(img)
    if on:
        d.rectangle([2, 2, w - 3, h - 3], fill=tuple(int(c * 0.32) for c in col) + (255,), outline=col + (255,), width=2)
        d.rectangle([8, h // 2 - 4, 16, h // 2 + 4], fill=col + (255,))
    else:
        d.rectangle([2, 2, w - 3, h - 3], fill=(12, 12, 13, 255), outline=(110, 110, 110, 255), width=2)
    return img

def roll_button(on, D=232):
    S = D * SS; img = Image.new("RGBA", (S, S), (0, 0, 0, 0)); d = ImageDraw.Draw(img); c = S / 2
    if on:
        g = Image.new("RGBA", (S, S), (0, 0, 0, 0)); ImageDraw.Draw(g).ellipse([S * 0.04, S * 0.04, S * 0.96, S * 0.96], fill=(255, 64, 160, 230))
        img.alpha_composite(g.filter(ImageFilter.GaussianBlur(10 * SS)))
    R = S * 0.44
    d.ellipse([c - R, c - R + 8 * SS, c + R, c + R + 8 * SS], fill=(150, 150, 146, 255))
    off = 3 * SS if on else 0
    d.ellipse([c - R, c - R + off, c + R, c + R + off], fill=(255, 210, 230, 255) if on else (238, 238, 232, 255))
    img = img.resize((D, D), Image.LANCZOS)
    t = pixel_text("ROLL", 4 if D > 200 else 3, INK, 15 if D > 200 else 12); img.alpha_composite(t, ((D - t.width) // 2, (D - t.height) // 2 + (2 if on else 0) - 8))
    return img
# ================================================================ JSON helpers
class O:
    def __init__(self, *pairs): self.pairs = list(pairs)
def cdumps(v):
    if isinstance(v, O): return "{" + ",".join("%s:%s" % (json.dumps(k), cdumps(x)) for k, x in v.pairs) + "}"
    if isinstance(v, list): return "[" + ",".join(cdumps(x) for x in v) + "]"
    if isinstance(v, float): return repr(v)
    return json.dumps(v)
def dumps(v, ind=0):
    sp = "  " * ind
    if isinstance(v, O):
        if not v.pairs: return "{}"
        return "{\n" + ",\n".join("%s  %s: %s" % (sp, json.dumps(k), dumps(x, ind + 1)) for k, x in v.pairs) + "\n" + sp + "}"
    if isinstance(v, list):
        if not v: return "[]"
        if all(not isinstance(x, (O, list)) for x in v): return "[" + ", ".join(dumps(x) for x in v) + "]"
        return "[\n" + ",\n".join(sp + "  " + dumps(x, ind + 1) for x in v) + "\n" + sp + "]"
    if isinstance(v, float): return repr(v)
    return json.dumps(v)
def bgd(colour="0"):
    return O(("version", 1), ("focussed", O(("version", 1), ("colour", colour), ("image", ""))), ("unfocussed", O(("version", 1), ("colour", colour), ("image", ""))))
def R(x, y, w, h): return "%d %d %d %d" % (x, y, w, h)
def bounds(rect, focus="No", show="Show", when="Always", inval=None):
    p = [("version", 2 if inval else 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", show), ("whenVisible", when), ("boundsType", "Absolute"), ("bounds", rect)]
    if inval: p.append(("additionalInvalidatingHandles", inval))
    return O(*p)
def entry(name, typ, data, rect, remap=None, focus="No", show="Show", when="Always", inval=None):
    return O(("version", 2), ("componentData", O(("version", 1), ("name", name), ("type", typ), ("data", data))),
             ("handle remapping", O(("version", 1), ("map", [O(("key", k), ("value", v)) for k, v in (remap or [])]))),
             ("bounds", bounds(rect, focus, show, when, inval)))
def comp(children, actions=None, bg=None, ignore=False):
    return O(("version", 2), ("actions", actions or []), ("backgroundData", bg or bgd()), ("ignoreMousePresses", ignore), ("disableCoarseDataWheel", False), ("componentsData", children))
def comp_repeat(children, n):
    return O(("version", 3), ("actions", []), ("backgroundData", bgd()), ("ignoreMousePresses", False), ("disableCoarseDataWheel", False), ("repeats", n), ("componentsData", children))
def step_row(lane, first):
    """32 step cells for one lane, built with repeats + {Increment} (keeps TUI.json small)."""
    cell = "cell%d" % lane
    if cell not in DEFS:
        DEFS[cell] = comp([entry("b", "Button", O(("version", 2), ("onImage", "step_%d_on.png" % lane), ("offImage", "step_off.png"), ("buttonId", 1),
                                                 ("numButtonsInGroup", 1), ("handleName", "Data"), ("gestureBehaviour", "Instant")), R(2, 0, CW - 4, LH - 6), focus="Yes", show="Hide"),
                           entry("m", "Image", image("step_mark_%d.png" % lane), R(2, 0, CW - 4, LH - 6), inval=["IndexedEnabling/1/3/Data"])])
    row = "row%d_%d" % (lane, first)
    if row not in DEFS:
        base = IDX["%s %d" % (SHORT[lane], first + 1)]
        DEFS[row] = comp_repeat([entry("c", cell, O(("version", 1), ("handleName", "Data")), R(0, 0, CW, LH - 6),
                                       remap=[("Data", "Parameter {Increment:Base=%d}" % base)], focus="Children")], 32)
    return row
def action(on, handler, handle="Data", extra=""): return O(("version", 1), ("onAction", on), ("handler", handler), ("handleName", handle), ("additionalData", extra))
def tstyle(size, colour, just="left verticallyCentred", fnt="Nexa", style="Bold", case="Original"):
    return O(("version", 1), ("font", O(("version", 1), ("name", fnt), ("style", style), ("height", float(size)))), ("colour", colour), ("justification", just), ("case", case))
def label(kind, size, colour, just="left verticallyCentred", text=None, handle="Data", fnt="Nexa", style="Bold", case="Original"):
    p = [("version", 1), ("textStyle", tstyle(size, colour, just, fnt, style, case)), ("type", kind), ("handleName", handle)]
    if kind == "Text": p.append(("text", text))
    return O(*p)
def image(img): return O(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", img))
def text(name, rect, txt, size=12, colour=DIM, just="horizontallyCentred verticallyCentred", inval=None, fnt="Nexa"):
    return entry(name, "Label", label("Text", size, hx(colour), just, text=txt, handle="Invalid", fnt=fnt, case="Upper Case"), rect, inval=inval)
FOCUS = O(("version", 1), ("backgroundColour", "1affffff"), ("outlineColour", "ffffffff"), ("backgroundInset", 2.0), ("outlineThickness", 2.0))
STD = lambda ov: [action("Mouse Down", "Q-Link"), action("Double Click", "Show Overlay", "Data", ov), action("Enter Pressed", "Show Overlay", "Data", ov)]

DEFS = {}
def knob_def(W, H, K, vsize):
    kx = (W - K) // 2
    kids = [entry("focus", "Focus", FOCUS, R(0, 0, W, H), when="WhenFocussed"),
            entry("halo", "HaloDisplay", O(("version", 1), ("lineWidth", 4.0), ("lineColour", hx(CYAN)), ("clipColour", hx(YEL)), ("style", "Circular"),
                                           ("handleName", "Data"), ("arcMin", -0.75), ("arcMax", 0.75)), R(kx + 1, 3, K - 2, K - 2)),
            entry("knob", "Knob", O(("version", 4), ("knobType", "RotatingImage"), ("foregroundImage", "knob_fg_%d.png" % K), ("backgroundImage", "knob_bg_%d.png" % K),
                                    ("imageScale", 1.0), ("dragOrientation", "Vertical"), ("handleName", "Data")), R(kx, 2, K, K)),
            entry("value", "Label", label("Value", vsize, hx(WHITE), "horizontallyCentred verticallyCentred", fnt="Titillium Web", style="SemiBold"), R(0, H - vsize - 6, W, vsize + 4))]
    return comp(kids, STD("knob overlay"))
def browse_def(w, h, size):
    kids = [entry("focus", "Focus", FOCUS, R(0, 0, w, h), when="WhenFocussed"),
            entry("val", "Knob", O(("version", 4), ("knobType", "ValueSlider"), ("textStyle", tstyle(size, hx(WHITE), "left verticallyCentred", "Titillium Web", "SemiBold")),
                                   ("dragOrientation", "Vertical"), ("handleName", "Data")), R(8, 0, w - 16, h))]
    return comp(kids, STD("knob overlay"))
def overlay_knob():
    data = O(("version", 2), ("version", 1), ("actions", [O(("version", 1), ("onAction", "Focus Lost"), ("handler", "Focus Lost"), ("handleName", "Focus Lost"), ("additionalData", ""))]),
             ("overlayType", "Knob With Header"), ("scaleType", "Linear"), ("polarityType", "Unipolar"), ("showMinusSign", True), ("handleName", "Data"))
    return comp([entry("overlay", "KnobOverlay", data, "0 0 1280 800", focus="Yes")], ignore=True)

BIG = (112, 120, 66, 15)     # w, h, knob, value text size
SMALL = (78, 94, 44, 13)
class Panel:
    n = 0
    def __init__(self, x, y, w, h, title, col=PINK):
        self.x, self.y, self.w, self.h, self.title, self.col = x, y, w, h, title, col
        self.kids = []; Panel.n += 1; self.name = "panel%d" % Panel.n
    def knob(self, x, y, pname, lab, size=BIG, inval=None):
        W, H, K, vs = size; key = "knob%d" % K
        DEFS.setdefault(key, knob_def(W, H, K, vs))
        self.kids.append(entry("k_" + pname, key, O(("version", 1), ("handleName", "Data")), R(x, y, W, H), remap=[("Data", P(pname))], focus="Yes", show="Hide", inval=inval))
        self.kids.append(text("l_" + pname, R(x - 4, y + K + 4, W + 8, 14), lab, 11 if size == BIG else 10, DIM, inval=inval))
    def grid(self, names, labels, cols=2, x0=6, y0=22, size=BIG):
        W, H = size[0], size[1]
        for i, (n, l) in enumerate(zip(names, labels)):
            if n: self.knob(x0 + (i % cols) * W, y0 + (i // cols) * H, n, l, size)
    def browse(self, x, y, w, h, pname, lab, size=18):
        key = "browse_%d_%d" % (w, h); DEFS.setdefault(key, browse_def(w, h, size))
        self.kids.append(text("t_" + pname, R(x + 8, y, w, 12), lab, 10, self.col, "left verticallyCentred"))
        self.kids.append(entry("b_" + pname, key, O(("version", 1), ("handleName", "Data")), R(x, y + 12, w, h), remap=[("Data", P(pname))], focus="Yes", show="Hide"))
    def toggle(self, x, y, w, h, pname, lab, col=PINK):
        img = "pill_%d_%d_%s" % (w, h, "%02x%02x%02x" % col)
        PILLS.add((w, h, col))
        self.kids.append(entry("t_" + pname, "Button", O(("version", 2), ("onImage", img + "_on.png"), ("offImage", "pill_%d_%d_off.png" % (w, h)), ("buttonId", 1),
                                                           ("numButtonsInGroup", 1), ("handleName", P(pname)), ("gestureBehaviour", "Instant")), R(x, y, w, h), focus="Yes"))
        self.kids.append(text("tl_" + pname, R(x, y, w, h), lab, 12, WHITE))
    def add(self, e): self.kids.append(e)
    def entry(self):
        DEFS[self.name] = comp(self.kids)
        return entry(self.name, self.name, O(("version", 1), ("handleName", "Data")), R(self.x, self.y, self.w, self.h), focus="Children")
    def qrect(self, pad=5): return R(self.x - pad, self.y - pad, self.w + 2 * pad, self.h + 2 * pad)
PILLS = set()

def page(tabname, fn, sub, panels, extras, qcols, bgname, seed, deco=None):
    bg = scene(seed=seed)
    for p in panels: bubble(bg, (p.x, p.y, p.x + p.w, p.y + p.h), p.title, p.col)
    if deco: deco(bg)
    save(bg.convert("RGB"), bgname)
    kids = [entry("bg", "Image", image(bgname), R(0, 0, 1280, 628))] + extras + [p.entry() for p in panels]
    tab = O(("version", 1), ("tabName", tabname), ("fnKeyIndex", fn), ("fnKeySubIndex", sub), ("componentDefinition", comp(kids, bg=bgd(hx(INK)))),
            ("qlinkBoundsData", [p.qrect() for p in panels]))
    q = {}
    for c in range(4):
        for r in range(4):
            n = qcols[c][r]; q[13 + c - 4 * r] = IDX[n] if n else -1
    qmap = O(("Tab", fn + 1), ("SubTab", sub + 1), ("Bank Direction", "Column"), ("Q-Links", O(*[("Q-Link %d" % n, q[n]) for n in range(1, 17)])))
    return tab, qmap

# ================================================================ shared parts
def header(bg, title):
    d = ImageDraw.Draw(bg, "RGBA")
    lg = pixel_text("SEEDBANK", 3, WHITE); bg.alpha_composite(lg, (22, 12))
    x = 22 + lg.width + 14
    for i in range(1, 6): d.rectangle([x + (i - 1) * 12, 22, x + (i - 1) * 12 + 8, 30], fill=PXC[i] + (255,))
    d.text((1258, 26), "ECHOSCAPE  /  " + title, font=font(14, "mono"), fill=DIM + (255,), anchor="rm")

def screen_entries(x0=SX, y0=SY, cell=CELL, tag=""):
    """32 x 12 pixel matrix: one cell component (5 colour images) repeated across, 12 rows"""
    cname = "pxcell" + tag
    if cname not in DEFS:
        kids = [entry("c%d" % c, "Image", image("px_%d%s.png" % (c, tag)), R(0, 0, cell, cell), inval=["IndexedEnabling/%d/6/Data" % c]) for c in range(1, 6)]
        DEFS[cname] = comp(kids)
    rows = []
    for y in range(PH_):
        name = "pxrow%d%s" % (y, tag)
        if name not in DEFS:
            base = IDX["Px 0 %d" % y]
            DEFS[name] = comp_repeat([entry("cell", cname, O(("version", 1), ("handleName", "Data")), R(0, 0, cell, cell),
                                            remap=[("Data", "Parameter {Increment:Base=%d}" % base)])], PW_)
        rows.append(entry(name, name, O(("version", 1), ("handleName", "Data")), R(x0, y0 + y * cell, PW_ * cell, cell)))
    return rows

def screen_deco(bg, x0=SX, y0=SY, cell=CELL):
    d = ImageDraw.Draw(bg, "RGBA")
    d.rectangle([x0 - 8, y0 - 8, x0 + PW_ * cell + 7, y0 + PH_ * cell + 7], fill=(2, 2, 3, 255), outline=(90, 90, 90, 255), width=2)
    m = 3 if cell > 16 else 2
    for y in range(PH_):
        for x in range(PW_):
            X, Y = x0 + x * cell, y0 + y * cell
            d.rectangle([X + m, Y + m, X + cell - m - 1, Y + cell - m - 1], fill=(17, 17, 19, 255))

MX, MY, MC = 24, 392, 14
def mini_entries():
    kids = screen_entries(MX, MY, MC, "s")
    y = MY - 4
    for (pn, col, sz) in [("Idea", WHITE, 16), ("Key Info", WHITE, 14), ("Chord Info", WHITE, 14), ("Seed", DIM, 12)]:
        kids.append(entry("m_" + pn, "Label", label("Value", sz, hx(col), "left verticallyCentred", handle=P(pn), fnt="Titillium Web", style="SemiBold"), R(MX + PW_ * MC + 28, y, 700, 26)))
        y += 30
    kids.append(roll_entry(1264 - 150, MY + 8, 150))
    return kids

def table_entries():
    rows = [("idea", "Idea", WHITE, 16), ("seed", "Seed", DIM, 14), ("key", "Key Info", WHITE, 15), ("chords", "Chord Info", WHITE, 15)]
    kids = []
    y = SY - 6
    for (lab, pn, col, sz) in rows:
        kids.append(entry("t_" + lab, "Label", label("Value", sz, hx(col), "left verticallyCentred", handle=P(pn), fnt="Titillium Web", style="SemiBold"), R(TX + 92, y, 1258 - TX - 92, 26)))
        y += 28
    y += 10
    for p, nm in enumerate(["Lead", "Chords", "Bass", "Texture", "Drums"]):
        kids.append(entry("t_" + nm, "Label", label("Value", 15, hx(PXC[p + 1]), "left verticallyCentred", handle=P(nm + " Info"), fnt="Titillium Web", style="SemiBold"), R(TX + 92, y, 1258 - TX - 92, 26)))
        y += 28
    return kids

def table_deco(bg):
    d = ImageDraw.Draw(bg, "RGBA")
    x0, y0, x1, y1 = TX - 8, SY - 10, 1264, SY + PH_ * CELL + 9
    d.rectangle([x0, y0, x1, y1], fill=(9, 9, 10, 255), outline=GREY + (255,))
    f = font(13, "mono")
    y = SY - 6
    for lab in ["idea", "seed", "key", "chords"]:
        d.text((TX + 4, y + 13), lab, font=f, fill=(120, 120, 116, 255), anchor="lm"); y += 28
    d.line([(TX, y + 4), (x1 - 8, y + 4)], fill=(40, 40, 40, 255)); y += 10
    for p, lab in enumerate(["lead", "chords", "bass", "texture", "drums"]):
        d.rectangle([TX + 4, y + 8, TX + 14, y + 18], fill=PXC[p + 1] + (255,))
        d.text((TX + 22, y + 13), lab, font=f, fill=(120, 120, 116, 255), anchor="lm"); y += 28

def roll_entry(x, y, D=232):
    sfx = "" if D == 232 else "_%d" % D
    return entry("roll", "Button", O(("version", 2), ("onImage", "roll_on%s.png" % sfx), ("offImage", "roll_off%s.png" % sfx), ("buttonId", 1), ("numButtonsInGroup", 1),
                                     ("handleName", P("Roll")), ("gestureBehaviour", "Instant")), R(x, y, D, D), focus="Yes")

COLS4 = [16, 330, 644, 958]; PWD, PY, PHT = 306, 66, 296

def std_page(tabname, fn, sub, title, panels, qcols, seed, foot=None):
    def deco(bg):
        header(bg, title)
        screen_deco(bg, MX, MY, MC)
        if foot:
            ImageDraw.Draw(bg, "RGBA").text((640, 612), foot, font=font(12, "mono"), fill=(110, 110, 106, 255), anchor="mm")
    return page(tabname, fn, sub, panels, mini_entries(), qcols, "bg_%s.png" % tabname.lower().replace(" ", "_"), seed, deco)

# ================================================================ pages
def tab_main():
    BY = 352
    a = Panel(272, BY, 350, 258, "idea", PXC[1])
    for i, (pn, lab) in enumerate([("Prev", "< PREV"), ("Next", "NEXT >"), ("Mutate", "MUTATE"), ("Lock Key", "LOCK KEY")]):
        a.toggle(14 + (i % 2) * 164, 24 + (i // 2) * 74, 158, 62, pn, lab, PXC[1 + i])
    a.add(text("hint", R(14, 180, 322, 18), "locks + dice live on the PARTS page", 11, DIM, "left verticallyCentred", fnt="Titillium Web"))
    a.toggle(14, 204, 322, 42, "Play", "PLAY", PXC[4])
    b = Panel(638, BY, 300, 258, "genre", PXC[2])
    b.knob(18, 16, "Genre", "GENRE", BIG); b.knob(170, 16, "Visual", "VISUAL", BIG)
    b.knob(18, 136, "Density", "DENSITY", BIG); b.knob(170, 136, "Swing", "SWING", BIG)
    c = Panel(954, BY, 310, 258, "pads", PXC[3])
    c.knob(18, 16, "Run", "RUN", BIG); c.knob(176, 16, "Key Shift", "KEY SHIFT", BIG)
    c.knob(18, 136, "Pads", "PADS", BIG)
    c.toggle(170, 156, 124, 44, "Latch", "LATCH", PXC[3])
    def deco(bg):
        header(bg, "ONE-BUTTON GENRE SYNTH")
        screen_deco(bg); table_deco(bg)
        d = ImageDraw.Draw(bg, "RGBA")
        d.text((136, 600), "roll = new idea", font=font(12, "mono"), fill=(110, 110, 106, 255), anchor="mm")
    extras = screen_entries() + table_entries() + [roll_entry(20, 354)]
    return page("SEEDBANK", 0, 0, [a, b, c], extras,
                [["Prev", "Next", "Mutate", "Lock Key"], ["Genre", "Visual", "Density", "Swing"], ["Run", "Key Shift", "Pads", "Latch"], ["Roll", "Play", "Volume", "Drums On"]],
                "bg_main.png", 1, deco)

def part_panel(i, p):
    nm = ["Lead", "Chords", "Bass", "Texture"][p]
    pn = Panel(COLS4[i], PY, PWD, PHT, nm.lower(), PXC[p + 1])
    pn.grid([nm + " Level", nm + " Tone", nm + " Length", nm + " Octave"], ["LEVEL", "TONE", "LENGTH", "OCTAVE"], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    for k, (suf, lab) in enumerate([("Mute", "MUTE"), ("Lock", "LOCK"), ("Dice", "DICE")]):
        pn.toggle(14 + k * 94, 252, 88, 36, nm + " " + suf, lab, PXC[p + 1])
    return pn

def tab_parts():
    ps = [part_panel(i, i) for i in range(4)]
    return std_page("PARTS", 0, 1, "PARTS", ps,
                    [["Lead Level", "Lead Tone", "Lead Length", "Lead Octave"], ["Chords Level", "Chords Tone", "Chords Length", "Chords Octave"],
                     ["Bass Level", "Bass Tone", "Bass Length", "Bass Octave"], ["Texture Level", "Texture Tone", "Texture Length", "Texture Octave"]], 2,
                    "lock = keep this part when you roll  ·  dice = re-roll just this part  ·  tone / length / octave reset on every roll")

def tab_sends():
    a = Panel(COLS4[0], PY, PWD, PHT, "echo", PXC[2])
    for k, nm in enumerate(["Lead", "Chords", "Bass", "Texture", "Drums"]):
        a.knob(14 + (k % 3) * 94, 14 + (k // 3) * 132, nm + " Echo", nm.upper(), SMALL)
    b = Panel(COLS4[1], PY, PWD, PHT, "space", PXC[4])
    for k, nm in enumerate(["Lead", "Chords", "Bass", "Texture", "Drums"]):
        b.knob(14 + (k % 3) * 94, 14 + (k // 3) * 132, nm + " Space", nm.upper(), SMALL)
    c = Panel(COLS4[2], PY, PWD, PHT, "drums", PXC[5])
    c.grid(["Drums Level", "Drums Tone", "Drums Length", None], ["LEVEL", "TONE", "LENGTH", ""], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    c.toggle(PWD // 2 + 8, 14 + BIG[1] + 20, 120, 40, "Drums On", "DRUMS ON", PXC[5])
    for k, (suf, lab) in enumerate([("Mute", "MUTE"), ("Lock", "LOCK"), ("Dice", "DICE")]):
        c.toggle(14 + k * 94, 252, 88, 36, "Drums " + suf, lab, PXC[5])
    d = Panel(COLS4[3], PY, PWD, PHT, "groove", PXC[3])
    d.grid(["Density", "Swing", "Key Shift", "Volume"], ["DENSITY", "SWING", "KEY SHIFT", "VOLUME"], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    return std_page("SENDS", 1, 0, "SENDS + DRUMS", [a, b, c, d],
                    [["Lead Echo", "Chords Echo", "Bass Echo", "Texture Echo"], ["Lead Space", "Chords Space", "Bass Space", "Texture Space"],
                     ["Drums Level", "Drums Tone", "Drums Length", "Drums Space"], ["Density", "Swing", "Key Shift", "Volume"]], 3,
                    "echo = tempo delay send  ·  space = reverb send  ·  every roll sets these to suit the genre")

def tab_fx():
    a = Panel(COLS4[0], PY, PWD, PHT, "delay", PXC[2])
    a.grid(["Delay Mix", "Delay Time", "Delay Feedback", None], ["MIX", "TIME", "FEEDBACK", ""], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    b = Panel(COLS4[1], PY, PWD, PHT, "reverb", PXC[4])
    b.grid(["Reverb Mix", "Reverb Size", "Chorus", None], ["MIX", "SIZE", "CHORUS", ""], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    c = Panel(COLS4[2], PY, PWD, PHT, "colour", PXC[1])
    c.grid(["Drive", "Crush", "Lofi", "Wobble"], ["DRIVE", "CRUSH", "LOFI", "WOBBLE"], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    d = Panel(COLS4[3], PY, PWD, PHT, "motion", PXC[3])
    d.grid(["Pump", "Swing", "Density", "Volume"], ["PUMP", "SWING", "DENSITY", "VOLUME"], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    return std_page("FX", 1, 1, "MASTER FX", [a, b, c, d],
                    [["Delay Mix", "Delay Time", "Delay Feedback", "Chorus"], ["Reverb Mix", "Reverb Size", "Chorus", "Wobble"],
                     ["Drive", "Crush", "Lofi", "Wobble"], ["Pump", "Swing", "Density", "Volume"]], 4,
                    "pump ducks the synths on every beat (drums stay put)  ·  wobble = warped tape  ·  crush = bit + sample-rate reduction")

def tab_setup():
    a = Panel(COLS4[0], PY, PWD, PHT, "genre", PXC[2])
    a.grid(["Genre", "Visual", None, None], ["GENRE", "VISUAL", "", ""], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    a.toggle(14, 160, PWD - 28, 48, "Roll", "ROLL", PXC[1])
    a.toggle(14, 220, PWD - 28, 48, "Mutate", "MUTATE", PXC[1])
    b = Panel(COLS4[1], PY, PWD, PHT, "play", PXC[3])
    b.grid(["Run", "Pads", None, None], ["RUN", "PADS", "", ""], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    b.toggle(14, 160, 134, 48, "Play", "PLAY", PXC[4]); b.toggle(158, 160, 134, 48, "Latch", "LATCH", PXC[3])
    b.toggle(14, 220, 278, 48, "Lock Key", "LOCK KEY", PXC[3])
    c = Panel(COLS4[2], PY, PWD, PHT, "key", PXC[4])
    c.grid(["Key Shift", "Density", None, None], ["KEY SHIFT", "DENSITY", "", ""], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    for i, ln in enumerate(["run always: plays as soon as you roll", "run transport: follows the MPC", "run pad hold: plays while a pad is held",
                            "pads: the held pad sets the key", "latch: the key stays after release"]):
        c.add(text("n%d" % i, R(14, 160 + i * 22, PWD - 28, 18), ln, 11, DIM, "left verticallyCentred", fnt="Titillium Web"))
    d = Panel(COLS4[3], PY, PWD, PHT, "output", PXC[5])
    d.grid(["Volume", "Drums Level", None, None], ["VOLUME", "DRUMS", "", ""], cols=2, x0=(PWD - 2 * BIG[0]) // 2, y0=14)
    d.toggle(14, 160, PWD - 28, 48, "Drums On", "DRUMS ON", PXC[5])
    return std_page("SETUP", 2, 0, "SETUP", [a, b, c, d],
                    [["Genre", "Visual", "Roll", "Mutate"], ["Run", "Pads", "Play", "Latch"], ["Key Shift", "Density", "Lock Key", "Swing"], ["Volume", "Drums Level", "Drums On", "Pump"]], 5,
                    "genres: hyperpop  botanica  rnb  nu disco  future bass  trap  digicore  synthwave  slushwave  nuwave  future rnb  (any = surprise)")

# ================================================================ main
def main():
    for K in (66, 44):
        save(knob_bg(K), "knob_bg_%d.png" % K); save(knob_fg(K), "knob_fg_%d.png" % K)
    for c in range(1, 6): save(cell_img(c), "px_%d.png" % c); save(cell_img(c, True, MC), "px_%ds.png" % c)
    save(roll_button(False), "roll_off.png"); save(roll_button(True), "roll_on.png")
    save(roll_button(False, 150), "roll_off_150.png"); save(roll_button(True, 150), "roll_on_150.png")
    DEFS["knob overlay"] = overlay_knob()
    tabs, qmaps = [], []
    for t, q in [tab_main(), tab_parts(), tab_sends(), tab_fx(), tab_setup()]:
        tabs.append(t); qmaps.append(q)
    for (w, h, col) in sorted(PILLS):
        save(pill(True, w, h, col), "pill_%d_%d_%02x%02x%02x_on.png" % (w, h, col[0], col[1], col[2])); save(pill(False, w, h, col), "pill_%d_%d_off.png" % (w, h))
    repl = []
    for p in PARAMS:
        if p["name"].startswith("Px "): continue
        if p["kind"] == "bool": repl.append(O(("key", "Parameter %d" % p["index"]), ("value", ["Off", "On"])))
        elif p["choices"]: repl.append(O(("key", "Parameter %d" % p["index"]), ("value", p["choices"])))
    defs = [O(("key", k), ("value", v)) for k, v in DEFS.items()]
    tui = O(("pageData", O(("version", 1), ("componentDefinitions", O(("version", 2), ("importFiles", []), ("localComponentDefinitions", defs))),
                           ("replacementStrings", repl), ("info", O(("version", 1), ("type", "CompleteDescription"))), ("tabs", tabs))))
    open(os.path.join(OUT, "TUI.json"), "w").write(cdumps(tui) + "\n")
    prog = ["Roll", "Genre", "Density", "Volume", "Lead Level", "Chords Level", "Bass Level", "Texture Level",
            "Drums Level", "Key Shift", "Delay Mix", "Reverb Mix", "Pump", "Wobble", "Crush", "Mutate"]
    ql = O(("version", 4), ("info", O(("version", 1), ("type", "CompleteDescription"))), ("Screen Mode Q-Links", O(("version", 4), ("map", qmaps))),
           ("Program Mode Q-Links", O(*[("Q-Link %d" % (n + 1), IDX[prog[n]]) for n in range(16)])))
    open(os.path.join(OUT, "Q-Links.json"), "w").write(dumps(ql) + "\n")
    print("skin written:", len(tabs), "tabs,", len(DEFS), "components")

if __name__ == "__main__":
    main()

"""Writes the placement of the carrier board: hardware/carrier/carrier.kicad_pcb.

Run with KiCad's own Python (it needs the pcbnew module):

    "C:/Program Files/KiCad/10.0/bin/python.exe" hardware/carrier/make_carrier_pcb.py

It takes the parts and nets from make_carrier.py, places every footprint from
the table below, assigns the nets to the pads, draws the outline, ground
planes on both sides and the antenna keep-out, and labels the silkscreen:
one label per part (reference plus function, such as "J16 SHUNT"), and pin
names beside every JST port. Labels are placed by a search that keeps them
off pads, other silkscreen, other parts' courtyards and the board edge.

Add --ato for the variant with standard (ATO) blade fuse holders; it writes
carrier_ato.kicad_pcb (run make_carrier.py --ato first for its schematic).

Routing is done by route_carrier.py afterwards. This script overwrites
carrier.kicad_pcb, routes included: once you change anything by hand in
KiCad, stop running it and use Tools > Update PCB from Schematic instead.
"""
import math
import os
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_carrier as mc  # noqa: E402

STD = r"C:\Program Files\KiCad\10.0\share\kicad\footprints"
W, H = 140.0, 105.0
# Where the board's top left corner sits on the page, clear of the page border.
OX, OY = 40.0, 40.0

# ref: (x, y, rotation in degrees): where the top left corner of the
# footprint's courtyard goes, after rotating it, measured from the board's
# top left corner. XT30s at 90 degrees open towards the left edge.
PLACE = {
    # ---- 12 V in and protection, top left
    "J1": (0.0, 10.0, 90),
    "D1": (19.0, 2.0, 0),
    "D2": (19.0, 10.5, 0),
    "C1": (34.5, 11.0, 0),
    "TP1": (44.0, 2.0, 0),
    # ---- buck: fuse and leads along the bottom edge, 5 V parts under the DevKit
    "F5": (19.0, 96.5, 0),
    "W1": (48.0, 94.0, 0),
    "W2": (63.5, 94.0, 0),
    "D3": (52.0, 55.0, 0),
    "C2": (72.0, 55.0, 0),
    "U4": (52.0, 62.0, 0),
    "TP2": (60.0, 63.0, 0),
    "TP3": (64.5, 63.0, 0),
    "TP4": (69.0, 63.0, 0),
    # ---- logic: DevKit antenna over the top edge, TCA9548A, INA226
    "U1": (50.0, -2.0, 0),
    "U2": (83.0, 2.0, 0),
    "U3": (83.0, 37.0, 0),
    # ---- pull-ups, analog inputs, solder jumper
    "R1": (83.0, 64.0, 0),
    "R6": (83.0, 68.5, 0),
    "R7": (83.0, 73.0, 0),
    "R2": (83.0, 77.5, 0),
    "R3": (97.5, 64.0, 0),
    "R4": (97.5, 68.5, 0),
    "R5": (97.5, 73.0, 0),
    "JP1": (97.5, 77.5, 0),
    # ---- ports
    "J21": (113.0, 37.0, 270),
    "J20": (113.0, 59.0, 270),
    "J16": (79.0, 96.0, 0),
    "J17": (91.0, 96.0, 0),
    "J18": (103.0, 96.0, 0),
    "J19": (115.0, 96.0, 0),
    # ---- mounting holes
    "H1": (0.5, 0.5, 0),
    "H2": (0.5, 97.5, 0),
    "H3": (110.0, 0.5, 0),
    "H4": (132.5, 97.5, 0),
}
# Fan outputs: XT30 to the left edge, fuse beside it, PWM header after.
# The ATO holder is 4.5 mm wider than the mini one: the header moves along.
FUSE_X, XH_X = (18.5, 40.6) if mc.NAME == "carrier_ato" else (19.0, 37.5)
for i, top in enumerate([28.0, 45.5, 63.0, 80.5]):
    PLACE[f"J{i + 2}"] = (0.0, top, 90)
    PLACE[f"F{i + 1}"] = (FUSE_X, top + 3.5, 0)
    PLACE[f"J{i + 6}"] = (XH_X, top + 3.8, 0)
PLACE["F5"] = (FUSE_X, 96.5, 0)
# Sensor ports down the right edge.
for i in range(6):
    PLACE[f"J{10 + i}"] = (132.0, 2.0 + i * 15.5, 270)

# Silkscreen labels. ref: (text, sides to try in order). Parts not listed get
# their reference on any free side. "in" means inside the part's own outline.
LABEL = {
    "J1": ("J1 12V IN", "tb"),
    "D1": ("D1", "rb"), "D2": ("D2", "b"),
    "J2": ("J2 FAN L", "tb"), "J3": ("J3 FAN R", "tb"),
    "J4": ("J4 FAN MIX", "tb"), "J5": ("J5 FAN SPARE", "tb"),
    "F1": ("F1 3A", "tb"), "F2": ("F2 3A", "tb"), "F3": ("F3 3A", "tb"),
    "F4": ("F4 3A", "tb"), "F5": ("F5 2A", "tr"),
    "J6": ("J6 PWM L", "t"), "J7": ("J7 PWM R", "t"),
    "J8": ("J8 PWM MIX", "t"), "J9": ("J9 PWM SPARE", "t"),
    "W1": ("W1 BUCK IN", "t"), "W2": ("W2 BUCK 5V OUT", "t"),
    "U1": ("U1 ESP32 DEVKIT", "i"), "U2": ("U2 TCA9548A", "i"), "U3": ("U3 INA226", "i"),
    "U4": ("U4 7805-TYPE REG (OPTION)", "rb"),
    "J10": ("J10 S0 OUTSIDE", "L"), "J11": ("J11 S1 KILN", "L"),
    "J12": ("J12 S2 HOTBOX", "L"), "J13": ("J13 S3 SPARE", "L"),
    "J14": ("J14 S4 SPARE", "L"), "J15": ("J15 I2C2", "L"),
    "J16": ("J16 SHUNT", "t"), "J17": ("J17 DHT22", "t"),
    "J18": ("J18 IO23", "t"), "J19": ("J19 BUTTON", "t"),
    "J20": ("J20 ANALOG", "R"), "J21": ("J21 EXPANSION", "R"),
    "TP1": ("+12V", "brt"), "TP2": ("+5V", "b"), "TP3": ("3V3", "b"), "TP4": ("GND", "b"),
    "JP1": ("JP1 VBS=IN-", "r"),
    "H1": (None, ""), "H2": (None, ""), "H3": (None, ""), "H4": (None, ""),
}
# Pin names beside the JST ports: ref: (side, names by pad number).
SENSOR_PINS = ["3V3", "GND", "SCL", "SDA"]
PINS = {f"J{i}": ("t", ["PWM", "GND"]) for i in range(6, 10)}
PINS.update({f"J{i}": ("l", SENSOR_PINS) for i in range(10, 16)})
PINS.update({
    "J16": ("t", ["VBS", "IN+", "IN-"]),
    "J17": ("t", ["3V3", "DAT", "GND"]),
    "J18": ("t", ["3V3", "IO23", "GND"]),
    "J19": ("t", ["3V3", "IO33", "GND"]),
    "J20": ("l", ["3V3", "A34", "A35", "GND"]),
    "J21": ("l", ["3V3", "IO16", "IO17", "IO18", "IO19", "GND"]),
})
TITLE = ["KILN CARRIER v0.1", "2026-11  " + ("ATO" if mc.NAME == "carrier_ato" else "MINI") + " FUSES"]
TITLE_AT = (100.0, 86.0)  # centre of the title block, board coordinates

LABEL_MM, PIN_MM = 1.0, 0.8
SILK_GAP = 0.2     # between a label and any silk line or other label
PAD_GAP = 0.25     # between a label and copper
EDGE_GAP = 0.6     # between a label and the board edge


def mm(v):
    return pcbnew.FromMM(v)


def to_mm(v):
    return pcbnew.ToMM(v)


def box_mm(bb):
    return (to_mm(bb.GetLeft()), to_mm(bb.GetTop()), to_mm(bb.GetRight()), to_mm(bb.GetBottom()))


def grow(b, d):
    return (b[0] - d, b[1] - d, b[2] + d, b[3] + d)


def overlap(a, b):
    return a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]


def union(a, b):
    return (min(a[0], b[0]), min(a[1], b[1]), max(a[2], b[2]), max(a[3], b[3]))


def seg_box_dist(p, q, b):
    """Distance from segment pq to box b (0 if they touch)."""
    def inside(pt):
        return b[0] <= pt[0] <= b[2] and b[1] <= pt[1] <= b[3]

    if inside(p) or inside(q):
        return 0.0
    corners = [(b[0], b[1]), (b[2], b[1]), (b[2], b[3]), (b[0], b[3])]
    edges = list(zip(corners, corners[1:] + corners[:1]))

    def cross(o, a, c):
        return (a[0] - o[0]) * (c[1] - o[1]) - (a[1] - o[1]) * (c[0] - o[0])

    def hits(a, c, d, e):
        return cross(a, c, d) * cross(a, c, e) < 0 and cross(d, e, a) * cross(d, e, c) < 0

    if any(hits(p, q, e0, e1) for e0, e1 in edges):
        return 0.0

    def pt_seg(pt, a, c):
        dx, dy = c[0] - a[0], c[1] - a[1]
        L = dx * dx + dy * dy
        t = 0 if L == 0 else max(0, min(1, ((pt[0] - a[0]) * dx + (pt[1] - a[1]) * dy) / L))
        return math.hypot(pt[0] - a[0] - t * dx, pt[1] - a[1] - t * dy)

    return min([pt_seg(c, p, q) for c in corners] + [pt_seg(p, e0, e1) for e0, e1 in edges]
               + [pt_seg(q, e0, e1) for e0, e1 in edges])


class Obstacles:
    """Everything a silkscreen label must stay clear of."""

    def __init__(self, board):
        self.pads, self.segs, self.rings, self.boxes, self.courts = [], [], [], [], {}
        for m in board.GetFootprints():
            ref = m.GetReference()
            cy = m.GetCourtyard(pcbnew.F_CrtYd)
            self.courts[ref] = box_mm(cy.BBox() if cy.OutlineCount() else m.GetBoundingBox(False))
            for p in m.Pads():
                self.pads.append(grow(box_mm(p.GetBoundingBox()), PAD_GAP))
            for g in m.GraphicalItems():
                if g.GetLayer() != pcbnew.F_SilkS:
                    continue
                if isinstance(g, pcbnew.PCB_TEXT):
                    if g.IsVisible():
                        self.boxes.append(grow(box_mm(g.GetBoundingBox()), SILK_GAP))
                    continue
                self.add_shape(g)
        self.labels = []

    def add_shape(self, g):
        w = to_mm(g.GetWidth()) / 2 + SILK_GAP
        st = g.GetShape()
        s, e = g.GetStart(), g.GetEnd()
        if st == pcbnew.SHAPE_T_SEGMENT:
            self.segs.append(((to_mm(s.x), to_mm(s.y)), (to_mm(e.x), to_mm(e.y)), w))
        elif st == pcbnew.SHAPE_T_RECT and not g.IsSolidFill():
            x0, y0, x1, y1 = to_mm(s.x), to_mm(s.y), to_mm(e.x), to_mm(e.y)
            c = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
            for a, b in zip(c, c[1:] + c[:1]):
                self.segs.append((a, b, w))
        elif st in (pcbnew.SHAPE_T_CIRCLE, pcbnew.SHAPE_T_ARC) and not g.IsSolidFill():
            c = g.GetCenter()
            self.rings.append(((to_mm(c.x), to_mm(c.y)), to_mm(g.GetRadius()), w))
        else:
            self.boxes.append(grow(box_mm(g.GetBoundingBox()), SILK_GAP))

    def free(self, b, own, strict):
        if not (OX + EDGE_GAP <= b[0] and b[2] <= OX + W - EDGE_GAP
                and OY + EDGE_GAP <= b[1] and b[3] <= OY + H - EDGE_GAP):
            return False
        if any(overlap(b, p) for p in self.pads):
            return False
        if any(overlap(b, o) for o in self.boxes + self.labels):
            return False
        if any(seg_box_dist(p, q, b) < w for p, q, w in self.segs):
            return False
        for (cx, cy), r, w in self.rings:
            near = math.hypot(max(b[0] - cx, 0, cx - b[2]), max(b[1] - cy, 0, cy - b[3]))
            far = max(math.hypot(x - cx, y - cy) for x in (b[0], b[2]) for y in (b[1], b[3]))
            if near <= r + w and far >= r - w:
                return False
        if strict and any(overlap(b, c) for ref, c in self.courts.items() if ref != own):
            return False
        return True


def make_text(m, text, size, angle=0, h=pcbnew.GR_TEXT_H_ALIGN_CENTER):
    t = pcbnew.PCB_TEXT(m)
    t.SetText(text)
    t.SetLayer(pcbnew.F_SilkS)
    t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
    t.SetTextThickness(mm(size * 0.15))
    t.SetTextAngleDegrees(angle)
    t.SetKeepUpright(False)
    t.SetHorizJustify(h)
    t.SetVertJustify(pcbnew.GR_TEXT_V_ALIGN_CENTER)
    return t


def text_box(t, x, y):
    t.SetPosition(pcbnew.VECTOR2I(mm(x), mm(y)))
    return box_mm(t.GetBoundingBox())


def place_label(obs, m, text, sides, around):
    """Puts one label on the first free spot on the given sides of `around`."""
    ref = m.GetReference()
    for strict in (True, False):
        for side in sides:
            vertical = side in "LR"
            t = make_text(m, text, LABEL_MM, 90 if vertical else 0)
            b0 = text_box(t, 0, 0)
            tw, th = b0[2] - b0[0], b0[3] - b0[1]
            x0, y0, x1, y1 = around
            cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
            spots = []
            for g in (0.3, 0.8, 1.5, 2.5):
                if side == "t":
                    spots += [(cx + d, y0 - g - th / 2) for d in slide((x1 - x0 + tw) / 2)]
                elif side == "b":
                    spots += [(cx + d, y1 + g + th / 2) for d in slide((x1 - x0 + tw) / 2)]
                elif side in "lL":
                    spots += [(x0 - g - tw / 2, cy + d) for d in slide((y1 - y0 + th) / 2)]
                elif side in "rR":
                    spots += [(x1 + g + tw / 2, cy + d) for d in slide((y1 - y0 + th) / 2)]
            if side == "i":
                spots = [(cx + dx, cy + dy) for dy in slide((y1 - y0) / 2) for dx in slide((x1 - x0) / 4)]
            for x, y in spots:
                b = grow(text_box(t, x, y), 0.05)
                if obs.free(b, ref, strict):
                    m.Add(t)
                    obs.labels.append(grow(b, SILK_GAP))
                    return None
    return f"no room for the label of {ref}"


def slide(limit, step=0.5):
    out, d = [0.0], step
    while d <= limit:
        out += [-d, d]
        d += step
    return out


def place_pins(obs, m, side, names):
    """Pin names beside each pad, perpendicular to the row of pins."""
    cy = obs.courts[m.GetReference()]
    pads = {p.GetNumber(): p.GetPosition() for p in m.Pads()}
    area = cy
    problems = []
    for num, name in enumerate(names, start=1):
        pos = pads[str(num)]
        x, y = to_mm(pos.x), to_mm(pos.y)
        if side == "t":
            t = make_text(m, name, PIN_MM, 90, pcbnew.GR_TEXT_H_ALIGN_LEFT)
            at = (x, cy[1] - 0.3)
        elif side == "b":
            t = make_text(m, name, PIN_MM, 90, pcbnew.GR_TEXT_H_ALIGN_RIGHT)
            at = (x, cy[3] + 0.3)
        elif side == "l":
            t = make_text(m, name, PIN_MM, 0, pcbnew.GR_TEXT_H_ALIGN_RIGHT)
            at = (cy[0] - 0.3, y)
        else:
            t = make_text(m, name, PIN_MM, 0, pcbnew.GR_TEXT_H_ALIGN_LEFT)
            at = (cy[2] + 0.3, y)
        b = grow(text_box(t, *at), 0.05)
        if not obs.free(b, m.GetReference(), False):
            problems.append(f"pin name {name} of {m.GetReference()} collides")
        m.Add(t)
        obs.labels.append(grow(b, 0.1))
        area = union(area, b)
    return area, problems


def load(fp):
    lib, name = fp.split(":")
    path = os.path.join(HERE, "carrier.pretty") if lib == "carrier" else os.path.join(STD, lib + ".pretty")
    m = pcbnew.FootprintLoad(path, name)
    if m is None:
        raise SystemExit(f"footprint {fp} not found")
    return m


def courtyard(m):
    cy = m.GetCourtyard(pcbnew.F_CrtYd)
    return cy.BBox() if cy.OutlineCount() else m.GetBoundingBox(False)


def add_zone(board, net, layer, corners, rule_area=False):
    z = pcbnew.ZONE(board)
    if rule_area:
        z.SetIsRuleArea(True)
        z.SetDoNotAllowTracks(True)
        z.SetDoNotAllowVias(True)
        z.SetDoNotAllowZoneFills(True)
        z.SetDoNotAllowPads(True)
        z.SetDoNotAllowFootprints(False)
        z.SetLayerSet(pcbnew.LSET.AllCuMask())
    else:
        z.SetLayer(layer)
        z.SetNet(net)
        z.SetLocalClearance(mm(0.4))
        z.SetMinThickness(mm(0.3))
        z.SetThermalReliefGap(mm(0.4))
        z.SetThermalReliefSpokeWidth(mm(0.6))
    o = z.Outline()
    o.NewOutline()
    for x, y in corners:
        o.Append(mm(OX + x), mm(OY + y))
    board.Add(z)
    return z


# Net classes, written into carrier.kicad_pro by write_netclasses(). KiCad
# keeps them in the project file and saves its own copy over them if the
# project was open in KiCad when they changed, so they live here.
# (name, clearance, track, via diameter, via drill, net name patterns)
NETCLASSES = [
    ("Default", 0.2, 0.3, 0.8, 0.4, []),
    ("Power12", 0.4, 2.0, 1.2, 0.6, ["/+12V*"]),
    ("Power5", 0.3, 1.0, 1.0, 0.5, ["/BUCK_IN", "/5V_BUCK", "/+5V"]),
    ("Ground", 0.25, 1.0, 1.0, 0.5, ["/GND"]),
]


def write_netclasses():
    import json
    path = os.path.join(HERE, mc.NAME + ".kicad_pro")
    pro = json.load(open(path, encoding="utf-8"))
    ns = pro.setdefault("net_settings", {})
    old = {c["name"]: c for c in ns.get("classes", [])}
    classes, patterns = [], []
    for prio, (name, clearance, track, via_d, via_drill, pats) in enumerate(NETCLASSES):
        c = dict(old.get(name, {}))
        c.update(name=name, clearance=clearance, track_width=track, via_diameter=via_d, via_drill=via_drill,
                 priority=2147483647 if name == "Default" else prio)
        classes.append(c)
        patterns += [{"netclass": name, "pattern": p} for p in pats]
    ns["classes"] = classes
    ns["netclass_patterns"] = patterns
    json.dump(pro, open(path, "w", encoding="utf-8"), indent=2)
    with open(os.path.join(HERE, mc.NAME + ".kicad_dru"), "w", encoding="utf-8") as f:
        f.write(DRU)


# Custom design rules, written beside the project as <name>.kicad_dru.
DRU = """(version 1)

# Every ground pad is joined by a routed ground track (route_carrier.py routes
# ground as tracks), so a plane needs no spokes into a pad where tracks crowd
# them out: the pad is still connected, and by the plane on the other side.
(rule "ground spokes"
  (condition "A.NetName == '/GND'")
  (constraint min_resolved_spokes 0))
"""


def main():
    write_netclasses()
    board = pcbnew.BOARD()
    # Nets, their names and the symbol links come from KiCad's own netlist of
    # the schematic, so the board passes DRC's schematic parity check.
    sch_nets, uuids = mc.read_netlist()
    nets, pad_net = {}, {}
    for name, nodes in sch_nets.items():
        n = pcbnew.NETINFO_ITEM(board, name)
        board.Add(n)
        nets[name.lstrip("/")] = n
        for node in nodes:
            pad_net[node] = n

    missing = [r for r in mc.P if r not in PLACE]
    if missing:
        raise SystemExit(f"no position for {missing}")

    for ref, (typ, value, fp, pin_nets, dnp, group) in mc.P.items():
        m = load(fp)
        lib, name = fp.split(":")
        m.SetFPID(pcbnew.LIB_ID(lib, name))
        m.SetPath(pcbnew.KIID_PATH("/" + uuids[ref]))
        m.SetExcludedFromBOM(False)
        m.SetReference(ref)
        m.SetValue(value)
        x, y, rot = PLACE[ref]
        m.SetOrientationDegrees(rot)
        m.SetPosition(pcbnew.VECTOR2I(0, 0))
        bb = courtyard(m)
        m.SetPosition(pcbnew.VECTOR2I(mm(OX + x) - bb.GetLeft(), mm(OY + y) - bb.GetTop()))
        if dnp:
            m.SetDNP(True)
        # The reference and value fields are not printed: each part gets one
        # placed label instead. The value stays on the fab layer for reference.
        m.Reference().SetVisible(False)
        m.Value().SetVisible(False)
        for p in m.Pads():
            if (ref, p.GetNumber()) in pad_net:
                p.SetNet(pad_net[(ref, p.GetNumber())])
        board.Add(m)

    # Outline.
    corners = [(0, 0), (W, 0), (W, H), (0, H)]
    for a, b in zip(corners, corners[1:] + corners[:1]):
        seg = pcbnew.PCB_SHAPE(board)
        seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
        seg.SetStart(pcbnew.VECTOR2I(mm(OX + a[0]), mm(OY + a[1])))
        seg.SetEnd(pcbnew.VECTOR2I(mm(OX + b[0]), mm(OY + b[1])))
        seg.SetLayer(pcbnew.Edge_Cuts)
        seg.SetWidth(mm(0.1))
        board.Add(seg)

    # Ground planes on both sides, and no copper under the antenna.
    inner = [(0.5, 0.5), (W - 0.5, 0.5), (W - 0.5, H - 0.5), (0.5, H - 0.5)]
    add_zone(board, nets["GND"], pcbnew.B_Cu, inner)
    add_zone(board, nets["GND"], pcbnew.F_Cu, inner)
    pad1 = next(p for p in board.FindFootprintByReference("U1").Pads() if p.GetNumber() == "1").GetPosition()
    ux, uy = to_mm(pad1.x) - OX, to_mm(pad1.y) - OY
    add_zone(board, None, None, [(ux - 3, 0), (ux + 28.4, 0), (ux + 28.4, uy - 3.2), (ux - 3, uy - 3.2)],
             rule_area=True)

    ds = board.GetDesignSettings()
    ds.SetCopperLayerCount(2)
    ds.SetAuxOrigin(pcbnew.VECTOR2I(mm(OX), mm(OY)))
    ds.SetGridOrigin(pcbnew.VECTOR2I(mm(OX), mm(OY)))

    # Silkscreen: pin names first, then the labels, the most crowded first.
    obs = Obstacles(board)
    for t in TITLE_TEXTS(board):
        obs.labels.append(grow(box_mm(t.GetBoundingBox()), SILK_GAP))
    problems = []
    areas = {}
    for ref, (side, names) in PINS.items():
        m = board.FindFootprintByReference(ref)
        areas[ref], p = place_pins(obs, m, side, names)
        problems += p
    order = sorted(mc.P, key=lambda r: (0 if r in PINS else 1 if r in LABEL else 2, r))
    for ref in order:
        text, sides = LABEL.get(ref, (ref, "tbrli"))
        if not text:
            continue
        m = board.FindFootprintByReference(ref)
        p = place_label(obs, m, text, sides, areas.get(ref, obs.courts[ref]))
        if p:
            problems.append(p)

    out = os.path.join(HERE, mc.NAME + ".kicad_pcb")
    pcbnew.SaveBoard(out, board)

    # Overlap report from the courtyards.
    boxes = [(r, *c) for r, c in obs.courts.items()]
    for i, a in enumerate(boxes):
        if a[1] < OX - 3 or a[2] < OY - 12 or a[3] > OX + W + 1 or a[4] > OY + H + 1:
            problems.append(f"{a[0]} sticks out of the board: {[round(v - o, 1) for v, o in zip(a[1:], (OX, OY, OX, OY))]}")
        for b in boxes[i + 1:]:
            if overlap(a[1:], b[1:]):
                problems.append(f"{a[0]} overlaps {b[0]}")
    for p in problems:
        print("  " + p)
    print(f"wrote {out}: {len(boxes)} footprints, {len(problems)} problems")


def TITLE_TEXTS(board):
    out = []
    for i, line in enumerate(TITLE):
        t = pcbnew.PCB_TEXT(board)
        t.SetText(line)
        t.SetLayer(pcbnew.F_SilkS)
        size = 1.5 if i == 0 else 1.0
        t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
        t.SetTextThickness(mm(size * 0.15))
        t.SetPosition(pcbnew.VECTOR2I(mm(OX + TITLE_AT[0]), mm(OY + TITLE_AT[1] + i * 2.2)))
        board.Add(t)
        out.append(t)
    return out


if __name__ == "__main__":
    main()

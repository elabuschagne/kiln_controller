"""Draws the hole-by-hole layout of the proto boards and checks each against the
schematic's nets.

Holes are named by column letter and row number, seen from the parts side
(rows counted from the top edge). Each plated hole joins only its own pads, so
every connection is one of:
  rail    bare wire along a row or column of pads (underside)
  bridge  solder between neighbouring pads (underside)
  wire    insulated wire, soldered only at its two ends (underside; may cross rails)

Run:  python hardware/make_boards.py
Writes hardware/board_<x>.png (top and underside) and board_<x>.md (checklist)
for each board, after checking every connection against kiln.kicad_sch.
"""
import importlib.util
import os

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWX"

COLOURS = {"3V3": (210, 40, 40), "GND": (40, 40, 40), "SCL": (215, 170, 0), "SDA": (40, 110, 220),
           "SCL2": (200, 120, 0), "SDA2": (0, 150, 170), "DHT": (130, 60, 200), "IO23": (120, 120, 120),
           "PWM_MIX": (0, 150, 60), "PWM_R": (230, 100, 160), "PWM_L": (150, 90, 40),
           "CH0": (0, 140, 200), "CH1": (180, 0, 160), "CH2": (0, 160, 100), "VBS": (230, 90, 0),
           "IN+": (200, 0, 60), "IN-": (90, 0, 200)}


class Board:
    def __init__(self, key, title, cols, rows):
        self.key, self.title = key, title
        self.cols, self.rows = LETTERS[:cols], rows
        self.pins = {}       # (ref, pin number) -> pad
        self.labels = {}     # (ref, pin number) -> name
        self.headers = {}    # ref -> (pads, names, entry note)
        self.modules = []    # (label, (c1, r1, c2, r2) in holes, strips [(first pad, last pad)])
        self.work = []       # (kind, net, pads, note)
        self.internal = []   # pins joined inside a module
        self.notes = []

    def pad(self, name):
        return self.cols.index(name[0]), int(name[1:])

    def name(self, c, r):
        return f"{self.cols[c]}{r}"

    def line(self, first, n, direction):
        c, r = self.pad(first)
        return [self.name(c + i, r) if direction == "row" else self.name(c, r + i) for i in range(n)]

    def add_pins(self, ref, pads, names, start=1):
        for i, (p, n) in enumerate(zip(pads, names)):
            self.pins[(ref, str(start + i))] = p
            self.labels[(ref, str(start + i))] = n

    def header(self, ref, first, names, direction, note):
        pads = self.line(first, len(names), direction)
        self.add_pins(ref, pads, names)
        self.headers[ref] = (pads, names, note)

    def rail(self, net, a, b, note):
        (c1, r1), (c2, r2) = self.pad(a), self.pad(b)
        if r1 == r2:
            pads = [self.name(c, r1) for c in range(min(c1, c2), max(c1, c2) + 1)]
        else:
            assert c1 == c2
            pads = [self.name(c1, r) for r in range(min(r1, r2), max(r1, r2) + 1)]
        self.work.append(("rail", net, pads, note))

    def bridge(self, net, pads, note):
        for a, b in zip(pads, pads[1:]):
            (c1, r1), (c2, r2) = self.pad(a), self.pad(b)
            assert abs(c1 - c2) + abs(r1 - r2) == 1, f"bridge {a}-{b} is not between neighbours"
        self.work.append(("bridge", net, pads, note))

    def wire(self, net, a, b, note):
        self.work.append(("wire", net, [a, b], note))

    # ---------------------------------------------------------------- check
    def check(self, sheet, m):
        parent = {}

        def find(x):
            parent.setdefault(x, x)
            while parent[x] != x:
                parent[x] = parent[parent[x]]
                x = parent[x]
            return x

        for _, _, pads, _ in self.work:
            for p in pads:
                c, r = self.pad(p)
                assert 0 <= c < len(self.cols) and 1 <= r <= self.rows, f"{p} is off the board"
                find(p)
            for a, b in zip(pads, pads[1:]):
                parent[find(a)] = find(b)
        for a, b in self.internal:
            parent[find(self.pins[a])] = find(self.pins[b])
        seen = {}
        for k, p in self.pins.items():
            assert p not in seen, f"{k} and {seen[p]} on the same pad {p}"
            seen[p] = k

        refs = {r for r, _ in self.pins}
        problems, groups = [], {}
        netted = set()
        for tag, members in sheet.expect:
            mine = [(r, m.Sheet._num(sheet.parts[r][0], p)) for r, p in members if r in refs]
            netted |= set(mine)
            if len(mine) < 2:
                continue
            g = {find(self.pins[k]) for k in mine}
            if len(g) != 1:
                problems.append(f"{tag}: {mine} not all joined")
                continue
            g = g.pop()
            if g in groups:
                problems.append(f"{tag} shorted to {groups[g]}")
            groups[g] = tag
        for k, p in self.pins.items():
            if k not in netted and find(p) in groups:
                problems.append(f"{k} ({self.labels[k]}) on {p} is joined to {groups[find(p)]}")
        return problems, len(groups)

    # ---------------------------------------------------------------- drawing
    S, M = 30, 60

    def xy(self, c, r, mirror, ox):
        col = (len(self.cols) - 1 - c) if mirror else c
        return ox + self.M + col * self.S, self.M + 30 + (r - 1) * self.S

    def draw(self):
        S, M = self.S, self.M
        f = ImageFont.truetype("arial.ttf", 13)
        small = ImageFont.truetype("arial.ttf", 10)
        big = ImageFont.truetype("arial.ttf", 20)

        def ctext(d, x, y, t, font, fill):
            d.text((x - d.textlength(t, font=font) / 2, y), t, fill=fill, font=font)

        pw = M * 2 + len(self.cols) * S + 40
        img = Image.new("RGB", (pw * 2, M * 2 + self.rows * S + 230), (255, 255, 255))
        d = ImageDraw.Draw(img)
        used = {p for _, _, pads, _ in self.work for p in pads}
        for ox, mirror in ((0, False), (pw, True)):
            d.text((ox + M, 18), "UNDERSIDE (as you solder: flipped left to right)" if mirror else "TOP (parts side)",
                   fill=(0, 0, 0), font=big)
            w, h = len(self.cols) * S, self.rows * S
            d.rectangle([ox + M - S // 2 - 6, M + 30 - S // 2 - 6, ox + M + w - S // 2 + 6, M + 30 + h - S // 2 + 6],
                        outline=(0, 120, 0), width=3, fill=(232, 245, 232))
            for c in range(len(self.cols)):
                x, _ = self.xy(c, 1, mirror, ox)
                ctext(d, x, M + 30 - S - 4, self.cols[c], f, (0, 90, 0))
            for r in range(1, self.rows + 1):
                _, y = self.xy(0, r, mirror, ox)
                d.text((ox + M - S - 8, y - 7), str(r), fill=(0, 90, 0), font=f)
                d.text((ox + M + w - 6, y - 7), str(r), fill=(0, 90, 0), font=f)
            for c in range(len(self.cols)):
                for r in range(1, self.rows + 1):
                    x, y = self.xy(c, r, mirror, ox)
                    d.ellipse([x - 7, y - 7, x + 7, y + 7], fill=(205, 170, 90), outline=(150, 120, 60))
                    d.ellipse([x - 3, y - 3, x + 3, y + 3], fill=(255, 255, 255))

            def box(c1, r1, c2, r2, **kw):
                a, b = self.xy(c1, r1, mirror, ox), self.xy(c2, r2, mirror, ox)
                d.rectangle([min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1])], **kw)

            for label, (c1, r1, c2, r2), strips, *extra in self.modules:
                if not mirror:
                    box(c1, r1, c2, r2, outline=(20, 20, 120), width=3)
                    a, b = self.xy(c1, r1, False, ox), self.xy(c2, r2, False, ox)
                    ctext(d, (a[0] + b[0]) / 2, (a[1] + b[1]) / 2 - 7, label, f, (20, 20, 120))
                    for note in extra:
                        (nc, nr), t = note
                        x, y = self.xy(nc, nr, False, ox)
                        d.text((x, y), t, fill=(20, 20, 120), font=small)
                for s1, s2 in strips:
                    (c1_, r1_), (c2_, r2_) = self.pad(s1), self.pad(s2)
                    box(c1_ - 0.45, r1_ - 0.45, c2_ + 0.45, r2_ + 0.45, outline=(20, 20, 20) if not mirror else (20, 20, 120),
                        width=2 if not mirror else 1)

            for ref, (pads, names, note) in self.headers.items():
                (c1, r1), (c2, r2) = self.pad(pads[0]), self.pad(pads[-1])
                horiz = r1 == r2
                if not mirror:
                    box(c1 - 0.8 if horiz else c1 - 0.55, r1 - 0.55 if horiz else r1 - 0.8,
                        c2 + 0.8 if horiz else c2 + 0.55, r2 + 0.55 if horiz else r2 + 0.8,
                        outline=(90, 90, 90), width=2, fill=(250, 250, 250))
                else:
                    box(c1 - 0.42, r1 - 0.42, c2 + 0.42, r2 + 0.42, outline=(0, 0, 0), width=2)
                for i, (p, n) in enumerate(zip(pads, names)):
                    x, y = self.xy(*self.pad(p), mirror, ox)
                    if not mirror:
                        if i == 0:
                            d.rectangle([x - 7, y - 7, x + 7, y + 7], outline=(0, 0, 0), width=2)
                        else:
                            d.ellipse([x - 6, y - 6, x + 6, y + 6], outline=(0, 0, 0), width=2)
                        if horiz:
                            ctext(d, x, y + 8, n, small, (0, 0, 0))
                        else:
                            d.text((x + 9, y - 6), n, fill=(0, 0, 0), font=small)
                    elif i == 0:
                        d.rectangle([x - 4, y - 4, x + 4, y + 4], outline=(0, 0, 0), width=2)
                x, y = self.xy(c1, r1, mirror, ox)
                if horiz:
                    d.text((x - 0.8 * S, y - 0.55 * S - 16), ref, fill=(0, 0, 0), font=f)
                else:
                    d.text((x - 8, y - 0.8 * S - 16), ref, fill=(0, 0, 0), font=f)

            if not mirror:
                for (ref, num), p in self.pins.items():
                    if ref not in self.headers:
                        x, y = self.xy(*self.pad(p), False, ox)
                        d.text((x + 8, y - 6), self.labels[(ref, num)], fill=(20, 20, 120), font=small)
                continue

            n = 0
            for kind, net, pads, note in self.work:
                col = COLOURS[net]
                ps = [self.xy(*self.pad(p), True, ox) for p in pads]
                if kind == "rail":
                    d.line([ps[0], ps[-1]], fill=col, width=6)
                elif kind == "bridge":
                    d.line(ps, fill=col, width=9)
                else:
                    n += 1
                    (x1, y1), (x2, y2) = ps
                    t = (0.3, 0.5, 0.7)[n % 3]
                    tx, ty = x1 + (x2 - x1) * t, y1 + (y2 - y1) * t
                    d.line([(x1, y1), (x2, y2)], fill=col, width=3)
                    for x, y in ps:
                        d.ellipse([x - 5, y - 5, x + 5, y + 5], fill=col)
                    d.ellipse([tx - 9, ty - 9, tx + 9, ty + 9], fill=(255, 255, 255), outline=col, width=2)
                    ctext(d, tx, ty - 7, str(n), f, (0, 0, 0))
            for (ref, num), p in self.pins.items():
                if ref not in self.headers and p in used:
                    x, y = self.xy(*self.pad(p), True, ox)
                    d.text((x + 7, y - 15), self.labels[(ref, num)], fill=(0, 0, 120), font=small)

        y = M + 40 + self.rows * S + 10
        x = M
        nets = []
        for _, net, _, _ in self.work:
            if net not in nets:
                nets.append(net)
        for net in nets:
            d.line([x, y + 8, x + 26, y + 8], fill=COLOURS[net], width=6)
            d.text((x + 32, y), net, fill=(0, 0, 0), font=f)
            x += 95
        lines = ["Thick bars: bare rails. Short fat bars: solder bridges. Numbered lines: insulated wire, soldered only "
                 "at its two ends (see the checklist).",
                 "Square pad = pin 1. XH pitch is 2.5 mm, near enough to the 2.54 mm holes."] + self.notes
        for i, t in enumerate(lines):
            d.text((M, y + 30 + i * 20), t, fill=(0, 0, 0), font=f)
        img.save(os.path.join(HERE, f"board_{self.key}.png"))

    def checklist(self, nets):
        lines = [f"# {self.title}", "",
                 f"Generated by `make_boards.py`, which checks it against `kiln.kicad_sch` ({nets} nets). "
                 f"Picture: `board_{self.key}.png`.", "",
                 f"Columns {self.cols[0]}-{self.cols[-1]}, rows 1-{self.rows} from the top edge, seen from the parts side. "
                 f"On the underside everything is mirrored left to right ({self.cols[0]} is on the right).", "",
                 "## 1. Parts (top)", ""]
        for label, _, strips, *_ in self.modules:
            where = " and ".join(f"{a}-{b}" for a, b in strips)
            lines.append(f"- {label}: female header strips at {where}.")
        for ref, (pads, names, note) in self.headers.items():
            lines.append(f"- {ref}: JST-XH {len(names)}-pin at {pads[0]}-{pads[-1]} ({', '.join(names)}); {note}.")
        lines += ["", "## 2. Rails and solder bridges (underside)", ""]
        for kind, net, pads, note in self.work:
            if kind == "rail":
                lines.append(f"- [ ] Rail {pads[0]}-{pads[-1]} ({net}): {note}")
            elif kind == "bridge":
                lines.append(f"- [ ] Bridge {'-'.join(pads)} ({net}): {note}")
        lines += ["", "## 3. Insulated wires (underside)", ""]
        n = 0
        for kind, net, pads, note in self.work:
            if kind == "wire":
                n += 1
                lines.append(f"- [ ] {n}. {pads[0]} to {pads[1]} ({net}): {note}")
        lines += ["", "## 4. Before plugging the modules in", "",
                  "- [ ] Meter: 3V3 to GND is open.",
                  "- [ ] Meter: each header pin to its neighbours; only the listed joins beep.",
                  "- [ ] Meter: every 3V3 pin to the 3V3 supply pin, every GND pin to GND.", ""]
        lines += [f"- {n}" for n in self.notes]
        open(os.path.join(HERE, f"board_{self.key}.md"), "w", encoding="utf-8").write("\n".join(lines) + "\n")


# ======================================================================== A
def board_a():
    b = Board("a", "Board A wiring (ESP32 board, 5 x 7 cm)", 24, 18)
    # ESP32 broadwise: its length across the board's 18 rows, antenna past the
    # top edge, USB-C at the bottom edge. Pin rows 10 holes apart in columns G
    # and Q; pin 1 of each row on row 1. U1 numbering as in the schematic: 1-15
    # down the EN side, 16-30 down the D23 side.
    left = ["EN", "VP", "VN", "D34", "D35", "D32", "D33", "D25", "D26", "D27", "D14", "D12", "D13", "GND", "VIN"]
    right = ["D23", "D22", "TX0", "RX0", "D21", "D19", "D18", "D5", "TX2", "RX2", "D4", "D2", "D15", "GND", "3V3"]
    b.add_pins("U1", b.line("G1", 15, "col"), left, 1)
    b.add_pins("U1", b.line("Q1", 15, "col"), right, 16)
    b.internal.append((("U1", "14"), ("U1", "29")))  # both GND pins are joined on the ESP32 board
    b.modules.append(("U1 ESP32 DevKit", (5.45, -2.6, 16.55, 17.4), [("G1", "G15"), ("Q1", "Q15")],
                      ((6.2, 0.2), "antenna past the top edge"), ((9.6, 16.6), "USB-C")))
    lt, rt = "plug latch towards the left edge", "plug latch towards the right edge"
    b.header("A3", "C5", ["PWM", "GND"], "col", lt)
    b.header("A2", "C8", ["PWM", "GND"], "col", lt)
    b.header("A1", "C11", ["PWM", "GND"], "col", lt)
    b.header("A7", "C14", ["3V3", "GND", "SCL", "SDA"], "col", lt)
    b.header("A5", "U1", ["3V3", "IO23", "GND"], "col", rt)
    b.header("A6", "U5", ["3V3", "GND", "SCL", "SDA"], "col", rt)
    b.header("A4", "U10", ["3V3", "DATA", "GND"], "col", rt)
    b.rail("GND", "D5", "D17", "GND rail down column D")
    b.rail("3V3", "S1", "S16", "3V3 rail down column S")
    b.rail("GND", "W1", "W14", "GND rail down column W")
    b.bridge("GND", ["C6", "D6"], "A3 GND")
    b.bridge("GND", ["C9", "D9"], "A2 GND")
    b.bridge("GND", ["C12", "D12"], "A1 GND")
    b.bridge("GND", ["C15", "D15"], "A7 GND")
    b.bridge("GND", ["G14", "F14", "E14", "D14"], "ESP32 GND (left) onto the GND rail")
    b.bridge("3V3", ["U1", "T1", "S1"], "A5 3V3")
    b.bridge("GND", ["U3", "V3", "W3"], "A5 GND")
    b.bridge("3V3", ["U5", "T5", "S5"], "A6 3V3")
    b.bridge("GND", ["U6", "V6", "W6"], "A6 GND")
    b.bridge("3V3", ["U10", "T10", "S10"], "A4 3V3")
    b.bridge("GND", ["U12", "V12", "W12"], "A4 GND")
    b.bridge("3V3", ["Q15", "R15", "S15"], "ESP32 3V3 onto the 3V3 rail")
    b.wire("PWM_MIX", "G6", "C5", "D32 to A3 pin 1")
    b.wire("PWM_R", "G8", "C8", "D25 to A2 pin 1 (along row 8)")
    b.wire("PWM_L", "G9", "C11", "D26 to A1 pin 1")
    b.wire("SCL2", "G11", "C16", "D14 (SCL2) to A7 pin 3")
    b.wire("SDA2", "G13", "C17", "D13 (SDA2) to A7 pin 4")
    b.wire("3V3", "C14", "S16", "A7 3V3 along row 16 to the bottom of the 3V3 rail")
    b.wire("GND", "Q14", "W14", "ESP32 GND (right) to the GND rail, over the 3V3 rail")
    b.wire("IO23", "Q1", "U2", "D23 to A5 pin 2")
    b.wire("SCL", "Q2", "U7", "D22 (SCL) to A6 pin 3")
    b.wire("SDA", "Q5", "U8", "D21 (SDA) to A6 pin 4")
    b.wire("DHT", "Q11", "U11", "D4 to A4 pin 2 (DATA)")
    b.notes.append("ESP32 broadwise: pin 1 of each row (EN, D23) on row 1, so the whole antenna hangs past the top edge "
                   "and USB-C sits at the bottom edge.")
    b.notes.append("Right-hand rails (S 3V3, W GND) keep a free column either side of the U header pins; each header bridge crosses it.")
    return b


# ======================================================================== B
def board_b():
    b = Board("b", "Board B wiring (sensor hub, 4 x 6 cm)", 20, 14)
    # TCA9548A turned upside down (its VIN at the top left), pin rows 7 holes
    # apart in columns F and M.
    left = ["VIN", "GND", "SDA", "SCL", "RST", "A0", "A1", "A2", "SD0", "SC0", "SD1", "SC1"]
    right = ["SC7", "SD7", "SC6", "SD6", "SC5", "SD5", "SC4", "SD4", "SC3", "SD3", "SC2", "SD2"]
    # Schematic numbering: 1 VIN 2 GND 3 SDA 4 SCL 5 RST 6-8 A0-A2, 9 SC0 10 SD0 11 SC1 12 SD1 13 SC2 14 SD2.
    num = {"VIN": "1", "GND": "2", "SDA": "3", "SCL": "4", "RST": "5", "A0": "6", "A1": "7", "A2": "8",
           "SC0": "9", "SD0": "10", "SC1": "11", "SD1": "12", "SC2": "13", "SD2": "14"}
    extra = 100
    for p, n in list(zip(b.line("F2", 12, "col"), left)) + list(zip(b.line("M2", 12, "col"), right)):
        key = num.get(n)
        if key is None:
            extra += 1
            key = str(extra)  # SC3-SD7: not in the schematic, unused
        b.pins[("U2", key)] = p
        b.labels[("U2", key)] = n
    b.modules.append(("U2 TCA9548A, upside down (VIN at F2)", (4.4, 1.4, 12.6, 13.6), [("F2", "F13"), ("M2", "M13")]))
    left_edge, right_edge = "plug latch towards the left edge", "plug latch towards the right edge"
    b.header("B1", "B2", ["3V3", "GND", "SCL", "SDA"], "col", left_edge)
    b.header("B6", "B8", ["3V3", "GND", "SCL", "SDA"], "col", left_edge)
    b.header("B2", "S1", ["3V3", "GND", "SCL", "SDA"], "col", right_edge)
    b.header("B3", "S6", ["3V3", "GND", "SCL", "SDA"], "col", right_edge)
    b.header("B4", "S11", ["3V3", "GND", "SCL", "SDA"], "col", right_edge)
    b.rail("3V3", "A1", "A14", "3V3 rail down column A")
    b.rail("GND", "D1", "D14", "GND rail down column D")
    b.rail("GND", "R1", "R14", "GND rail down column R")
    b.rail("3V3", "T1", "T14", "3V3 rail down column T")
    b.bridge("3V3", ["B2", "A2"], "B1 3V3")
    b.bridge("GND", ["B3", "C3", "D3"], "B1 GND")
    b.bridge("3V3", ["B8", "A8"], "B6 3V3")
    b.bridge("GND", ["B9", "C9", "D9"], "B6 GND")
    b.bridge("GND", ["F3", "E3", "D3"], "multiplexer GND")
    for ref, row in (("B2", 1), ("B3", 6), ("B4", 11)):
        b.bridge("3V3", [f"S{row}", f"T{row}"], f"{ref} 3V3")
        b.bridge("GND", [f"S{row + 1}", f"R{row + 1}"], f"{ref} GND")
    b.wire("3V3", "F2", "A1", "multiplexer VIN to the 3V3 rail")
    b.wire("SCL", "B4", "F5", "B1 SCL to the multiplexer SCL")
    b.wire("SDA", "B5", "F4", "B1 SDA to the multiplexer SDA")
    b.wire("SCL", "B10", "F5", "B6 SCL to the multiplexer SCL")
    b.wire("SDA", "B11", "F4", "B6 SDA to the multiplexer SDA")
    b.wire("CH0", "F11", "S3", "SC0 to B2 SCL")
    b.wire("CH0", "F10", "S4", "SD0 to B2 SDA")
    b.wire("CH1", "F13", "S8", "SC1 to B3 SCL")
    b.wire("CH1", "F12", "S9", "SD1 to B3 SDA")
    b.wire("CH2", "M12", "S13", "SC2 to B4 SCL")
    b.wire("CH2", "M13", "S14", "SD2 to B4 SDA")
    b.wire("3V3", "A14", "T14", "join the two 3V3 rails along row 14")
    b.wire("GND", "D1", "R1", "join the two GND rails along row 1")
    b.notes.append("The TCA9548A's RST and A0-A2 stay unconnected (address 0x70); SC3-SD7 unused.")
    b.notes.append("The S column pins sit between two bare rails: bridge carefully, then check SCL/SDA pins are clear.")
    return b


# ======================================================================== C
def board_c():
    b = Board("c", "Board C wiring (battery monitor, 3 x 7 cm, can be cut after column T)", 24, 10)
    names = ["IN+", "IN-", "VBS", "ALE", "SCL", "SDA", "GND", "VCC"]
    num = {"VCC": "1", "GND": "2", "SCL": "3", "SDA": "4", "ALE": "5", "VBS": "6", "IN+": "7", "IN-": "8"}
    for p, n in zip(b.line("B9", 8, "row"), names):
        b.pins[("U6", num[n])] = p
        b.labels[("U6", num[n])] = n
    b.modules.append(("U6 INA226, board towards the top edge", (0.2, 0.6, 9.8, 9.6), [("B9", "I9")]))
    b.header("K1", "M5", ["3V3", "GND", "SCL", "SDA"], "row", "plug opening towards the top edge")
    b.header("K2", "R5", ["VBS", "IN+", "IN-"], "row", "plug opening towards the top edge")
    b.wire("3V3", "I9", "M5", "VCC to K1 3V3")
    b.wire("GND", "H9", "N5", "GND to K1 GND")
    b.wire("SCL", "F9", "O5", "SCL to K1 SCL")
    b.wire("SDA", "G9", "P5", "SDA to K1 SDA")
    b.wire("VBS", "D9", "R5", "VBS to K2 pin 1")
    b.wire("IN+", "B9", "S5", "IN+ to K2 pin 2")
    b.wire("IN-", "C9", "T5", "IN- to K2 pin 3")
    b.notes.append("Use the INA226's small 8-pin header for IN+/IN-, not its two large current holes; remove the R100 when the shunt goes in.")
    b.notes.append("ALE stays unconnected.")
    return b


def main():
    spec = importlib.util.spec_from_file_location("m", os.path.join(HERE, "make_schematic.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    sheet = m.build()
    failed = False
    for b in (board_a(), board_b(), board_c()):
        problems, nets = b.check(sheet, m)
        if problems:
            failed = True
            print(f"board {b.key.upper()} LAYOUT PROBLEMS:")
            for p in problems:
                print("  " + p)
            continue
        b.draw()
        b.checklist(nets)
        print(f"board {b.key.upper()}: matches the schematic ({nets} nets); wrote board_{b.key}.png and board_{b.key}.md")
    if failed:
        raise SystemExit(1)


if __name__ == "__main__":
    main()

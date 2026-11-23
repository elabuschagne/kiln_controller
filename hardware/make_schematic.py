"""Writes hardware/kiln.kicad_sch: the controller as two proto boards (A: ESP32,
B: sensor hub) with JST-XH headers, plus the 12 V side, all with drawn wires.

Check:      python hardware/make_schematic.py
Regenerate: python hardware/make_schematic.py --generate   (overwrites the layout!)

The schematic has since been laid out by hand in KiCad, so the default only
checks it: it exports a netlist with kicad-cli and confirms every intended
connection below is there, that no two of them are shorted, and that no other
pin has been joined to anything. Run kicad-cli sch erc as well.

Keep the connections here in step with WIRING.md and the schematic.
"""
import os
import re
import subprocess
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
KICAD_CLI = r"C:\Program Files\KiCad\10.0\bin\kicad-cli.exe"
ROOT_UUID = "6b2f1c3e-4d5a-4e6f-8a9b-0c1d2e3f4a5b"
G = 2.54
H = 1.27


def uid():
    return str(uuid.uuid4())


def q(v):
    """Rounds to the 0.01 mm KiCad keeps, so points compare exactly."""
    return round(v * 100) / 100


# ---------------------------------------------------------------- symbols
# name: (reference prefix, default value, left pins, right pins, description, body width)
# Pins are (number, name).
ESP_LEFT = ["EN", "VP", "VN", "D34", "D35", "D32", "D33", "D25", "D26", "D27", "D14", "D12", "D13", "GND", "VIN"]
ESP_RIGHT = ["D23", "D22", "TX0", "RX0", "D21", "D19", "D18", "D5", "TX2", "RX2", "D4", "D2", "D15", "GND", "3V3"]


def pins(names, start=1):
    return [(str(start + i), n) for i, n in enumerate(names)]


SYMBOLS = {
    "ESP32": ("U", "ESP32 DevKit 30-pin",
              pins(ESP_LEFT), pins(ESP_RIGHT, 16),
              "ESP32 dev board, 30 pins, rows 25.4 mm apart, USB-C; pins numbered down the left, then down the right", 17.78),
    "TCA9548A": ("U", "TCA9548A (0x70)",
                 pins(["VIN", "GND", "SDA", "SCL", "RST", "A0", "A1", "A2"]), pins(["SC0", "SD0", "SC1", "SD1", "SC2", "SD2"], 9),
                 "I2C multiplexer breakout; SC3-SD7 unused", 15.24),
    "INA226": ("U", "INA226 (0x40)",
               pins(["VCC", "GND", "SCL", "SDA", "ALE"]), pins(["VBS", "IN+", "IN-"], 6),
               "Battery monitor breakout", 15.24),
    "XYMOS": ("U", "XY-MOS",
              pins(["TRIG/PWM", "GND", "VIN+", "VIN-"]), pins(["OUT+", "OUT-"], 5),
              "Dual MOSFET switch module, low side, 3.3-20 V trigger, PWM to 20 kHz", 17.78),
    "CHARGER": ("U", "Renogy Wanderer 10 A PWM",
                pins(["PV+", "PV-"]), pins(["BAT+", "BAT-", "LOAD+", "LOAD-"], 3),
                "Solar charge controller", 15.24),
    "BUCK": ("U", "Buck 12 V to 5 V",
             pins(["IN+", "IN-"]), pins(["OUT+", "OUT-"], 3),
             "Step-down converter with a USB-C lead", 12.7),
    "PANEL": ("PV", "Panel 100 W, Voc 25.2 V", [], pins(["+", "-"]), "Solar panel", 7.62),
    "BATTERY": ("BT", "12 V 12 Ah AGM", [], pins(["+", "-"]), "Lead-acid battery", 7.62),
    "FAN": ("M", "Fan bank", pins(["+", "-"]), [], "12 V fans in parallel, tach unconnected", 7.62),
    "USBC": ("P", "USB-C lead into the ESP32", pins(["VBUS", "GND"]), [], "The buck's USB-C plug", 10.16),
    "FUSE": ("F", "Fuse", [("1", "~")], [("2", "~")], "Blade fuse", 7.62),
    "CAP": ("C", "470uF 25V", [("1", "+")], [("2", "-")], "Electrolytic", 7.62),
}
for n in (2, 3, 4):
    # Board headers. _W: pins on the left (header to the right of what it
    # serves); _E: pins on the right.
    SYMBOLS[f"XH{n}_W"] = ("J", f"JST-XH {n}", [(str(i + 1), "~") for i in range(n)], [], f"JST-XH {n}-pin header", 5.08)
    SYMBOLS[f"XH{n}_E"] = ("J", f"JST-XH {n}", [], [(str(i + 1), "~") for i in range(n)], f"JST-XH {n}-pin header", 5.08)

# Vertical two-pin parts: pin 1 on top.
VSYMBOLS = {
    "DIODE_V": ("D", "SS34", "Fast diode across the fan output, cathode (stripe) to OUT+"),
}

# Four-terminal shunt: current terminals left and right, sense screws below.
SHUNT_PINS = {"1": (-8.89, 0, 0, "I+"), "2": (8.89, 0, 180, "I-"), "3": (-2.54, 5.08, 90, "S+"), "4": (2.54, 5.08, 90, "S-")}
SHUNT_DESC = "Four-terminal current shunt: I+ and I- carry the current, S+ and S- are the sense screws"

POWER = ["+3V3", "GND", "+12V_FAN", "+5V"]


def body_size(sym):
    if sym == "SHUNT":
        return 12.7, 5.08
    _, _, left, right, _, w = SYMBOLS[sym]
    rows = max(len(left), len(right), 1)
    return w, rows * G + G


def pin_offsets(sym):
    """Pin end points relative to the symbol anchor, in schematic coordinates (y down)."""
    if sym in VSYMBOLS:
        return {"1": (0, -5.08, 270, "K"), "2": (0, 5.08, 90, "A")}
    if sym == "SHUNT":
        return dict(SHUNT_PINS)
    w, h = body_size(sym)
    _, _, left, right, _, _ = SYMBOLS[sym]
    out = {}
    top = h / 2 - G
    for i, (num, name) in enumerate(left):
        out[num] = (-(w / 2) - G, -(top - i * G), 0, name)
    for i, (num, name) in enumerate(right):
        out[num] = ((w / 2) + G, -(top - i * G), 180, name)
    return out


def font(size=1.27, hide=False, justify=None):
    j = f" (justify {justify})" if justify else ""
    h = " (hide yes)" if hide else ""
    return f"(effects (font (size {size} {size})){j}{h})"


def lib_symbol(sym, prefix_lib=True):
    name = f"kiln:{sym}" if prefix_lib else sym
    if sym in VSYMBOLS:
        prefix, value, desc = VSYMBOLS[sym]
        return "\n".join([
            f'(symbol "{name}" (pin_numbers (hide yes)) (pin_names (offset 1.016) (hide yes)) (exclude_from_sim no) (in_bom yes) (on_board yes)',
            f'(property "Reference" "{prefix}" (at 2.54 1.27 0) {font(justify="left")})',
            f'(property "Value" "{value}" (at 2.54 -1.27 0) {font(justify="left")})',
            f'(property "Footprint" "" (at 0 0 0) {font(hide=True)})',
            f'(property "Datasheet" "" (at 0 0 0) {font(hide=True)})',
            f'(property "Description" "{desc}" (at 0 0 0) {font(hide=True)})',
            f'(symbol "{sym}_0_1"',
            '(polyline (pts (xy -1.27 1.27) (xy 1.27 1.27)) (stroke (width 0.254) (type default)) (fill (type none)))',
            '(polyline (pts (xy -1.27 -1.27) (xy 1.27 -1.27) (xy 0 1.27) (xy -1.27 -1.27)) (stroke (width 0.254) (type default)) (fill (type none)))',
            ')',
            f'(symbol "{sym}_1_1"',
            f'(pin passive line (at 0 5.08 270) (length 3.81) (name "K" {font()}) (number "1" {font()}))',
            f'(pin passive line (at 0 -5.08 90) (length 3.81) (name "A" {font()}) (number "2" {font()}))',
            ')', ')'])
    if sym == "SHUNT":
        pin_lines = [f'(pin passive line (at {x} {-y} {a}) (length 2.54) (name "{n}" {font()}) (number "{k}" {font()}))'
                     for k, (x, y, a, n) in SHUNT_PINS.items()]
        return "\n".join([
            f'(symbol "{name}" (pin_names (offset 0.762) (hide yes)) (exclude_from_sim no) (in_bom yes) (on_board yes)',
            f'(property "Reference" "RS" (at 0 6.35 0) {font()})',
            f'(property "Value" "Shunt 20 A 75 mV" (at 0 3.81 0) {font()})',
            f'(property "Footprint" "" (at 0 0 0) {font(hide=True)})',
            f'(property "Datasheet" "" (at 0 0 0) {font(hide=True)})',
            f'(property "Description" "{SHUNT_DESC}" (at 0 0 0) {font(hide=True)})',
            f'(symbol "{sym}_0_1" (rectangle (start -6.35 2.54) (end 6.35 -2.54) (stroke (width 0.254) (type default)) (fill (type background))))',
            f'(symbol "{sym}_1_1"', *pin_lines, ')', ')'])
    prefix, value, left, right, desc, _ = SYMBOLS[sym]
    w, h = body_size(sym)
    hide_names = all(n == "~" for _, n in left + right)
    lines = [f'(symbol "{name}" (pin_names (offset 0.762){" (hide yes)" if hide_names else ""}) (exclude_from_sim no) (in_bom yes) (on_board yes)',
             f'(property "Reference" "{prefix}" (at 0 {q(h / 2 + 1.27)} 0) {font()})',
             f'(property "Value" "{value}" (at 0 {q(-h / 2 - 1.27)} 0) {font()})',
             f'(property "Footprint" "" (at 0 0 0) {font(hide=True)})',
             f'(property "Datasheet" "" (at 0 0 0) {font(hide=True)})',
             f'(property "Description" "{desc}" (at 0 0 0) {font(hide=True)})',
             f'(symbol "{sym}_0_1" (rectangle (start {-w / 2} {h / 2}) (end {w / 2} {-h / 2}) (stroke (width 0.254) (type default)) (fill (type background))))',
             f'(symbol "{sym}_1_1"']
    for num, (x, y, ang, pname) in pin_offsets(sym).items():
        lines.append(f'(pin passive line (at {q(x)} {q(-y)} {ang}) (length {G}) (name "{pname}" {font()}) (number "{num}" {font()}))')
    lines += [")", ")"]
    return "\n".join(lines)


def power_symbol(name, prefix_lib=True):
    sym = f"kiln:{name}" if prefix_lib else name
    if name == "GND":
        graphic = ('(polyline (pts (xy 0 0) (xy 0 -1.27) (xy 1.27 -1.27) (xy 0 -2.54) (xy -1.27 -1.27) (xy 0 -1.27)) '
                   '(stroke (width 0) (type default)) (fill (type none)))')
        pin = '(pin power_in line (at 0 0 270) (length 0) (hide yes) (name "GND" (effects (font (size 1.27 1.27)))) (number "1" (effects (font (size 1.27 1.27)))))'
        val_at = "0 -3.81 0"
    else:
        graphic = ('(polyline (pts (xy -0.762 1.27) (xy 0 2.54) (xy 0.762 1.27)) (stroke (width 0) (type default)) (fill (type none))) '
                   '(polyline (pts (xy 0 0) (xy 0 2.54)) (stroke (width 0) (type default)) (fill (type none)))')
        pin = f'(pin power_in line (at 0 0 90) (length 0) (hide yes) (name "{name}" (effects (font (size 1.27 1.27)))) (number "1" (effects (font (size 1.27 1.27)))))'
        val_at = "0 3.556 0"
    return "\n".join([
        f'(symbol "{sym}" (power) (pin_names (offset 0) (hide yes)) (exclude_from_sim no) (in_bom yes) (on_board yes)',
        f'(property "Reference" "#PWR" (at 0 0 0) {font(hide=True)})',
        f'(property "Value" "{name}" (at {val_at}) {font()})',
        f'(property "Footprint" "" (at 0 0 0) {font(hide=True)})',
        f'(property "Datasheet" "" (at 0 0 0) {font(hide=True)})',
        f'(property "Description" "Power net {name}" (at 0 0 0) {font(hide=True)})',
        f'(symbol "{name}_0_1" {graphic})',
        f'(symbol "{name}_1_1" {pin})', ')'])


def flag_symbol(prefix_lib=True):
    sym = "kiln:PWR_FLAG" if prefix_lib else "PWR_FLAG"
    return "\n".join([
        f'(symbol "{sym}" (power) (pin_numbers (hide yes)) (pin_names (offset 0) (hide yes)) (exclude_from_sim no) (in_bom yes) (on_board yes)',
        f'(property "Reference" "#FLG" (at 0 1.905 0) {font(hide=True)})',
        f'(property "Value" "PWR_FLAG" (at 0 3.81 0) {font(hide=True)})',
        f'(property "Footprint" "" (at 0 0 0) {font(hide=True)})',
        f'(property "Datasheet" "" (at 0 0 0) {font(hide=True)})',
        f'(property "Description" "Marks a net as powered" (at 0 0 0) {font(hide=True)})',
        '(symbol "PWR_FLAG_0_0" (pin power_out line (at 0 0 90) (length 0) (name "~" (effects (font (size 1.27 1.27)))) (number "1" (effects (font (size 1.27 1.27))))))',
        '(symbol "PWR_FLAG_0_1" (polyline (pts (xy 0 0) (xy 0 1.27) (xy -1.016 1.905) (xy 0 2.54) (xy 1.016 1.905) (xy 0 1.27)) (stroke (width 0) (type default)) (fill (type none))))',
        ')'])


# ---------------------------------------------------------------- drawing
class Sheet:
    def __init__(self):
        self.parts = {}      # ref -> (sym, value, x, y)
        self.segments = []   # ((x1, y1), (x2, y2))
        self.junctions = set()
        self.items = []      # extra s-expressions
        self.power = []      # (name, x, y, angle)
        self.flags = []
        self.expect = []     # (net tag, [(ref, pin)]) that must end up on one net
        self.noconnect = set()

    def place(self, ref, sym, x, y, value=None):
        self.parts[ref] = (sym, value, q(x), q(y))

    def stack(self, x, headers):
        """Places headers in a column, each pin 1 near its wanted y but never
        closer than one empty row to the one above. headers: (ref, sym, value, y)."""
        last = None
        for ref, sym, value, want in headers:
            n = len(pin_offsets(sym))
            y = want
            if last is not None and y < last + 2 * G:
                y = want + round((last + 2 * G - want) / G + 0.499) * G
            self.place_pin(ref, sym, "1", x, y, value)
            last = q(y + (n - 1) * G)

    def place_pin(self, ref, sym, pin, x, y, value=None):
        """Places a symbol so that `pin` lands on (x, y)."""
        px, py, _, _ = pin_offsets(sym)[self._num(sym, pin)]
        self.place(ref, sym, x - px, y - py, value)

    @staticmethod
    def _num(sym, pin):
        offs = pin_offsets(sym)
        if pin in offs:
            return pin
        for num, (_, _, _, name) in offs.items():
            if name == pin:
                return num
        raise KeyError(f"{sym} has no pin {pin}")

    def pin(self, ref, pin):
        sym, _, x, y = self.parts[ref]
        px, py, _, _ = pin_offsets(sym)[self._num(sym, pin)]
        return (q(x + px), q(y + py))

    def wire(self, *pts):
        pts = [(q(a), q(b)) for a, b in pts]
        for a, b in zip(pts, pts[1:]):
            if a != b:
                assert a[0] == b[0] or a[1] == b[1], f"diagonal wire {a} {b}"
                self.segments.append((a, b))

    def junction(self, p):
        self.junctions.add((q(p[0]), q(p[1])))

    def lane(self, x, ends):
        """One net: each end point runs horizontally to the vertical lane at x."""
        ys = sorted({e[1] for e in ends})
        for e in ends:
            self.wire(e, (x, e[1]))
        self.wire((x, ys[0]), (x, ys[-1]))
        for y in ys[1:-1]:
            self.junction((x, y))
        for e in ends:
            # A branch that ends on the lane's middle, or two branches meeting.
            if e[1] in (ys[0], ys[-1]) and sum(1 for f in ends if f[1] == e[1]) > 1:
                self.junction((x, e[1]))

    def pwr(self, name, p, angle=0):
        self.power.append((name, q(p[0]), q(p[1]), angle))

    def nc(self, ref, pin):
        self.noconnect.add(self.pin(ref, pin))

    def text(self, x, y, s, size=1.27):
        s = s.replace("\n", "\\n").replace('"', "'")
        self.items.append(f'(text "{s}" (exclude_from_sim no) (at {q(x)} {q(y)} 0) {font(size, justify="left bottom")} (uuid "{uid()}"))')

    def box(self, x1, y1, x2, y2, title):
        self.items.append(f'(rectangle (start {q(x1)} {q(y1)}) (end {q(x2)} {q(y2)}) (stroke (width 0.3) (type dash)) (fill (type none)) (uuid "{uid()}"))')
        self.text(x1 + 1.27, y1 - 1.27, title, 2)

    def expect_net(self, tag, *members):
        self.expect.append((tag, list(members)))


def split_segments(segments, points):
    """Splits segments wherever a junction or another segment's end lies inside them."""
    out = []
    for a, b in segments:
        inner = []
        for p in points:
            if p in (a, b):
                continue
            if a[0] == b[0] == p[0] and min(a[1], b[1]) < p[1] < max(a[1], b[1]):
                inner.append(p)
            elif a[1] == b[1] == p[1] and min(a[0], b[0]) < p[0] < max(a[0], b[0]):
                inner.append(p)
        inner.sort(key=lambda p: (abs(p[0] - a[0]) + abs(p[1] - a[1])))
        chain = [a] + inner + [b]
        out += list(zip(chain, chain[1:]))
    return out


def build():
    s = Sheet()

    # ============================ Board A: ESP32 =============================
    ex, ey = 120.65, 66.04
    s.place("U1", "ESP32", ex, ey)
    pin = s.pin
    W = ex - 17.78 / 2 - G   # left pin ends
    E = ex + 17.78 / 2 + G   # right pin ends

    # Right side headers, pins on their left, on the half grid so no wire on
    # the ESP32's side shares a row with one on the header side.
    hx = E + 33.02
    s.stack(hx, [("A5", "XH3_W", "A5 spare: 3V3, GPIO23, GND", pin("U1", "D23")[1] - 3.81),
                 ("A6", "XH4_W", "A6 I2C to B1: 3V3, GND, SCL, SDA", pin("U1", "D21")[1] - 1.27),
                 ("A4", "XH3_W", "A4 box DHT22: 3V3, DATA, GND", pin("U1", "D4")[1] + 1.27)])
    lanes = iter([E + 5.08 + i * G for i in range(8)])
    s.lane(next(lanes), [pin("U1", "D23"), pin("A5", "2")])
    s.lane(next(lanes), [pin("U1", "D22"), pin("A6", "3")])
    s.lane(next(lanes), [pin("U1", "D21"), pin("A6", "4")])
    s.lane(next(lanes), [pin("U1", "D4"), pin("A4", "2")])
    x3v3_r = next(lanes)
    s.lane(x3v3_r, [pin("U1", "3V3"), pin("A5", "1"), pin("A6", "1"), pin("A4", "1")])
    xgnd_r = next(lanes)
    s.lane(xgnd_r, [pin("U1", "29"), pin("A5", "3"), pin("A6", "2"), pin("A4", "3")])

    # Left side headers, pins on their right.
    wx = W - 33.02
    s.stack(wx, [("A3", "XH2_E", "A3 XY-MOS mixing: PWM, GND", pin("U1", "D32")[1] - 3.81),
                 ("A2", "XH2_E", "A2 XY-MOS right: PWM, GND", pin("U1", "D25")[1] - 1.27),
                 ("A1", "XH2_E", "A1 XY-MOS left: PWM, GND", pin("U1", "D26")[1] + 1.27),
                 ("A7", "XH4_E", "A7 I2C to K1: 3V3, GND, SCL, SDA", pin("U1", "D14")[1] + 1.27)])
    lanes = iter([W - 5.08 - i * G for i in range(8)])
    s.lane(next(lanes), [pin("U1", "D32"), pin("A3", "1")])
    s.lane(next(lanes), [pin("U1", "D25"), pin("A2", "1")])
    s.lane(next(lanes), [pin("U1", "D26"), pin("A1", "1")])
    s.lane(next(lanes), [pin("U1", "D14"), pin("A7", "3")])
    s.lane(next(lanes), [pin("U1", "D13"), pin("A7", "4")])
    xgnd_l = next(lanes)
    s.lane(xgnd_l, [pin("U1", "14"), pin("A3", "2"), pin("A2", "2"), pin("A1", "2"), pin("A7", "2")])
    # The left header's 3V3 comes round under the board to the right-hand 3V3 lane.
    x3v3_l = next(lanes)
    ybot = pin("U1", "VIN")[1] + 6.35
    a7 = pin("A7", "1")
    s.wire(a7, (x3v3_l, a7[1]), (x3v3_l, ybot), (x3v3_r, ybot))
    s.wire((x3v3_r, pin("U1", "3V3")[1]), (x3v3_r, ybot))
    s.junction((x3v3_r, pin("U1", "3V3")[1]))
    # Both GND pins are the same net on the board; join the two GND lanes too.
    ybot2 = ybot + G
    s.wire((xgnd_l, pin("U1", "14")[1]), (xgnd_l, ybot2), (xgnd_r, ybot2), (xgnd_r, pin("A4", "3")[1]))
    for p in [(xgnd_l, pin("U1", "14")[1])]:
        s.junction(p)
    s.junction((xgnd_r, pin("A4", "3")[1]))
    s.pwr("+3V3", (x3v3_r, ybot), 0)
    s.pwr("GND", (xgnd_r, ybot2), 0)

    for name in ["EN", "VP", "VN", "D34", "D35", "D33", "D27", "D12", "VIN"]:
        s.nc("U1", name)
    for name in ["TX0", "RX0", "D19", "D18", "D5", "TX2", "RX2", "D2", "D15"]:
        s.nc("U1", name)
    s.box(wx - 45.72, 25.4, hx + 48.26, ybot2 + 8.89, "Board A: ESP32 (5 x 7 cm), antenna past the top edge")
    s.text(W + 2.54, ybot2 + 6.35, "USB-C at the bottom: power from the buck (P1).\nVIN unused. GPIO 12 must stay free (boot strap).")

    s.expect_net("D23", ("U1", "D23"), ("A5", "2"))
    s.expect_net("SCL", ("U1", "D22"), ("A6", "3"))
    s.expect_net("SDA", ("U1", "D21"), ("A6", "4"))
    s.expect_net("DHT", ("U1", "D4"), ("A4", "2"))
    s.expect_net("3V3A", ("U1", "3V3"), ("A5", "1"), ("A6", "1"), ("A4", "1"), ("A7", "1"))
    s.expect_net("GNDA", ("U1", "14"), ("U1", "29"), ("A5", "3"), ("A6", "2"), ("A4", "3"), ("A3", "2"), ("A2", "2"), ("A1", "2"), ("A7", "2"))
    s.expect_net("MIXPWM", ("U1", "D32"), ("A3", "1"))
    s.expect_net("RPWM", ("U1", "D25"), ("A2", "1"))
    s.expect_net("LPWM", ("U1", "D26"), ("A1", "1"))
    s.expect_net("SCL2", ("U1", "D14"), ("A7", "3"))
    s.expect_net("SDA2", ("U1", "D13"), ("A7", "4"))

    # ============================ Board B: sensor hub ========================
    tx, ty = 317.5, 50.8
    s.place("U2", "TCA9548A", tx, ty)
    TW = tx - 15.24 / 2 - G
    TE = tx + 15.24 / 2 + G
    s.stack(TW - 30.48, [("B1", "XH4_E", "B1 I2C from A6", pin("U2", "VIN")[1] - 3.81),
                         ("B6", "XH4_E", "B6 spare I2C", pin("U2", "SCL")[1] + 6.35)])
    s.stack(TE + 30.48, [("B2", "XH4_W", "B2 SHT40 ch0 outside", pin("U2", "SC0")[1] - 8.89),
                         ("B3", "XH4_W", "B3 SHT40 ch1 kiln", pin("U2", "SC1")[1] - 1.27),
                         ("B4", "XH4_W", "B4 SHT40 ch2 hotbox", pin("U2", "SC2")[1] + 6.35)])
    lanes = iter([TE + 5.08 + i * G for i in range(8)])
    s.lane(next(lanes), [pin("U2", "SC0"), pin("B2", "3")])
    s.lane(next(lanes), [pin("U2", "SD0"), pin("B2", "4")])
    s.lane(next(lanes), [pin("U2", "SC1"), pin("B3", "3")])
    s.lane(next(lanes), [pin("U2", "SD1"), pin("B3", "4")])
    s.lane(next(lanes), [pin("U2", "SC2"), pin("B4", "3")])
    s.lane(next(lanes), [pin("U2", "SD2"), pin("B4", "4")])
    xr3 = next(lanes)
    xrg = next(lanes)
    s.lane(xr3, [pin("B2", "1"), pin("B3", "1"), pin("B4", "1")])
    s.lane(xrg, [pin("B2", "2"), pin("B3", "2"), pin("B4", "2")])

    for name in ["RST", "A0", "A1", "A2"]:
        s.nc("U2", name)
    s.place("U6", "INA226", tx, ty + 45.72)
    s.nc("U6", "ALE")
    s.place_pin("K1", "XH4_E", "1", TW - 30.48, pin("U6", "VCC")[1] - 1.27, "K1 I2C from A7")
    s.place_pin("K2", "XH3_W", "1", TE + 30.48, pin("U6", "VBS")[1] - 1.27, "K2 battery sense: VBS, IN+, IN-")
    lanes = iter([TE + 5.08 + i * G for i in range(3)])
    s.lane(next(lanes), [pin("U6", "VBS"), pin("K2", "1")])
    s.lane(next(lanes), [pin("U6", "IN+"), pin("K2", "2")])
    s.lane(next(lanes), [pin("U6", "IN-"), pin("K2", "3")])

    lanes = iter([TW - 5.08 - i * G for i in range(8)])
    s.lane(next(lanes), [pin("U2", "SDA"), pin("B1", "4"), pin("B6", "4")])
    s.lane(next(lanes), [pin("U2", "SCL"), pin("B1", "3"), pin("B6", "3")])
    s.lane(next(lanes), [pin("U6", "SDA"), pin("K1", "4")])
    s.lane(next(lanes), [pin("U6", "SCL"), pin("K1", "3")])
    xl3 = next(lanes)
    xlg = next(lanes)
    s.lane(xl3, [pin("U2", "VIN"), pin("B1", "1"), pin("B6", "1"), pin("U6", "VCC"), pin("K1", "1")])
    s.lane(xlg, [pin("U2", "GND"), pin("B1", "2"), pin("B6", "2"), pin("U6", "GND"), pin("K1", "2")])
    # The sensor headers' power comes over the top to the left-hand lanes.
    ytop3 = pin("B2", "1")[1] - 5.08
    ytopg = ytop3 - G
    top3 = min(pin("U2", "VIN")[1], pin("B1", "1")[1])
    topg = min(pin("U2", "GND")[1], pin("B1", "2")[1])
    s.wire((xl3, top3), (xl3, ytop3), (xr3, ytop3), (xr3, pin("B2", "1")[1]))
    s.wire((xlg, topg), (xlg, ytopg), (xrg, ytopg), (xrg, pin("B2", "2")[1]))
    s.pwr("+3V3", (xl3, ytop3), 0)
    s.pwr("GND", (xlg, ytopg), 0)
    s.junction((xl3, ytop3))
    s.junction((xlg, ytopg))
    s.box(TW - 60.96, ytopg - 7.62, TE + 66.04, pin("U6", "IN-")[1] + 15.24, "Board B: sensor hub (4 x 6 cm)")
    s.text(TE + 2.54, pin("U6", "IN-")[1] + 10.16, "K2: VBS to battery + via a 1 A fuse (F3);\nIN+/IN- to the shunt RS1's sense screws, IN+ via F5\n(remove the INA226's R100).")
    s.text(TE + 40.64, ytopg + 3.81, "Cat 5 to each SHT40:\nblue 3V3, green/white GND,\norange SCL, brown SDA;\ngreen 3VO insulated.")

    s.expect_net("CH0SCL", ("U2", "SC0"), ("B2", "3"))
    s.expect_net("CH0SDA", ("U2", "SD0"), ("B2", "4"))
    s.expect_net("CH1SCL", ("U2", "SC1"), ("B3", "3"))
    s.expect_net("CH1SDA", ("U2", "SD1"), ("B3", "4"))
    s.expect_net("CH2SCL", ("U2", "SC2"), ("B4", "3"))
    s.expect_net("CH2SDA", ("U2", "SD2"), ("B4", "4"))
    s.expect_net("BSDA", ("U2", "SDA"), ("B1", "4"), ("B6", "4"))
    s.expect_net("BSCL", ("U2", "SCL"), ("B1", "3"), ("B6", "3"))
    s.expect_net("BSDA2", ("U6", "SDA"), ("K1", "4"))
    s.expect_net("BSCL2", ("U6", "SCL"), ("K1", "3"))
    s.expect_net("VBS", ("U6", "VBS"), ("K2", "1"))
    s.expect_net("INP", ("U6", "IN+"), ("K2", "2"))
    s.expect_net("INM", ("U6", "IN-"), ("K2", "3"))
    s.expect_net("3V3B", ("U2", "VIN"), ("B1", "1"), ("B6", "1"), ("U6", "VCC"), ("K1", "1"),
                 ("B2", "1"), ("B3", "1"), ("B4", "1"))
    s.expect_net("GNDB", ("U2", "GND"), ("B1", "2"), ("B6", "2"), ("U6", "GND"), ("K1", "2"),
                 ("B2", "2"), ("B3", "2"), ("B4", "2"))

    # ============================ 12 V side ==================================
    y0 = 172.72
    s.place("PV1", "PANEL", 30.48, y0)
    s.place_pin("U8", "CHARGER", "PV+", pin("PV1", "+")[0] + 10.16, pin("PV1", "+")[1])
    s.wire(pin("PV1", "+"), pin("U8", "PV+"))
    s.wire(pin("PV1", "-"), pin("U8", "PV-"))
    s.nc("U8", "LOAD+")
    s.nc("U8", "LOAD-")
    bat = pin("U8", "BAT+")
    bx = bat[0] + 10.16
    s.wire(pin("U8", "BAT-"), (pin("U8", "BAT-")[0] + 5.08, pin("U8", "BAT-")[1]))
    s.pwr("GND", (pin("U8", "BAT-")[0] + 5.08, pin("U8", "BAT-")[1]), 0)
    # Battery, below the charger, on the same bus through the main fuse F4
    # and the shunt RS1 (I+ on the battery side).
    yb = y0 + 20.32
    s.place_pin("RS1", "SHUNT", "I-", bx - 2.54, yb, "20 A 75 mV")
    s.place_pin("F4", "FUSE", "2", pin("RS1", "I+")[0] - 2.54, yb, "F4 15 A (main)")
    s.place_pin("BT1", "BATTERY", "+", pin("F4", "1")[0] - 2.54, yb)
    s.wire(pin("BT1", "+"), pin("F4", "1"))
    s.wire(pin("F4", "2"), pin("RS1", "I+"))
    bm = pin("BT1", "-")
    s.wire(bm, (bm[0] + 2.54, bm[1]), (bm[0] + 2.54, bm[1] + 2.54))
    s.pwr("GND", (bm[0] + 2.54, bm[1] + 2.54), 0)
    # Shunt sense leads to K2 on board C, IN+ through F5 at the shunt end.
    sp, sm = pin("RS1", "S+"), pin("RS1", "S-")
    s.place_pin("F5", "FUSE", "2", sp[0] - 3.81, yb + 22.86, "F5 1 A (IN+ sense)")
    s.wire(sp, (sp[0], yb + 22.86), pin("F5", "2"))
    s.nc("F5", "1")
    s.text(pin("F5", "1")[0] - 2.54, yb + 21.59, "lead to K2 pin 2 (IN+)")
    s.wire(sm, (sm[0], yb + 33.02), (pin("F5", "1")[0], yb + 33.02))
    s.noconnect.add((pin("F5", "1")[0], q(yb + 33.02)))
    s.text(pin("F5", "1")[0] - 2.54, yb + 31.75, "lead to K2 pin 3 (IN-)")
    # Fuses off the battery + bus.
    fx = bx + 7.62
    s.place_pin("F1", "FUSE", "1", fx, y0 - 2.54, "F1 2 A (buck)")
    s.place_pin("F2", "FUSE", "1", fx, y0 + 30.48, "F2 10 A (fans)")
    s.place_pin("F3", "FUSE", "1", fx, y0 + 48.26, "F3 1 A (VBS)")
    ends = [bat, pin("RS1", "I-"), pin("F1", "1"), pin("F2", "1"), pin("F3", "1")]
    s.lane(bx, ends)
    # Buck and the USB-C lead to the ESP32.
    s.place_pin("U9", "BUCK", "IN+", pin("F1", "2")[0] + 7.62, pin("F1", "2")[1])
    s.wire(pin("F1", "2"), pin("U9", "IN+"))
    gin = pin("U9", "IN-")
    s.wire(gin, (gin[0] - 2.54, gin[1]), (gin[0] - 2.54, gin[1] + 5.08))
    s.pwr("GND", (gin[0] - 2.54, gin[1] + 5.08), 0)
    s.place_pin("P1", "USBC", "VBUS", pin("U9", "OUT+")[0] + 10.16, pin("U9", "OUT+")[1])
    s.wire(pin("U9", "OUT+"), pin("P1", "VBUS"))
    s.wire(pin("U9", "OUT-"), pin("P1", "GND"))
    og = pin("U9", "OUT-")
    s.wire((og[0] + 5.08, og[1]), (og[0] + 5.08, og[1] + 5.08))
    s.junction((og[0] + 5.08, og[1]))
    s.pwr("GND", (og[0] + 5.08, og[1] + 5.08), 0)
    s.text(pin("P1", "VBUS")[0] - 2.54, pin("P1", "VBUS")[1] - 5.08, "Into the ESP32's USB-C")
    # VBS sense lead to B7.
    v = pin("F3", "2")
    s.nc("F3", "2")
    s.text(v[0] + 2.54, v[1] - 1.27, "thin lead to K2 pin 1 (VBS)")
    # Fan supply bus and the three XY-MOS modules.
    f2 = pin("F2", "2")
    ybus = f2[1]
    xm = 195.58
    s.place_pin("C1", "CAP", "1", xm - 25.4 - 17.78, ybus + 7.62, "C1 470 uF 25 V")
    mods = [("U10", "M1", "D1", "A1", "vent left", "Vent fans left (6)"),
            ("U11", "M2", "D2", "A2", "vent right", "Vent fans right (6)"),
            ("U12", "M3", "D3", "A3", "mixing", "Mixing fans (2)")]
    vin_pts = []
    for i, (u, m, d, a, what, fans) in enumerate(mods):
        yy = y0 + i * 33.02 - 7.62
        s.place_pin(u, "XYMOS", "TRIG/PWM", xm, yy, f"XY-MOS {what}")
        # Trigger lead from board A.
        s.place_pin("J" + a[1], "XH2_E", "1", xm - 15.24, yy, f"XH-2 on the module, lead to {a}")
        s.wire(pin("J" + a[1], "1"), pin(u, "TRIG/PWM"))
        s.wire(pin("J" + a[1], "2"), pin(u, "GND"))
        vm = pin(u, "VIN-")
        s.wire(vm, (vm[0] - 5.08, vm[1]))
        s.pwr("GND", (vm[0] - 5.08, vm[1]), 0)
        vin_pts.append(pin(u, "VIN+"))
        # Output: diode across, then the fan lead.
        op, om = pin(u, "OUT+"), pin(u, "OUT-")
        xd = op[0] + 10.16
        s.place(d, "DIODE_V", xd, om[1] + 10.16)
        s.place_pin(m, "FAN", "+", xd + 25.4, op[1], fans)
        s.wire(op, (xd, op[1]), pin(m, "+"))
        s.junction((xd, op[1]))
        xa = xd + 5.08
        s.wire(om, (xa, om[1]), pin(m, "-"))
        s.junction((xa, om[1]))
        k, an = pin(d, "1"), pin(d, "2")
        s.wire((xd, op[1]), k)
        s.wire(an, (an[0], an[1] + 2.54), (xa, an[1] + 2.54), (xa, om[1]))
        s.expect_net(f"OUTP{i}", (u, "OUT+"), (d, "1"), (m, "+"))
        s.expect_net(f"OUTM{i}", (u, "OUT-"), (d, "2"), (m, "-"))
        s.expect_net(f"TRIG{i}", ("J" + a[1], "1"), (u, "TRIG/PWM"))
        s.expect_net(f"TGND{i}", ("J" + a[1], "2"), (u, "GND"))
    xb = xm - 25.4
    s.lane(xb, vin_pts + [(xb, ybus)])
    s.wire(f2, (xb, ybus))
    s.junction((xb, ybus))
    c1 = pin("C1", "1")
    s.wire(c1, (c1[0], ybus))
    s.junction((c1[0], ybus))
    cg = pin("C1", "2")
    s.wire(cg, (cg[0], cg[1] + 5.08))
    s.pwr("GND", (cg[0], cg[1] + 5.08), 0)
    s.pwr("+12V_FAN", (xb, vin_pts[0][1] - 7.62), 0)
    s.wire((xb, vin_pts[0][1]), (xb, vin_pts[0][1] - 7.62))
    s.junction((xb, vin_pts[0][1]))
    s.box(20.32, y0 - 22.86, 283.21, y0 + 100, "12 V side: on the mounting plate, no proto board")
    s.text(30.48, y0 + 88, "XY-MOS switch the minus side: OUT- is not ground.\nD1-D3 (SS34, 1N5819, 1N5822 or UF4007) right at the\nOUT terminals, stripe to OUT+. Never a capacitor on OUT.\nVent fan leads may use JST-SM; the mixing fans' 3 A is\nat its limit, so hard-wire those. Ferrules on stranded wire.")
    s.text(30.48, y0 + 76, "The buck, fuses and fan feed come from the battery bus,\nnot the charge controller's LOAD output.")

    s.expect_net("BATT", ("BT1", "+"), ("F4", "1"))
    s.expect_net("SHUNTIN", ("F4", "2"), ("RS1", "I+"))
    s.expect_net("BATP", ("U8", "BAT+"), ("RS1", "I-"), ("F1", "1"), ("F2", "1"), ("F3", "1"))
    s.expect_net("SENSEP", ("RS1", "S+"), ("F5", "2"))
    s.expect_net("PVP", ("PV1", "+"), ("U8", "PV+"))
    s.expect_net("PVM", ("PV1", "-"), ("U8", "PV-"))
    s.expect_net("BUCKIN", ("F1", "2"), ("U9", "IN+"))
    s.expect_net("VBUS", ("U9", "OUT+"), ("P1", "VBUS"))
    s.expect_net("FAN12", ("F2", "2"), ("C1", "1"), ("U10", "VIN+"), ("U11", "VIN+"), ("U12", "VIN+"))
    s.expect_net("GND12", ("U8", "BAT-"), ("BT1", "-"), ("U9", "IN-"), ("U9", "OUT-"), ("P1", "GND"), ("C1", "2"),
                 ("U10", "VIN-"), ("U11", "VIN-"), ("U12", "VIN-"))

    # Power flags, so ERC knows these nets are supplied.
    # One per net: +3V3 (board A, joined to B by the link cables in the
    # real build; the power symbols join them here), GND, +12V_FAN.
    s.flags = [(x3v3_r, ybot), (xb, vin_pts[0][1] - 7.62), (pin("U8", "BAT-")[0] + 5.08, pin("U8", "BAT-")[1])]
    return s


def write(s):
    points = set(s.junctions)
    for a, b in s.segments:
        points.add(a)
        points.add(b)
    for ref, (sym, _, _, _) in s.parts.items():
        for num in pin_offsets(sym):
            points.add(s.pin(ref, num))
    segs = split_segments(s.segments, s.junctions | {p for seg in s.segments for p in seg})

    out = ['(kicad_sch (version 20231120) (generator "eeschema") (generator_version "8.0")',
           f'(uuid "{ROOT_UUID}")', '(paper "A3")',
           '(title_block (title "Kiln controller") (comment 1 "Generated by hardware/make_schematic.py; matches WIRING.md"))',
           "(lib_symbols"]
    for sym in sorted({p[0] for p in s.parts.values()}):
        out.append(lib_symbol(sym))
    for name in sorted({p[0] for p in s.power}):
        out.append(power_symbol(name))
    out.append(flag_symbol())
    out.append(")")

    for p in sorted(s.junctions):
        out.append(f'(junction (at {p[0]} {p[1]}) (diameter 0) (color 0 0 0 0) (uuid "{uid()}"))')
    for p in sorted(s.noconnect):
        out.append(f'(no_connect (at {p[0]} {p[1]}) (uuid "{uid()}"))')
    for a, b in segs:
        out.append(f'(wire (pts (xy {a[0]} {a[1]}) (xy {b[0]} {b[1]})) (stroke (width 0) (type default)) (uuid "{uid()}"))')
    out += s.items

    def instance(lib_id, ref, value, x, y, angle, pins_, hidden_ref=False, val_dy=0, ref_dy=0):
        lines = [f'(symbol (lib_id "{lib_id}") (at {x} {y} {angle}) (unit 1) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (uuid "{uid()}")',
                 f'(property "Reference" "{ref}" (at {x} {q(y + ref_dy)} 0) {font(hide=hidden_ref)})',
                 f'(property "Value" "{value}" (at {x} {q(y + val_dy)} 0) {font()})',
                 f'(property "Footprint" "" (at {x} {y} 0) {font(hide=True)})',
                 f'(property "Datasheet" "" (at {x} {y} 0) {font(hide=True)})']
        lines += [f'(pin "{n}" (uuid "{uid()}"))' for n in pins_]
        lines.append(f'(instances (project "kiln" (path "/{ROOT_UUID}" (reference "{ref}") (unit 1))))')
        lines.append(")")
        return "\n".join(lines)

    for ref, (sym, val, x, y) in s.parts.items():
        if sym in VSYMBOLS:
            out.append(instance(f"kiln:{sym}", ref, val or VSYMBOLS[sym][1], x, y, 0, ["1", "2"], val_dy=0, ref_dy=-2.54)
                       .replace(f'(property "Reference" "{ref}" (at {x}', f'(property "Reference" "{ref}" (at {q(x + 2.54)}')
                       .replace(f'(property "Value" "{val or VSYMBOLS[sym][1]}" (at {x}', f'(property "Value" "{val or VSYMBOLS[sym][1]}" (at {q(x + 2.54)}'))
            continue
        w, h = body_size(sym)
        value = val or SYMBOLS[sym][1]
        text = instance(f"kiln:{sym}", ref, value, x, y, 0, list(pin_offsets(sym)),
                        val_dy=h / 2 + 1.27, ref_dy=-h / 2 - 1.27)
        if sym.startswith("XH"):
            # Header names beside the body, on the side away from the wires.
            side, just = (w / 2 + 1.27, "left") if sym.endswith("_W") else (-w / 2 - 1.27, "right")
            text = re.sub(r'\(property "Value" "([^"]*)" \(at [^)]*\) \(effects \(font \(size 1.27 1.27\)\)\)\)',
                          lambda mm: f'(property "Value" "{mm.group(1)}" (at {q(x + side)} {q(y + 1.27)} 0) {font(justify=just)})', text)
            text = re.sub(r'\(property "Reference" "([^"]*)" \(at [^)]*\) \(effects \(font \(size 1.27 1.27\)\)\)\)',
                          lambda mm: f'(property "Reference" "{mm.group(1)}" (at {q(x + side)} {q(y - 1.27)} 0) {font(justify=just)})', text)
        out.append(text)
    n = 1
    for name, x, y, angle in s.power:
        out.append(instance(f"kiln:{name}", f"#PWR{n:03d}", name, x, y, angle, ["1"], hidden_ref=True,
                            val_dy=(3.81 if name == "GND" else -3.81)))
        n += 1
    for i, (x, y) in enumerate(s.flags, 1):
        out.append(instance("kiln:PWR_FLAG", f"#FLG{i:02d}", "PWR_FLAG", q(x), q(y), 0, ["1"], hidden_ref=True))
    out.append('(sheet_instances (path "/" (page "1")))')
    out.append(")")
    with open(os.path.join(HERE, "kiln.kicad_sch"), "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")

    lib = ['(kicad_symbol_lib (version 20231120) (generator "kiln_make_schematic") (generator_version "8.0")']
    for sym in sorted(SYMBOLS) + sorted(VSYMBOLS) + ["SHUNT"]:
        lib.append(lib_symbol(sym, prefix_lib=False))
    for name in POWER:
        lib.append(power_symbol(name, prefix_lib=False))
    lib.append(flag_symbol(prefix_lib=False))
    lib.append(")")
    with open(os.path.join(HERE, "kiln.kicad_sym"), "w", encoding="utf-8") as f:
        f.write("\n".join(lib) + "\n")
    with open(os.path.join(HERE, "sym-lib-table"), "w", encoding="utf-8") as f:
        f.write('(sym_lib_table\n  (version 7)\n'
                '  (lib (name "kiln")(type "KiCad")(uri "${KIPRJMOD}/kiln.kicad_sym")(options "")(descr "Kiln controller parts"))\n)\n')


def check(s):
    """Exports the netlist with kicad-cli and checks the intended connections."""
    net_file = os.path.join(HERE, "kiln.net")
    subprocess.run([KICAD_CLI, "sch", "export", "netlist", "-o", net_file, os.path.join(HERE, "kiln.kicad_sch")],
                   check=True, capture_output=True)
    text = open(net_file, encoding="utf-8").read()
    os.remove(net_file)
    where = {}
    nets = text[text.index("(nets"):]
    for chunk in re.split(r"\(net\s*\(code", nets)[1:]:
        code = re.match(r'\s*"?(\d+)', chunk).group(1)
        for node in re.finditer(r'\(ref\s+"([^"]+)"\)\s*\(pin\s+"([^"]+)"\)', chunk):
            where[(node.group(1), node.group(2))] = code
    problems = []
    seen = {}
    for tag, members in s.expect:
        codes = set()
        for ref, p in members:
            sym = s.parts[ref][0]
            num = Sheet._num(sym, p)
            codes.add(where.get((ref, num)))
        if None in codes or len(codes) != 1:
            problems.append(f"{tag}: {members} spread over nets {codes}")
            continue
        code = codes.pop()
        if code in seen and not ({seen[code], tag} <= {"3V3A", "3V3B"} or {seen[code], tag} <= {"GNDA", "GNDB", "GND12"}):
            problems.append(f"{tag} and {seen[code]} are shorted together (net {code})")
        seen[code] = tag
    return problems


def extra_connections(s):
    """Pins joined to something that no intended net lists."""
    expected = {(ref, Sheet._num(s.parts[ref][0], p)) for _, mem in s.expect for ref, p in mem}
    net_file = os.path.join(HERE, "kiln.net")
    subprocess.run([KICAD_CLI, "sch", "export", "netlist", "-o", net_file, os.path.join(HERE, "kiln.kicad_sch")],
                   check=True, capture_output=True)
    text = open(net_file, encoding="utf-8").read()
    os.remove(net_file)
    out = []
    for chunk in re.split(r"\(net\s*\(code", text[text.index("(nets"):])[1:]:
        nodes = [n for n in re.findall(r'\(ref\s+"([^"]+)"\)\s*\(pin\s+"([^"]+)"\)', chunk) if not n[0].startswith("#")]
        if len(nodes) > 1:
            out += [f"{r} pin {p} is connected but not in any intended net" for r, p in nodes if (r, p) not in expected]
    return out


if __name__ == "__main__":
    import sys
    sheet = build()
    if "--generate" in sys.argv:
        write(sheet)
    problems = check(sheet) + extra_connections(sheet)
    if problems:
        print("CONNECTION PROBLEMS:")
        for p in problems:
            print("  " + p)
        raise SystemExit(1)
    done = "wrote hardware/kiln.kicad_sch; " if "--generate" in sys.argv else ""
    print(f"{done}{len(sheet.expect)} intended nets verified against the KiCad netlist, no stray connections")

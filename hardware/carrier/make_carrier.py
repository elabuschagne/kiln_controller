"""Writes the carrier board's KiCad project: hardware/carrier/carrier.kicad_sch,
its symbol library, the custom footprints (carrier.pretty) and the library tables.

    python hardware/carrier/make_carrier.py            (write, then check)
    python hardware/carrier/make_carrier.py --check    (check only)

Add --ato for the variant with standard (ATO) blade fuse holders: it is written
as carrier_ato.kicad_sch and carrier_ato.kicad_pro beside this one.

The carrier replaces proto boards A, B and C with one through-hole board. The
ESP32 DevKit, the TCA9548A and the INA226 breakouts plug into sockets as now,
the XY-MOS modules and the buck stay off the board. Power arrives and leaves on
XT30 (12 V), signals on JST-XH, and the buck's leads solder into pads with a
strain relief. Pins are joined by net labels, so the netlist is the design:
the check exports it with kicad-cli and compares every net with NETS below.

Unlike hardware/kiln.kicad_sch this schematic is generated, not laid out by
hand: edit this file and run it again. Once the PCB layout has started, keep
the reference designators stable so KiCad can update the board from it.
"""
import os
import re
import subprocess
import sys
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
KICAD_CLI = r"C:\Program Files\KiCad\10.0\bin\kicad-cli.exe"
ROOT_UUID = "3c1f7a52-8e44-4b0d-9a61-2f5d7c3b9e10"
G = 2.54
LIB = "carrier"
# Variants differ only in the fuse holders: the project name says which.
FUSE_HOLDERS = {
    "carrier": "Fuse:Fuseholder_Blade_Mini_Keystone_3568",               # mini (ATM) blade fuses
    "carrier_ato": "Fuse:FuseHolder_Blade_ATO_Littelfuse_FLR_178.6165",  # standard (ATO) blade fuses
}
NAME = "carrier_ato" if "--ato" in sys.argv else "carrier"


def uid():
    return str(uuid.uuid4())


def q(v):
    return round(v * 100) / 100


def font(size=1.27, hide=False, justify=None):
    j = f" (justify {justify})" if justify else ""
    h = " (hide yes)" if hide else ""
    return f"(effects (font (size {size} {size})){j}{h})"


# ------------------------------------------------------------------ symbols
# type: (reference prefix, left pins, right pins, body width, description)
# pins: (number, name)
ESP_LEFT = ["EN", "VP", "VN", "D34", "D35", "D32", "D33", "D25", "D26", "D27", "D14", "D12", "D13", "GND", "VIN"]
ESP_RIGHT = ["D23", "D22", "TX0", "RX0", "D21", "D19", "D18", "D5", "TX2", "RX2", "D4", "D2", "D15", "GND", "3V3"]
TCA_LEFT = ["VIN", "GND", "SDA", "SCL", "RST", "A0", "A1", "A2", "SD0", "SC0", "SD1", "SC1"]
TCA_RIGHT = ["SC7", "SD7", "SC6", "SD6", "SC5", "SD5", "SC4", "SD4", "SC3", "SD3", "SC2", "SD2"]
INA = ["IN+", "IN-", "VBS", "ALE", "SCL", "SDA", "GND", "VCC"]


def numbered(names, start=1):
    return [(str(start + i), n) for i, n in enumerate(names)]


TYPES = {
    "ESP32_DEVKIT": ("U", numbered(ESP_LEFT), numbered(ESP_RIGHT, 16), 17.78,
                     "ESP32 DevKit V1, 30 pins, USB-C, in two 15-pin sockets 25.4 mm apart"),
    "TCA9548A_BRK": ("U", numbered(TCA_LEFT), numbered(TCA_RIGHT, 13), 15.24,
                     "TCA9548A I2C multiplexer breakout in two 12-pin sockets 17.78 mm apart (as on proto board B)"),
    "INA226_BRK": ("U", numbered(INA[:4]), numbered(INA[4:], 5), 12.7,
                   "INA226 breakout in one 8-pin socket (as on proto board C); its R100 shunt removed"),
    "REG_SIP3": ("U", [("1", "VIN"), ("2", "GND")], [("3", "VOUT")], 10.16,
                 "7805-pinout switching regulator, SIP-3 (Recom R-78E5.0-1.0, Traco TSR 1-2450): the drop-in low-standby buck"),
    "XT30": ("J", [], [("2", "+"), ("1", "-")], 5.08, "AMASS XT30 PCB connector, horizontal"),
    "WIRE2": ("W", [], [("1", "+"), ("2", "-")], 5.08, "Two soldered wire pads with a zip-tie strain relief"),
    "FUSE": ("F", [("1", "~")], [("2", "~")], 5.08, "Mini blade fuse in a PCB holder (Keystone 3568)"),
    "DIODE": ("D", [("1", "K")], [("2", "A")], 5.08, "Diode, through hole"),
    "RES": ("R", [("1", "~")], [("2", "~")], 5.08, "Resistor, through hole"),
    "CAP": ("C", [("1", "+")], [("2", "-")], 5.08, "Electrolytic capacitor"),
    "JUMPER": ("JP", [("1", "~")], [("2", "~")], 5.08, "Solder jumper, open"),
    "TP": ("TP", [("1", "~")], [], 5.08, "Test point"),
    "HOLE": ("H", [], [], 5.08, "M3 mounting hole"),
}
for n in (2, 3, 4, 6):
    TYPES[f"XH{n}"] = ("J", [], [(str(i + 1), "~") for i in range(n)], 5.08, f"JST-XH {n}-pin header, vertical")

FP_XH = {n: f"Connector_JST:JST_XH_B{n}B-XH-A_1x0{n}_P2.50mm_Vertical" for n in (2, 3, 4, 6)}
FP = {
    "esp": f"{LIB}:ESP32_DevKit_30_Socket",
    "tca": f"{LIB}:TCA9548A_Breakout_Socket",
    "ina": f"{LIB}:INA226_Breakout_Socket",
    "wire": f"{LIB}:WirePads_2_StrainRelief",
    "xt30m": "Connector_AMASS:AMASS_XT30PW-M_1x02_P2.50mm_Horizontal",
    "xt30f": "Connector_AMASS:AMASS_XT30PW-F_1x02_P2.50mm_Horizontal",
    "fuse": FUSE_HOLDERS[NAME],
    "do201": "Diode_THT:D_DO-201AD_P15.24mm_Horizontal",
    "do15": "Diode_THT:D_DO-15_P10.16mm_Horizontal",
    "do41": "Diode_THT:D_DO-41_SOD81_P10.16mm_Horizontal",
    "res": "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P10.16mm_Horizontal",
    "cap10": "Capacitor_THT:CP_Radial_D10.0mm_P5.00mm",
    "cap6": "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm",
    "sip3": "Connector_PinSocket_2.54mm:PinSocket_1x03_P2.54mm_Vertical",
    "jumper": "Jumper:SolderJumper-2_P1.3mm_Open_RoundedPad1.0x1.5mm",
    "tp": "TestPoint:TestPoint_THTPad_D2.0mm_Drill1.0mm",
    "hole": "MountingHole:MountingHole_3.2mm_M3",
}

# ------------------------------------------------------------------ the board
# ref: (type, value, footprint, {pin number: net}, dnp, group)
# Pins left out are not connected (no-connect flag).
P = {}


def part(ref, typ, value, fp, nets, dnp=False, group=""):
    P[ref] = (typ, value, fp, nets, dnp, group)


esp = {"D34": "IO34", "D35": "IO35", "D32": "PWM_MIX", "D33": "IO33", "D25": "PWM_R", "D26": "PWM_L",
       "D27": "PWM_SPARE", "D14": "SCL2", "D13": "SDA2", "GND": "GND", "VIN": "+5V",
       "D23": "IO23", "D22": "SCL", "D21": "SDA", "D19": "IO19", "D18": "IO18", "TX2": "IO17", "RX2": "IO16",
       "D4": "DHT", "3V3": "+3V3"}
nets = {}
for num, name in numbered(ESP_LEFT) + numbered(ESP_RIGHT, 16):
    if name in esp:
        nets[num] = esp[name]
part("U1", "ESP32_DEVKIT", "ESP32 DevKit V1 30-pin", FP["esp"], nets, group="logic")

tca = {"VIN": "+3V3", "GND": "GND", "SDA": "SDA", "SCL": "SCL"}
for ch in range(5):
    tca[f"SC{ch}"] = f"SC{ch}"
    tca[f"SD{ch}"] = f"SD{ch}"
nets = {num: tca[name] for num, name in numbered(TCA_LEFT) + numbered(TCA_RIGHT, 13) if name in tca}
part("U2", "TCA9548A_BRK", "TCA9548A breakout (0x70)", FP["tca"], nets, group="logic")

ina = {"IN+": "SENSE_P", "IN-": "SENSE_N", "VBS": "VBS", "SCL": "SCL2", "SDA": "SDA2", "GND": "GND", "VCC": "+3V3"}
part("U3", "INA226_BRK", "INA226 breakout (0x40)", FP["ina"],
     {num: ina[name] for num, name in numbered(INA) if name in ina}, group="logic")

# 12 V in, protection, fan outputs.
part("J1", "XT30", "12V IN (XT30 male)", FP["xt30m"], {"2": "+12V", "1": "GND"}, group="power")
part("D1", "DIODE", "1N5408 reverse crowbar", FP["do201"], {"1": "+12V", "2": "GND"}, group="power")
part("D2", "DIODE", "P6KE20A TVS", FP["do15"], {"1": "+12V", "2": "GND"}, group="power")
part("C1", "CAP", "470uF 25V", FP["cap10"], {"1": "+12V", "2": "GND"}, group="power")
for i, (what, net) in enumerate([("LEFT", "FAN_L"), ("RIGHT", "FAN_R"), ("MIX", "FAN_MIX"), ("SPARE", "FAN_SPARE")]):
    part(f"F{i + 1}", "FUSE", "3A", FP["fuse"], {"1": "+12V", "2": f"+12V_{net}"}, group="power")
    part(f"J{i + 2}", "XT30", f"FAN {what} 12V (XT30 female)", FP["xt30f"], {"2": f"+12V_{net}", "1": "GND"},
         group="power")
# Buck: the current one on soldered leads, or the drop-in SIP-3 regulator.
part("F5", "FUSE", "2A", FP["fuse"], {"1": "+12V", "2": "BUCK_IN"}, group="power")
part("W1", "WIRE2", "BUCK IN leads", FP["wire"], {"1": "BUCK_IN", "2": "GND"}, group="power")
part("W2", "WIRE2", "BUCK OUT 5V leads", FP["wire"], {"1": "5V_BUCK", "2": "GND"}, group="power")
part("U4", "REG_SIP3", "R-78E5.0-1.0 (fit instead of W1/W2)", FP["sip3"],
     {"1": "BUCK_IN", "2": "GND", "3": "5V_BUCK"}, dnp=True, group="power")
part("D3", "DIODE", "1N5817", FP["do41"], {"1": "+5V", "2": "5V_BUCK"}, group="power")
part("C2", "CAP", "47uF 10V", FP["cap6"], {"1": "+5V", "2": "GND"}, group="power")

# Fan switch triggers to the XY-MOS modules.
for i, (what, net) in enumerate([("LEFT", "PWM_L"), ("RIGHT", "PWM_R"), ("MIX", "PWM_MIX"), ("SPARE IO27", "PWM_SPARE")]):
    part(f"J{i + 6}", "XH2", f"XY-MOS {what}: PWM, GND", FP_XH[2], {"1": net, "2": "GND"}, group="signal")
# Sensors on multiplexer channels 0-4.
for ch, what in enumerate(["outside", "kiln", "hotbox", "spare", "spare"]):
    part(f"J{10 + ch}", "XH4", f"S{ch} {what}: 3V3, GND, SCL, SDA", FP_XH[4],
         {"1": "+3V3", "2": "GND", "3": f"SC{ch}", "4": f"SD{ch}"}, group="signal")
part("J15", "XH4", "I2C2 expansion: 3V3, GND, SCL, SDA", FP_XH[4],
     {"1": "+3V3", "2": "GND", "3": "SCL2", "4": "SDA2"}, group="signal")
part("J16", "XH3", "SHUNT SENSE: VBS, IN+, IN-", FP_XH[3], {"1": "VBS", "2": "SENSE_P", "3": "SENSE_N"}, group="signal2")
part("JP1", "JUMPER", "VBS from IN- (no VBS lead)", FP["jumper"], {"1": "VBS", "2": "SENSE_N"}, group="signal2")
part("J17", "XH3", "DHT22 box: 3V3, DATA, GND", FP_XH[3], {"1": "+3V3", "2": "DHT", "3": "GND"}, group="signal2")
part("R1", "RES", "10k", FP["res"], {"1": "+3V3", "2": "DHT"}, group="signal2")
part("J18", "XH3", "IO23: 3V3, IO23, GND", FP_XH[3], {"1": "+3V3", "2": "IO23", "3": "GND"}, group="signal2")
part("J19", "XH3", "IO33 (button): 3V3, IO33, GND", FP_XH[3], {"1": "+3V3", "2": "IO33", "3": "GND"}, group="signal2")
part("J20", "XH4", "ANALOG: 3V3, A34, A35, GND", FP_XH[4], {"1": "+3V3", "2": "AIN34", "3": "AIN35", "4": "GND"},
     group="signal2")
part("R2", "RES", "1k", FP["res"], {"1": "AIN34", "2": "IO34"}, group="signal2")
part("R3", "RES", "divider", FP["res"], {"1": "IO34", "2": "GND"}, dnp=True, group="signal2")
part("R4", "RES", "1k", FP["res"], {"1": "AIN35", "2": "IO35"}, group="signal2")
part("R5", "RES", "divider", FP["res"], {"1": "IO35", "2": "GND"}, dnp=True, group="signal2")
part("J21", "XH6", "EXP/TACH: 3V3, IO16-19, GND", FP_XH[6],
     {"1": "+3V3", "2": "IO16", "3": "IO17", "4": "IO18", "5": "IO19", "6": "GND"}, group="signal2")
part("R6", "RES", "4.7k", FP["res"], {"1": "+3V3", "2": "SDA"}, dnp=True, group="signal2")
part("R7", "RES", "4.7k", FP["res"], {"1": "+3V3", "2": "SCL"}, dnp=True, group="signal2")

for i, net in enumerate(["+12V", "+5V", "+3V3", "GND"]):
    part(f"TP{i + 1}", "TP", net, FP["tp"], {"1": net}, group="misc")
for i in range(4):
    part(f"H{i + 1}", "HOLE", "M3", FP["hole"], {}, group="misc")

# Every net as it must come out of KiCad: built from the table above, then
# compared with the exported netlist (catches a label typo joining or
# splitting nets).
NETS = {}
for ref, (typ, value, fp, nets_, dnp, group) in P.items():
    for num, net in nets_.items():
        NETS.setdefault(net, set()).add((ref, num))


# ------------------------------------------------------------------ writing
def pin_list(typ):
    _, left, right, w, _ = TYPES[typ]
    rows = max(len(left), len(right), 1)
    h = rows * G + G
    top = h / 2 - G
    out = []
    for i, (num, name) in enumerate(left):
        out.append((num, name, -(w / 2) - G, top - i * G, 0))
    for i, (num, name) in enumerate(right):
        out.append((num, name, (w / 2) + G, top - i * G, 180))
    return out, w, h


def lib_symbol(typ, prefix=True):
    name = f"{LIB}:{typ}" if prefix else typ
    ref, left, right, w, desc = TYPES[typ]
    pins, w, h = pin_list(typ)
    hide_names = all(n == "~" for _, n in left + right) or typ in ("XT30", "WIRE2")
    lines = [f'(symbol "{name}" (pin_names (offset 0.762){" (hide yes)" if hide_names else ""}) (exclude_from_sim no) (in_bom yes) (on_board yes)',
             f'(property "Reference" "{ref}" (at 0 {q(h / 2 + 1.27)} 0) {font()})',
             f'(property "Value" "{typ}" (at 0 {q(-h / 2 - 1.27)} 0) {font()})',
             f'(property "Footprint" "" (at 0 0 0) {font(hide=True)})',
             f'(property "Datasheet" "" (at 0 0 0) {font(hide=True)})',
             f'(property "Description" "{desc}" (at 0 0 0) {font(hide=True)})',
             f'(symbol "{typ}_0_1" (rectangle (start {-w / 2} {h / 2}) (end {w / 2} {-h / 2}) (stroke (width 0.254) (type default)) (fill (type background))))',
             f'(symbol "{typ}_1_1"']
    for num, pname, x, y, ang in pins:
        lines.append(f'(pin passive line (at {q(x)} {q(y)} {ang}) (length {G}) (name "{pname}" {font()}) (number "{num}" {font()}))')
    lines += [")", ")"]
    return "\n".join(lines)


def place_all():
    """Positions in three columns by group, top to bottom. Returns ref -> (x, y)."""
    cols = {"power": [25.4, 40.64], "logic": [165.1, 40.64], "signal": [290.83, 40.64], "signal2": [416.56, 40.64],
            "misc": [165.1, 0]}
    at = {}
    for ref, (typ, *_rest) in P.items():
        group = P[ref][5]
        _, _, h = pin_list(typ)
        x, y = cols[group]
        if group == "misc":
            continue
        at[ref] = (x, q(y + h / 2))
        cols[group][1] = y + h + 10.16
    # Test points and holes in a row under the logic column.
    x, y = 120.65, cols["logic"][1] + 10.16
    for ref, (typ, *_r) in P.items():
        if P[ref][5] == "misc":
            at[ref] = (q(x), q(y))
            x += 20.32
    return at


def write():
    at = place_all()
    items = []
    for ref, (typ, value, fp, nets_, dnp, group) in P.items():
        x, y = at[ref]
        pins, w, h = pin_list(typ)
        for num, pname, px, py, ang in pins:
            ex, ey = q(x + px), q(y - py)  # pin end in sheet coordinates (y down)
            net = nets_.get(num)
            if net is None:
                items.append(f'(no_connect (at {ex} {ey}) (uuid "{uid()}"))')
                continue
            left = ang == 0
            sx = q(ex - G) if left else q(ex + G)
            items.append(f'(wire (pts (xy {ex} {ey}) (xy {sx} {ey})) (stroke (width 0) (type default)) (uuid "{uid()}"))')
            items.append(f'(label "{net}" (at {sx} {ey} {180 if left else 0}) '
                         f'{font(justify=("right bottom" if left else "left bottom"))} (uuid "{uid()}"))')
        lines = [f'(symbol (lib_id "{LIB}:{typ}") (at {x} {y} 0) (unit 1) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp {"yes" if dnp else "no"}) (uuid "{uid()}")',
                 f'(property "Reference" "{ref}" (at {x} {q(y - h / 2 - 1.27)} 0) {font()})',
                 f'(property "Value" "{value}" (at {x} {q(y + h / 2 + 1.27)} 0) {font()})',
                 f'(property "Footprint" "{fp}" (at {x} {y} 0) {font(hide=True)})',
                 f'(property "Datasheet" "" (at {x} {y} 0) {font(hide=True)})']
        lines += [f'(pin "{num}" (uuid "{uid()}"))' for num, *_ in pins]
        lines.append(f'(instances (project "{NAME}" (path "/{ROOT_UUID}" (reference "{ref}") (unit 1))))')
        lines.append(")")
        items.append("\n".join(lines))

    notes = [
        (25.4, 30.48, "POWER: 12 V from the battery bus (fused 10 A there) on J1. D1 blows that fuse if the feed is reversed;\n"
                      "D2 clamps surges. F1-F4 feed the XY-MOS modules (VIN+/VIN-); their flyback diodes stay at the modules.\n"
                      "Buck: solder the existing one's leads into W1 (in) and W2 (5 V out), or fit U4 instead. D3 lets USB and the buck coexist."),
        (165.1, 30.48, "LOGIC: modules in sockets, pinned as on proto boards A-C. The DevKit's antenna end goes at a board edge,\n"
                       "no copper under or beside it. GPIO 12, 15, 2 and 5 are boot straps: left unconnected."),
        (290.83, 30.48, "SIGNALS: JST-XH. J16 matches today's K2 harness (VBS, IN+, IN-); close JP1 only without a VBS lead.\n"
                       "R3/R5 (divider bottoms) and R6/R7 (I2C pull-ups) are not fitted by default."),
    ]
    for x, y, t in notes:
        t = t.replace("\n", "\\n")
        items.append(f'(text "{t}" (exclude_from_sim no) (at {x} {y} 0) {font(1.27, justify="left bottom")} (uuid "{uid()}"))')

    out = ['(kicad_sch (version 20231120) (generator "eeschema") (generator_version "8.0")',
           f'(uuid "{ROOT_UUID}")', '(paper "A2")',
           '(title_block (title "Kiln controller carrier board") (rev "0.1") '
           '(comment 1 "Generated by hardware/carrier/make_carrier.py; do not edit by hand"))',
           "(lib_symbols"]
    for typ in sorted({p[0] for p in P.values()}):
        out.append(lib_symbol(typ))
    out.append(")")
    out += items
    out.append('(sheet_instances (path "/" (page "1")))')
    out.append(")")
    with open(os.path.join(HERE, NAME + ".kicad_sch"), "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")

    lib = ['(kicad_symbol_lib (version 20231120) (generator "make_carrier") (generator_version "8.0")']
    lib += [lib_symbol(t, prefix=False) for t in sorted(TYPES)]
    lib.append(")")
    with open(os.path.join(HERE, "carrier.kicad_sym"), "w", encoding="utf-8") as f:
        f.write("\n".join(lib) + "\n")
    with open(os.path.join(HERE, "sym-lib-table"), "w", encoding="utf-8") as f:
        f.write('(sym_lib_table\n  (version 7)\n'
                f'  (lib (name "{LIB}")(type "KiCad")(uri "${{KIPRJMOD}}/carrier.kicad_sym")(options "")(descr "Carrier board parts"))\n)\n')
    with open(os.path.join(HERE, "fp-lib-table"), "w", encoding="utf-8") as f:
        f.write('(fp_lib_table\n  (version 7)\n'
                f'  (lib (name "{LIB}")(type "KiCad")(uri "${{KIPRJMOD}}/carrier.pretty")(options "")(descr "Carrier board footprints"))\n)\n')
    pro = os.path.join(HERE, NAME + ".kicad_pro")
    if not os.path.exists(pro):
        with open(pro, "w", encoding="utf-8") as f:
            f.write('{\n  "meta": {\n    "filename": "%s.kicad_pro",\n    "version": 1\n  }\n}\n' % NAME)
    write_footprints()


# ------------------------------------------------------------------ footprints
def fp_header(name, descr):
    return [f'(footprint "{name}" (version 20221018) (generator "make_carrier") (layer "F.Cu")',
            f'  (descr "{descr}")', '  (attr through_hole)',
            '  (fp_text reference "REF**" (at 0 -3) (layer "F.SilkS") (effects (font (size 1 1) (thickness 0.15))))',
            f'  (fp_text value "{name}" (at 0 -4.5) (layer "F.Fab") (effects (font (size 1 1) (thickness 0.15))))']


def rect(x1, y1, x2, y2, layer, width=0.12):
    return f'  (fp_rect (start {q(x1)} {q(y1)}) (end {q(x2)} {q(y2)}) (stroke (width {width}) (type solid)) (fill none) (layer "{layer}"))'


def silk_text(x, y, s, layer="F.SilkS", size=1.0):
    return f'  (fp_text user "{s}" (at {q(x)} {q(y)}) (layer "{layer}") (effects (font (size {size} {size}) (thickness 0.15))))'


def pad(num, x, y, drill=1.0, size=1.7, square=False):
    shape = "rect" if square else "circle"
    return f'  (pad "{num}" thru_hole {shape} (at {q(x)} {q(y)}) (size {size} {size}) (drill {drill}) (layers "*.Cu" "*.Mask"))'


def npth(x, y, d):
    return f'  (pad "" np_thru_hole circle (at {q(x)} {q(y)}) (size {d} {d}) (drill {d}) (layers "*.Cu" "*.Mask"))'


def write_footprints():
    d = os.path.join(HERE, "carrier.pretty")
    os.makedirs(d, exist_ok=True)
    fps = {}

    # ESP32 DevKit V1 30-pin: pin 1 (EN) at the origin, left row down, right row
    # 25.4 mm across. Body about 28.3 x 51.5 mm, antenna end up: MEASURE before
    # fixing the board edge.
    lines = fp_header("ESP32_DevKit_30_Socket", "ESP32 DevKit V1 30-pin in two 1x15 female sockets, rows 25.4 mm apart; antenna end up")
    for i in range(15):
        lines.append(pad(str(i + 1), 0, i * G, square=(i == 0)))
        lines.append(pad(str(i + 16), 25.4, i * G))
    lines.append(rect(-1.45, -10.2, 26.85, 41.3, "F.Fab", 0.1))
    lines.append(rect(-1.7, -10.45, 27.1, 41.55, "F.CrtYd", 0.05))
    lines.append(rect(-1.45, -10.2, 26.85, -3.5, "Dwgs.User", 0.1))
    lines.append(silk_text(12.7, -6.8, "ANTENNA: board edge, no copper", "Dwgs.User", 0.8))
    lines.append(rect(-1.3, -1.3, 1.3, 36.86, "F.SilkS"))
    lines.append(rect(24.1, -1.3, 26.7, 36.86, "F.SilkS"))
    lines.append(silk_text(3.2, 0, "EN"))
    lines.append(silk_text(3.4, 35.56, "VIN"))
    lines.append(silk_text(22.0, 35.56, "3V3"))
    lines.append(silk_text(12.7, 38.8, "USB"))
    fps["ESP32_DevKit_30_Socket"] = lines

    # TCA9548A: as on proto board B (module turned round, VIN top left).
    lines = fp_header("TCA9548A_Breakout_Socket", "TCA9548A breakout in two 1x12 female sockets 17.78 mm apart, VIN top left as on proto board B")
    for i in range(12):
        lines.append(pad(str(i + 1), 0, i * G, square=(i == 0)))
        lines.append(pad(str(i + 13), 17.78, i * G))
    lines.append(rect(-1.52, -1.52, 19.3, 29.46, "F.Fab", 0.1))
    lines.append(rect(-1.77, -1.77, 19.55, 29.71, "F.CrtYd", 0.05))
    lines.append(rect(-1.3, -1.3, 1.3, 29.24, "F.SilkS"))
    lines.append(rect(16.48, -1.3, 19.08, 29.24, "F.SilkS"))
    lines.append(silk_text(3.4, 0, "VIN"))
    lines.append(silk_text(14.4, 0, "SC7"))
    fps["TCA9548A_Breakout_Socket"] = lines

    # INA226: one row of 8 (IN+ ... VCC), module body above the row.
    lines = fp_header("INA226_Breakout_Socket", "INA226 breakout in one 1x8 female socket, body above the row, as on proto board C")
    for i in range(8):
        lines.append(pad(str(i + 1), i * G, 0, square=(i == 0)))
    lines.append(rect(-2.03, -21.34, 22.35, 1.52, "F.Fab", 0.1))
    lines.append(rect(-2.28, -21.59, 22.6, 1.77, "F.CrtYd", 0.05))
    lines.append(rect(-1.3, -1.3, 19.08, 1.3, "F.SilkS"))
    lines.append(silk_text(0, 2.6, "IN+"))
    lines.append(silk_text(17.78, 2.6, "VCC"))
    fps["INA226_Breakout_Socket"] = lines

    # Two wire pads 5.08 mm apart for 18-20 AWG, and two holes for a zip tie
    # round the pair 6 mm further on.
    lines = fp_header("WirePads_2_StrainRelief", "Two solder pads for wire leads (1.3 mm holes) with zip-tie holes for strain relief")
    lines.append(pad("1", 0, 0, drill=1.3, size=2.6, square=True))
    lines.append(pad("2", 5.08, 0, drill=1.3, size=2.6))
    lines.append(npth(-2.8, 6.0, 2.2))
    lines.append(npth(7.88, 6.0, 2.2))
    lines.append(rect(-4.4, -1.8, 9.48, 7.6, "F.CrtYd", 0.05))
    lines.append(silk_text(0, -2.4, "+"))
    lines.append(silk_text(5.08, -2.4, "-"))
    fps["WirePads_2_StrainRelief"] = lines

    for name, lines in fps.items():
        with open(os.path.join(d, name + ".kicad_mod"), "w", encoding="utf-8") as f:
            f.write("\n".join(lines + [")"]) + "\n")


# ------------------------------------------------------------------ checking
def read_netlist():
    """KiCad's own netlist of the schematic.

    Returns ({net name as KiCad names it, such as "/+12V" or
    "unconnected-(U1-EN-Pad1)": {(ref, pin)}}, {ref: symbol uuid}).
    make_carrier_pcb.py builds the board from this, so the board matches the
    schematic exactly and Update PCB from Schematic works on it."""
    path = os.path.join(HERE, NAME + ".net")
    subprocess.run([KICAD_CLI, "sch", "export", "netlist", "-o", path, os.path.join(HERE, NAME + ".kicad_sch")],
                   check=True, capture_output=True)
    text = open(path, encoding="utf-8").read()
    os.remove(path)
    nets = {}
    for chunk in re.split(r"\(net\s*\(code", text[text.index("(nets"):])[1:]:
        name = re.search(r'\(name\s+"([^"]*)"', chunk).group(1)
        nets[name] = set(re.findall(r'\(ref\s+"([^"]+)"\)\s*\(pin\s+"([^"]+)"\)', chunk))
    uuids = {}
    for chunk in re.split(r"\(comp\s*\(ref", text[text.index("(components"):text.index("(libparts")])[1:]:
        ref = re.match(r'\s*"([^"]+)"', chunk).group(1)
        uuids[ref] = re.findall(r'\(tstamps\s+"([0-9a-f-]{36})"\)', chunk)[-1]
    return nets, uuids


def export_netlist():
    """Nets with two or more pins, named as in the part table."""
    nets, _ = read_netlist()
    return {name.lstrip("/"): nodes for name, nodes in nets.items() if not name.startswith("unconnected-")}


def check():
    got = export_netlist()
    problems = []
    for net, members in NETS.items():
        if got.get(net) != members:
            problems.append(f"{net}: expected {sorted(members)}, got {sorted(got.get(net, []))}")
        if len(members) < 2:
            problems.append(f"{net}: only one pin")
    for net, members in got.items():
        if net not in NETS and len(members) > 1:
            problems.append(f"unexpected net {net}: {sorted(members)}")
    return problems


if __name__ == "__main__":
    if "--check" not in sys.argv:
        write()
    problems = check()
    if problems:
        print("NET PROBLEMS:")
        for p in problems:
            print("  " + p)
        raise SystemExit(1)
    print(f"{len(P)} parts, {len(NETS)} nets: the KiCad netlist matches the table")

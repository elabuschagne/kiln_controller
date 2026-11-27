"""Exports the fabrication files for the carrier board and zips them for upload.

    python hardware/carrier/export_gerbers.py [board.kicad_pcb]

It runs DRC first and stops unless the board is clean (no violations, nothing
unconnected, matching the schematic). Then it writes the Gerbers and the
Excellon drill files (plated and non-plated holes separately, millimetres)
into gerbers/<board name>/ and zips them as gerbers/<board name>.zip, which
JLCPCB and PCBWay take as is. The file names use the Protel extensions
(.GTL, .GBL, ...) that both expect.

Order: 2 layers, 1.6 mm FR-4, 1 oz copper, HASL (lead-free if you prefer).
The board has no SMD parts, so there is no paste layer and no assembly file.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
CLI = r"C:/Program Files/KiCad/10.0/bin/kicad-cli.exe"
LAYERS = "F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,Edge.Cuts"


def run(*args):
    r = subprocess.run([CLI, *args], capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(f"kicad-cli {args[0]} {args[1]} failed:\n{r.stdout}{r.stderr}")


def drc_clean(pcb):
    with tempfile.TemporaryDirectory() as tmp:
        report = os.path.join(tmp, "drc.json")
        run("pcb", "drc", "--format", "json", "--schematic-parity", "--refill-zones", "-o", report, pcb)
        d = json.load(open(report, encoding="utf-8"))
    problems = [v["description"] for v in d["violations"]]
    problems += [f"unconnected: {[i['description'] for i in v['items']]}" for v in d["unconnected_items"]]
    problems += [f"schematic parity: {v['description']}" for v in d.get("schematic_parity", [])]
    return problems


def main():
    pcb = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "carrier.kicad_pcb"))
    name = os.path.splitext(os.path.basename(pcb))[0]
    problems = drc_clean(pcb)
    if problems:
        print("DRC is not clean, so no Gerbers were written:")
        for p in problems[:30]:
            print("  " + p)
        raise SystemExit(1)

    out = os.path.join(HERE, "gerbers", name)
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    run("pcb", "export", "gerbers", "-l", LAYERS, "--subtract-soldermask", "-o", out, pcb)
    run("pcb", "export", "drill", "--format", "excellon", "-u", "mm", "--excellon-separate-th",
        "--generate-map", "--map-format", "gerberx2", "-o", out, pcb)

    zpath = os.path.join(HERE, "gerbers", name + ".zip")
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted(os.listdir(out)):
            z.write(os.path.join(out, f), f)
    files = sorted(os.listdir(out))
    print(f"DRC clean; wrote {len(files)} files to {out}")
    for f in files:
        print("  " + f)
    print(f"upload: {zpath}")


if __name__ == "__main__":
    main()

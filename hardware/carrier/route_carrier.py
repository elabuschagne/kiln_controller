"""Autoroutes carrier.kicad_pcb with Freerouting, then fills the ground planes.

Run with KiCad's own Python, after make_carrier_pcb.py:

    "C:/Program Files/KiCad/10.0/bin/python.exe" hardware/carrier/route_carrier.py path/to/freerouting-1.9.0.jar [passes] [--ato]

Freerouting 1.9.0 runs on Java 17; later versions need Java 21. It is not kept
in the repository: download it from https://github.com/freerouting/freerouting/releases.

Ground is routed as tracks too, so it never depends on the pours alone.
The track widths and clearances come from the net classes in carrier.kicad_pro
(Power12 2 mm, Power5 1 mm, Ground 1 mm, signals 0.3 mm). The routed board
replaces carrier.kicad_pcb. The exchange files (carrier.dsn, carrier.ses) are
deleted afterwards.
"""
import os
import subprocess
import sys

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
NAME = "carrier_ato" if "--ato" in sys.argv else "carrier"
PCB = os.path.join(HERE, NAME + ".kicad_pcb")


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    args = [a for a in sys.argv[1:] if a != "--ato"]
    jar = args[0]
    passes = args[1] if len(args) > 1 else "40"
    dsn = os.path.join(HERE, NAME + ".dsn")
    ses = os.path.join(HERE, NAME + ".ses")

    # Freerouting treats copper zones as planes and then routes nothing to
    # ground, leaving it to the pours, which other tracks cut into islands.
    # Hide the ground pours from it so that every ground pin gets a real
    # track; the pours are filled over the top afterwards as extra copper.
    plain = pcbnew.LoadBoard(PCB)
    pours = [z for z in plain.Zones() if not z.GetIsRuleArea()]
    for z in pours:  # keep the list alive: Python must not free removed zones
        plain.Remove(z)
    if not pcbnew.ExportSpecctraDSN(plain, dsn):
        raise SystemExit("DSN export failed")
    if os.path.exists(ses):
        os.remove(ses)
    subprocess.run(["java", "-jar", jar, "-de", dsn, "-do", ses, "-mp", passes], check=True)
    if not os.path.exists(ses):
        raise SystemExit("Freerouting wrote no session file")

    board = pcbnew.LoadBoard(PCB)
    if not pcbnew.ImportSpecctraSES(board, ses):
        raise SystemExit("session import failed")
    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    pcbnew.SaveBoard(PCB, board)
    for f in (dsn, ses):
        os.remove(f)
    tracks = [t for t in board.GetTracks() if t.Type() == pcbnew.PCB_TRACE_T]
    vias = [t for t in board.GetTracks() if t.Type() == pcbnew.PCB_VIA_T]
    print(f"routed: {len(tracks)} track segments, {len(vias)} vias; zones filled")


if __name__ == "__main__":
    main()

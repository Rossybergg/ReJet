"""Does ReJet's memory keep growing? Tours the same areas over and over (REJET_TOUR) and compares each area's
`memory:` line between laps: what a first visit loads is expected, what every later lap adds is a leak.

  python tools/memory_tour.py [--minutes 12] [--every 30] [--areas 110,120,230] [--game <folder>]

A game window opens (no sound, nothing to press). It uses the release gate's empty hard disk, so no real save is
touched. The numbers are read from build/loader/loader.log, which keeps the whole run.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

import release_check as gate

LINE = re.compile(r"memory: (\w+), stage (-?\d+): in use (\d+) MB, address space free (\d+) MB \(largest (\d+) MB\); "
                  r"resources (\d+) made \((\d+) MB\), (\d+) freed \((\d+) MB\); textures (\d+) \((\d+) MB\)")
COLUMNS = ("in use", "free", "largest", "made", "made MB", "freed", "freed MB", "textures", "tex MB")


def parse(log):
    """[(why, stage, the numbers in COLUMNS' order)]"""
    return [(m[1], int(m[2]), [int(v) for v in m.groups()[2:]]) for m in LINE.finditer(log)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--minutes", type=float, default=12)
    ap.add_argument("--every", type=int, default=30, help="seconds in each area")
    ap.add_argument("--areas", default="110,120,230", help="mission files (the debug menu's Area list)")
    ap.add_argument("--game", help="folder with the game's default.xbe")
    args = ap.parse_args()
    seconds = int(args.minutes * 60)
    os.makedirs(gate.GATE_APPDATA, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        ini = os.path.join(tmp, "rejet.ini")
        with open(ini, "w") as f:
            f.write(gate.SETTINGS)
        env = dict(os.environ, REJET_INI=ini, REJET_INPUT=gate.route(), REJET_TOUR=args.areas,
                   REJET_TOUREVERY=str(args.every), REJET_SKIPWARNING="1",
                   REJET_PLAYERTOOLS="nodamage",  # a game over in a fight would end the tour
                   LOCALAPPDATA=gate.GATE_APPDATA)
        r = subprocess.run([os.path.join(gate.BUILD, "ReJet.exe"), os.path.join(gate.find_game(args.game), "default.xbe"),
                            str(seconds)], cwd=gate.BUILD, env=env, timeout=seconds + 120)
    with open(os.path.join(gate.BUILD, "loader.log"), errors="replace") as f:
        log = f.read()
    fatal = [l for l in log.splitlines() if l.startswith(("stop:", "EXCEPTION"))]
    print(f"exit code {r.returncode}{', ' + fatal[0] if fatal else ''}")
    visits = {}
    for why, stage, v in parse(log):
        if why == "area":
            visits.setdefault(stage, []).append(v)
    print("stage lap " + " ".join(f"{c:>8}" for c in COLUMNS))
    for stage, rows in sorted(visits.items()):
        for lap, v in enumerate(rows, 1):
            print(f"{stage:5} {lap:3} " + " ".join(f"{n:8}" for n in v))
        if len(rows) >= 3:  # the first lap loads everything once; growth counts from the second
            per = [(b - a) / (len(rows) - 2) for a, b in zip(rows[1], rows[-1])]
            print("  a lap   " + " ".join(f"{n:+8.1f}" for n in per))
    return 1 if fatal or r.returncode else 0


if __name__ == "__main__":
    sys.exit(main())

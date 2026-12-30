"""The release gate's functional runs (release_check.py step 5, tests/README.md): the US disc, a save and load, and
memory over many area changes. Each plays in a folder and hard disk of its own under tests/local/runs, so they run two
at a time (three load too slowly for the scripted routes) and no player's save is touched.

    python tools/release_runs.py [us] [save] [memory] [--game <folder>]      (all three by default)
"""
import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys

import release_check as gate

RUNS = os.path.join(gate.LOCAL, "runs")
US_GAME = os.path.join(gate.ROOT, "orig", "us", "game")
SAVE = os.path.join(gate.LOCAL, "gate_save")  # 49470018\\...: a real save whose Game File 3 loads into the Garage
SAVE_DATA = os.path.join("49470018", "99271B32E8BB", "JSRFDATA.SAV")
READ = re.compile(r"achievements: read: save \d+, mission (\d+), chapter (\d+), characters (\w+), souls (\d+)/\d+, story 1")
MEMORY = re.compile(r"memory: area, stage (-?\d+): in use (\d+) MB, .*?resources (\d+) made .*?, (\d+) freed .*?"
                    r"textures (\d+)")
TOUR_AREAS = "110,3110,230"  # Dogenzaka Hill, Shibuya Terminal, Chuo Street
TOUR_EVERY = 14              # the area's memory line comes 10 s after it loads
TOUR_SECONDS = 260
MB_A_VISIT = 5.0             # before the fix each visit kept about 25 MB (0.10.1), since then 0 to 1


def play(name, game, seconds, presses, save=None, **env):
    """One run in tests/local/runs/<name>, with a copy of the saves in `save`. (exit code, log)"""
    folder = os.path.join(RUNS, name)
    udata = os.path.join(folder, "app", "rejet", "hdd", "Partition1", "UDATA")
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(udata)
    for f in ("ReJet.exe", "rejet.dll", "SDL3.dll"):
        shutil.copy2(os.path.join(gate.BUILD, f), folder)
    if save:
        shutil.copytree(os.path.join(save, "49470018"), os.path.join(udata, "49470018"))
    with open(os.path.join(folder, "rejet.ini"), "w") as f:
        f.write(gate.SETTINGS.replace("WindowHeight=720", "WindowHeight=480"))
    env = dict(os.environ, REJET_INI=os.path.join(folder, "rejet.ini"), REJET_INPUT=presses, REJET_SKIPWARNING="1",
               LOCALAPPDATA=os.path.join(folder, "app"), **env)
    r = subprocess.run([os.path.join(folder, "ReJet.exe"), os.path.join(game, "default.xbe"), str(seconds)],
                       cwd=folder, env=env, timeout=seconds + 90)
    with open(os.path.join(folder, "loader.log"), errors="replace") as f:
        return r.returncode, f.read()


def trouble(code, log):
    """What went wrong in a run, or None."""
    fatal = [l for l in log.splitlines() if l.startswith(("stop:", "EXCEPTION"))] + gate.music_trouble(log)
    if fatal:
        return fatal[0]
    return None if code == 0 and "timeout: stopping" in log else f"it ended early (exit code {code})"


def us_route():
    """Start and A in turn from 8.5 to 28 s, then A and forward: its logos and new game take longer than the PAL disc's."""
    ev = [f"{8.5 + i / 2:g}:{'a' if i % 2 == 0 else 'start'}" for i in range(39)]
    ev += [f"{28 + i / 2:g}:a" for i in range(14)] + [f"{t}:a" for t in range(35, 80, 3)]
    ev += [f"{40 + i / 5:.1f}:{'ls_left' if i % 25 > 20 else 'ls_up'}" for i in range(190)]
    return ",".join(ev)


def check_us(_game):
    """[(name, passed, detail)]: the US disc boots, starts a new game and skates in Shibuya Terminal."""
    if not os.path.isfile(os.path.join(US_GAME, "default.xbe")):
        return [("the US disc", False, "no US game in orig/us/game (release_check.py --skip-runs leaves these runs out)")]
    code, log = play("us", US_GAME, 80, us_route(), REJET_JUMP="3110")
    bad = trouble(code, log)
    with open(gate.UNIMPLEMENTED) as f:
        known = {l.strip() for l in f if l.strip() and not l.startswith("#")}
    new = sorted(gate.unimplemented(log) - known)
    jumped = log.partition("area jump to mission 3110 (")[2]
    draws = [int(n) for n in re.findall(r"d3d: frame \d+ at vblank \d+ .*?draws (\d+)", jumped)]
    return [("US disc: no crash", not bad, bad or ""),
            ("US disc: it is the NTSC-U disc", "disc: NTSC-U" in log, ""),
            ("US disc: reached Shibuya Terminal", "area: stage 10" in jumped and max(draws, default=0) > 60000,
             f"up to {max(draws, default=0) // 600} draws a frame"),
            ("US disc: no new unimplemented functions", not new, ", ".join(new))]


def load_route(start=24):
    """A through the logos (it does nothing at the title), Start, Down to Load Game, Down twice to Game File 3, Left to
    Yes (it starts on No), then Left to Rhyth and A through the character select. The user's own route, 2026-12-29.
    The title only takes Start in parts of its looping animation, about 60 to 150 frames at a time (0.10.3 and by hand
    too), so play_loaded() tries it at different moments."""
    ev = [f"{t / 2:g}:a" for t in range(2, 41)]
    ev += [f"{start}:start", "29:down", "30.5:a", "34.5:down", "36:down", "37.5:a", "39.5:left", "41:a"]
    return ev + ["46.5:left", "48:a", "51.5:a"]


# From the Garage's first moments, as the user pressed it (REJET_INPUTLOG, 2026-12-29), in seconds and held for: skate
# up to Roboy, talk (RT), then their menu's Save, Game File 3, Yes, done. Saving is only possible through them. The
# walk is one full push of the stick, as the log doesn't say how far it was pushed: 0.3 to 0.5 s stop beside Roboy,
# 0.6 goes past.
ROBOY = ((0, "ls_up", 0.40), (2.97, "rt", 0.12), (4.22, "a", 0.20),
         (4.59, "a", 0.16), (7.09, "a", 0.09), (8.05, "a", 0.17), (9.23, "down", 0.16), (9.51, "down", 0.11),
         (9.79, "a", 0.14), (10.23, "left", 0.12), (10.72, "a", 0.16), (13.17, "a", 0.06))
GARAGE_S = 57.0


def save_route(start=24):
    return load_route(start) + [f"{GARAGE_S + t:.2f}:{b}/{held}" for t, b, held in ROBOY]


def progress(log):
    """The story progress the last loaded save holds: (mission, chapter, characters, souls), or None."""
    found = READ.findall(log)
    return found[-1] if found else None


def play_loaded(name, game, seconds, route, save):
    """play(), pressing Start at another moment when the title ignored it: then no save is ever loaded."""
    for start in (24, 22.5, 25.5, 27):
        code, log = play(name, game, seconds, ",".join(route(start)), save=save)
        if trouble(code, log) or progress(log):
            break
    return code, log


def writes(log):
    return len(re.findall(r"JSRFDATA\.SAV' -> .*?access 40100080", log))


def check_save(game):
    """Loads a real save, saves over it through Roboy, starts again and loads what was written."""
    if not os.path.isfile(os.path.join(SAVE, SAVE_DATA)):
        return [("save and load", False, "no save in tests/local/gate_save (tests/README.md)")]
    data = os.path.join(RUNS, "save", "app", "rejet", "hdd", "Partition1", "UDATA", SAVE_DATA)
    code, log = play_loaded("save", game, 76, save_route, SAVE)
    bad, before = trouble(code, log), progress(log)
    garage = log.rpartition(r"\Z:\Media\Stage\Stg00_.bin")[2]
    out = [("save: no crash", not bad, bad or ""),
           ("save: the save loads", before is not None and before[1] != "1", f"mission, chapter, characters, souls {before}"),
           ("save: talked to Roboy", "SaveMeta.xbx" in garage, "the save screen looks at the saves")]
    with open(os.path.join(SAVE, SAVE_DATA), "rb") as a, open(data, "rb") as b:
        old, new = a.read(), b.read()
    written = os.path.join(RUNS, "written", "49470018")  # apart from "save", in case that is played again
    shutil.rmtree(os.path.dirname(written), ignore_errors=True)
    shutil.copytree(os.path.dirname(os.path.dirname(data)), written)
    out.append(("save: the game saves", writes(log) > 0 and old != new and len(old) == len(new),
                f"{sum(x != y for x, y in zip(old, new))} bytes changed"))
    code, log = play_loaded("load", game, 60, load_route, os.path.dirname(written))
    bad, after = trouble(code, log), progress(log)
    out.append(("save: no crash on loading it again", not bad, bad or ""))
    out.append(("save: what was saved loads", after is not None and after == before, f"{after}"))
    return out


def growth(log):
    """How much memory (MB) and how many textures each area visit adds, from the second lap on: the first loads each
    area once. (MB, textures, visits), or None with under three laps."""
    rows = [tuple(int(v) for v in m) for m in MEMORY.findall(log)]
    seen, laps = {}, []
    for stage, mb, _made, _freed, tex in rows:
        seen[stage] = seen.get(stage, 0) + 1
        if seen[stage] >= 2:
            laps.append((stage, mb, tex))
    first, last = {}, {}
    for i, (stage, mb, tex) in enumerate(laps):
        first.setdefault(stage, (i, mb, tex))
        last[stage] = (i, mb, tex)
    pairs = [(first[s], last[s]) for s in first if last[s][0] > first[s][0]]
    if len(pairs) < 2:
        return None
    visits = sum(b[0] - a[0] for a, b in pairs)
    return (sum(b[1] - a[1] for a, b in pairs) / visits, sum(b[2] - a[2] for a, b in pairs) / visits, len(rows))


def check_memory(game):
    """Tours three areas again and again: what a visit adds after the first lap is a leak (0.10.1 ran out in a long
    session)."""
    code, log = play("memory", game, TOUR_SECONDS, gate.route(), REJET_TOUR=TOUR_AREAS, REJET_TOUREVERY=str(TOUR_EVERY),
                     REJET_PLAYERTOOLS="nodamage")
    bad, g = trouble(code, log), growth(log)
    return [("memory: no crash", not bad, bad or ""),
            ("memory: it doesn't pile up", g is not None and g[2] >= 9 and g[0] <= MB_A_VISIT,
             f"{g[0]:+.1f} MB and {g[1]:+.1f} textures a visit over {g[2]} visits, at most {MB_A_VISIT:g} MB wanted"
             if g else "too few area visits in the log")]


CHECKS = {"memory": check_memory, "save": check_save, "us": check_us}


def run(game, names=tuple(CHECKS)):
    """The named runs, two at a time; prints their results and returns whether all passed."""
    print(f"  ....  {', '.join(names)}: two at a time, about 5 minutes for all three (small game windows open)")
    ok = True
    with concurrent.futures.ThreadPoolExecutor(2) as pool:
        for job in [pool.submit(CHECKS[n], game) for n in names]:
            for name, passed, detail in job.result():
                ok &= gate.step(name, passed, detail)
    if ok:  # each run's cache is 750 MB; a failed one is kept to look at
        shutil.rmtree(RUNS, ignore_errors=True)
    return ok


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("names", nargs="*", help="us, save, memory")
    ap.add_argument("--game")
    args = ap.parse_args()
    unknown = [n for n in args.names if n not in CHECKS]
    if unknown:
        ap.error(f"no such run: {', '.join(unknown)}")
    return 0 if run(gate.find_game(args.game), args.names or tuple(CHECKS)) else 1


if __name__ == "__main__":
    sys.exit(main())

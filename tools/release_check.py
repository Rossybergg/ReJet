"""The release gate (docs/ROADMAP.md, tests/README.md): run before any build goes to testers.

    python tools/release_check.py [--game <folder>] [--no-build] [--update-baseline]
                                  [--setup | --no-setup] [--iso <disc image>] [--skip-runs]

1. Builds the loader and runs the unit tests (rejet_tests.exe).
2. Runs the game for about three minutes on a scripted route (logos, title, a new game, then the
   debug menu's area jump to Dogenzaka Hill, REJET_JUMP, and skating there) with fixed settings,
   REJET_PERFLOG and an empty hard disk of its own (tests/local/gate_appdata, so it never touches the
   player's saves; saving is blocked from the jump on), and fails on:
   - a crash, a fatal fault or a hang (frames stop before the run ends);
   - the route not reaching 3D gameplay on Dogenzaka Hill (measured from MEASURE_FROM_S on);
   - an unimplemented D3D function or render state not in tests/baseline_unimplemented.txt
     (a new code path reached something ReJet ignores);
   - performance worse than this machine's baseline (tests/local/perf_baseline.json, made with
     --update-baseline): stutters, or the CPU time per frame (median, worst 1%);
   - frames the graphics card finishes too late to show for an even time (ON_TIME_SHARE).
3. First-run setup, as a new player gets it (a release can play fine on this machine and still
   ship a broken setup): a fresh folder with only ReJet.exe and rejet.dll, the disc image fed
   to the setup screen (REJET_SETUP_IMAGE), and it must extract the game, save the folder in
   the settings and boot it. It runs when the setup path changed since the last release tag
   (SETUP_SOURCES), or with --setup; it extracts the whole disc (~2.5 GB, a few minutes).
4. The Decomp Buddy listing (.decompbuddy.json; Decomp Buddy reads it from main) names every supported
   disc and the scripted run's achievement count. New headline features are a manual check
   (docs/TESTING.md).
5. The functional runs (tools/release_runs.py): the US disc, a save written and loaded again, and memory over
   many area changes, two at a time (about 5 minutes; --skip-runs leaves them out).
Exit code 0 when everything passes. The game is the player's own copy; nothing from it is
written outside build\\ and tests\\local\\ (both git-ignored).
"""
import argparse
import configparser
import csv
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "build", "loader")
LOCAL = os.path.join(ROOT, "tests", "local")
BASELINE = os.path.join(LOCAL, "perf_baseline.json")
BADGES = os.path.join(ROOT, "docs", "badges")
UNIMPLEMENTED = os.path.join(ROOT, "tests", "baseline_unimplemented.txt")
LISTING = os.path.join(ROOT, ".decompbuddy.json")
GATE_APPDATA = os.path.join(LOCAL, "gate_appdata")  # the run's own %LOCALAPPDATA%: hard disk and saves
RUN_SECONDS = 175
JUMP_MISSION = "110"  # Dogenzaka Hill (stage 12): busy streets, the pop-in and letterbox work's test area
JUMP_STAGE = "12"
MEASURE_FROM_S = 50  # on Dogenzaka Hill by about 21 s, its tutorial dialogue A-pressed away by about 45 (2026-12-14)
FRAME = 1000.0 / 60.0
STRESS_SECONDS = 45  # the music under forced bad timing
STRESS_FILE = r"D:\Media\Z_ADX\Env\effect_005.adx"  # the clip that was stopping when a Deck froze, 2026-12-23

# Fixed settings, so runs compare: 1080p 16:9 in a window with a PC's recommended settings otherwise (settings.c,
# settings_recommended: the ReJet HUD, 4x anti-aliasing, 16x filtering, Nearby draw distance; the user, 2026-12-14).
SETTINGS = """[Display]
Width=1920
Height=1080
WindowHeight=720
Aspect=2
VSync=0
Fullscreen=0
Anisotropy=16
Antialiasing=4
DrawDistance=1
Hud=2
ShowFPS=0
[Audio]
Volume=0
MuteInBackground=0
[Console]
Language=1
"""

# Tolerances against the baseline (run-to-run noise on one machine is about 15%).
WORK_MEDIAN_SLACK = 1.25
WORK_P99_SLACK = 1.30
STUTTER_SLACK = 2.0  # per minute: baseline * this + 1

# Smoothness: the share of frames the graphics card finishes within ON_TIME_MS of when they're due (gputime.c). At a
# steady 60 fps with late, uneven finishes the picture still stutters. On the development PC (2026-12-29): 24% to 66%
# when the HUD and the MSAA resolve came after the wait, 95% to 100% since.
ON_TIME_MS = 3.0
ON_TIME_SHARE = 85.0


def route():
    """Start and A in turn every 0.5 s through the logos and the title (New Game is the first item), then A
    alone (Start in play opens the map), then skate from arrival, A every 0.5 s through the area's tutorial
    dialogue (moving starts it) and every 3 s after. Timed with screenshots (REJET_SHOTS) on 2026-12-14: the
    title menu at 16 s, Dogenzaka Hill at 20 s. Until then the route was longer than REJET_INPUT could
    hold, so none of it reached the game."""
    ev = [f"{t / 2:g}:{'start' if t % 2 == 0 else 'a'}" for t in range(2, 34)]
    ev += [f"{t / 2:g}:a" for t in range(34, 48)]
    dirs = ["ls_up"] * 20 + ["ls_left"] * 3 + ["ls_up"] * 10 + ["ls_right"] * 3
    t, i = 24.0, 0
    while t < 170:
        ev.append(f"{t:.1f}:{dirs[i % len(dirs)]}")
        if (t < 60 and int(round(t * 5)) % 5 == 0) or int(round(t * 5)) % 15 == 0:
            ev.append(f"{t:.1f}:a")
        t += 0.2
        i += 1
    return ",".join(ev)


def find_game(arg):
    if arg:
        return arg
    ini = configparser.ConfigParser()
    ini.read(os.path.join(BUILD, "rejet.ini"))
    folder = ini.get("Game", "Folder", fallback="")
    if folder and os.path.isfile(os.path.join(folder, "default.xbe")):
        return folder
    for cand in [os.path.join(BUILD, "Game")] + sorted(glob.glob(os.path.join(ROOT, "dist", "*", "Game")), reverse=True):
        if os.path.isfile(os.path.join(cand, "default.xbe")):
            return cand
    sys.exit("no game folder found: pass --game <folder with default.xbe>")


def step(name, ok, detail=""):
    print(f"  {'PASS' if ok else 'FAIL'}  {name}{': ' + detail if detail else ''}")
    return ok


def music_trouble(log):
    """The music watchdog's and the CRI ADX lock's complaints (adx_lock.c, loader.c)."""
    return [l for l in log.splitlines() if l.startswith(("music:", "adx: LOCK FAILED", "adx: BUFFER INCONSISTENT"))]


def check_music_stress(game, env):
    """Stop and start a sound again and again at the worst moments (REJET_ADXSTRESS): without the lock around the
    game's calls this fails in seconds, where play took half an hour."""
    env = dict(env, REJET_ADXSTRESS="1", REJET_ADXSTRESSFILE=STRESS_FILE)
    env.pop("REJET_PERFLOG", None)
    print(f"  ....  music stress run ({STRESS_SECONDS} s; a game window opens)")
    r = subprocess.run([os.path.join(BUILD, "ReJet.exe"), os.path.join(game, "default.xbe"), str(STRESS_SECONDS)],
                       cwd=BUILD, env=env, timeout=STRESS_SECONDS + 60)
    with open(os.path.join(BUILD, "loader.log"), errors="replace") as f:
        log = f.read()
    restarts = log.count("effect_005.adx'")
    trouble = music_trouble(log)
    return step("the music survives forced bad timing", r.returncode == 0 and restarts >= 10 and not trouble,
                trouble[0] if trouble else f"{restarts} restarts")


def metrics(csv_path):
    with open(csv_path, newline="") as f:
        f.readline()
        rows = [{k: float(v) for k, v in r.items()} for r in csv.DictReader(f)]
    for prev, r in zip(rows, rows[1:]):  # when each frame reached the screen (perf_report.py)
        r["shown"] = prev["t_ms"] + r["wait_ms"]
    for prev, r in zip(rows[1:], rows[2:]):
        r["display"] = r["shown"] - prev["shown"]
    play = [r for r in rows[2:] if not r["menu"] and r["t_ms"] > MEASURE_FROM_S * 1000]
    work = sorted(r["work_ms"] for r in play)
    minutes = (play[-1]["t_ms"] - play[0]["t_ms"]) / 60000.0
    stutters = sum(1 for r in play if FRAME * 1.5 < r["display"] <= 100)  # loading stalls are separate
    return {
        "minutes": round(minutes, 2),
        "last_ms": rows[-1]["t_ms"],
        "max_draws": max(r["draws"] for r in play),
        "work_median_ms": round(work[len(work) // 2], 3),
        "work_p99_ms": round(work[int(len(work) * 0.99)], 3),
        "stutters_per_min": round(stutters / max(minutes, 1e-9), 2),
        "loading_stalls": sum(1 for r in play if r["display"] > 100),
    }


def on_time_share(rows, from_s=MEASURE_FROM_S):
    """The share (%) of a gpu_*.csv's rows, from `from_s` on, finished within ON_TIME_MS of being due; None without any."""
    start = None
    good = n = 0
    for r in rows:
        try:
            due, end = float(r["due_ms"]), float(r["gpu_end_ms"])
        except (TypeError, ValueError, KeyError):  # the last row, cut off as the game closes
            continue
        start = due if start is None else start
        if due - start > from_s * 1000:
            n += 1
            good += end - due < ON_TIME_MS
    return round(100.0 * good / n, 1) if n else None


# What the first-run setup touches: a change to any of these since the last release runs step 3.
SETUP_SOURCES = ("loader/core/ui/setup.c", "loader/core/ui/setup.h", "loader/core/iso.c", "loader/core/iso.h",
                 "loader/core/settings.c", "loader/core/settings.h", "loader/core/loader.c")
SETUP_SECONDS = 45  # after setup: long enough for the game's first frames


def setup_changed():
    """Whether SETUP_SOURCES changed since the last release tag (or there is no tag)."""
    tag = subprocess.run(["git", "describe", "--tags", "--abbrev=0", "--match", "v*"], cwd=ROOT,
                         capture_output=True, text=True).stdout.strip()
    if not tag:
        return True
    diff = subprocess.run(["git", "diff", "--name-only", tag, "--", *SETUP_SOURCES], cwd=ROOT,
                          capture_output=True, text=True).stdout
    return bool(diff.strip())


def find_iso(arg):
    if arg:
        return arg
    found = sorted(glob.glob(os.path.join(ROOT, "*.iso")) + glob.glob(os.path.join(ROOT, "*.xiso")))
    return found[0] if found else None


def check_setup(iso):
    """Step 3: a new player's first run, from a folder with only the program files."""
    with tempfile.TemporaryDirectory(prefix="rejet-setup-") as tmp:
        for f in ("ReJet.exe", "rejet.dll", "SDL3.dll"):
            with open(os.path.join(BUILD, f), "rb") as src, open(os.path.join(tmp, f), "wb") as dst:
                dst.write(src.read())
        ini = os.path.join(tmp, "rejet.ini")
        with open(ini, "w") as f:
            f.write(SETTINGS)  # no [Game] Folder: the setup screen must find the game
        # REJET_GAMEDIR: extract into the temporary folder, not the shared %LOCALAPPDATA%\rejet\Game
        # (which a player's install may already have, so setup would be skipped). Two levels that don't
        # exist yet, like a PC that has never run ReJet: 0.5.0's space check failed there.
        game = os.path.join(tmp, "rejet", "Game")
        env = dict(os.environ, REJET_INI=ini, REJET_SETUP_IMAGE=iso, REJET_RUNSECONDS=str(SETUP_SECONDS),
                   REJET_SKIPWARNING="1", REJET_GAMEDIR=game)
        print(f"  ....  first-run setup from a fresh folder (extracts the disc; a window opens)")
        r = subprocess.run([os.path.join(tmp, "ReJet.exe")], cwd=tmp, env=env, timeout=1800)
        log = open(os.path.join(tmp, "loader.log"), errors="replace").read() if os.path.isfile(
            os.path.join(tmp, "loader.log")) else ""
        cfg = configparser.ConfigParser()
        cfg.read(ini)
        ok = step("setup extracts the game", "setup: extracted" in log and
                  os.path.isfile(os.path.join(game, "default.xbe")),
                  next((l for l in log.splitlines() if l.startswith("setup: extracted")), "no extraction in the log"))
        ok &= step("setup saves the game folder",
                   os.path.normcase(cfg.get("Game", "Folder", fallback="")) == os.path.normcase(game))
        frames = re.findall(r"d3d: frame (\d+)", log)
        ok &= step("the game boots after setup", r.returncode == 0 and "timeout: stopping" in log and
                   bool(frames), f"up to frame {frames[-1] if frames else 0}, exit code {r.returncode}")
        return ok


def unimplemented(log_text):
    names = set(re.findall(r"d3d: (\w+) not implemented yet", log_text))
    names |= set(re.findall(r"d3d: (SetRenderState_\w+)\([0-9A-F]+\) not applied", log_text))
    return names


def listing_problems(log):
    """What the Decomp Buddy listing (.decompbuddy.json) gets wrong about this build: a supported disc it
    doesn't name, or an achievement count other than the game's (the "achievements: N of M unlocked" log
    line). It went stale once: PAL only and 66 achievements after 0.10.0 (user, 2026-12-22)."""
    sys.path.insert(0, os.path.join(ROOT, "tools", "loader"))
    from gen_disc_maps import OTHERS
    with open(LISTING, encoding="utf-8") as f:
        listing = json.load(f)
    text = listing["description"] + " " + listing["install_notes"]
    limits = {"title": 80, "description": 600, "install_notes": 3000}  # decompbuddy.com/developers: one slip and
    problems = [f"{k} is over {n} characters" for k, n in limits.items() if len(listing[k]) > n]  # all is ignored
    problems += [f"{k} has < or >" for k, v in listing.items() if re.search("[<>]", v)]
    problems += [f"doesn't name {name}" for name in ["PAL"] + [o[3] for o in OTHERS if not o[2]]
                if name not in listing["description"] or name not in listing["install_notes"]]
    m = re.search(r"achievements: \d+ of (\d+) unlocked", log)
    if not m:
        problems.append("no achievement count in the log")
    elif not re.search(rf"\b{m.group(1)} achievements\b", text):
        problems.append(f"doesn't say {m.group(1)} achievements")
    return problems


def write_badges(unit_line):
    """README badges (shields.io endpoint badges, read from main on GitHub): the unit-test count
    and the release check, written only when a release version passes the whole check, and
    committed with the release (tests/README.md). Development versions leave them alone, so
    they never make a -dev build "-dirty"."""
    with open(os.path.join(ROOT, "VERSION"), encoding="utf-8") as f:
        version = f.read().strip()
    m = re.match(r"all tests passed: (\d+) checks", unit_line)
    if "-" in version or not m:
        return
    os.makedirs(BADGES, exist_ok=True)
    for name, label, message in (("tests", "unit tests", f"{m.group(1)} passing"),
                                 ("release-check", "release check", f"passed for {version}")):
        badge = {"schemaVersion": 1, "label": label, "message": message, "color": "brightgreen"}
        with open(os.path.join(BADGES, f"{name}.json"), "w", encoding="utf-8", newline="\n") as f:
            json.dump(badge, f, indent=1)
            f.write("\n")
    step("badges", True, f"{os.path.relpath(BADGES, ROOT)}: commit them with the release")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", help="folder with the game's default.xbe")
    ap.add_argument("--no-build", action="store_true")
    ap.add_argument("--update-baseline", action="store_true", help="save this run's performance as the baseline")
    ap.add_argument("--setup", action="store_true", help="always test the first-run setup")
    ap.add_argument("--no-setup", action="store_true", help="skip the first-run setup test")
    ap.add_argument("--iso", help="the disc image for the setup test (default: the .iso in the repository root)")
    ap.add_argument("--skip-runs", action="store_true", help="skip the US disc, save and memory runs: no badges then")
    args = ap.parse_args()
    ok = True

    print("Release check")
    if not args.no_build:
        r = subprocess.run(["cmd", "/c", os.path.join(ROOT, "tools", "loader", "build.bat")], cwd=ROOT,
                           capture_output=True, text=True)
        if not step("build", r.returncode == 0):
            print(r.stdout[-3000:], r.stderr[-2000:])
            return 1
    r = subprocess.run([os.path.join(BUILD, "rejet_tests.exe")], capture_output=True, text=True)
    unit_line = r.stdout.strip().splitlines()[-1] if r.stdout.strip() else "no output"
    ok &= step("unit tests", r.returncode == 0, unit_line)
    if r.returncode:
        print(r.stdout)
    # the other discs' address table: a GA() added since it was generated sends that disc to our PAL address
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "loader", "gen_disc_maps.py"), "--check"],
                       capture_output=True, text=True)
    ok &= step("disc address table", r.returncode == 0, r.stdout.strip())

    game = find_game(args.game)
    os.makedirs(LOCAL, exist_ok=True)
    shutil.rmtree(GATE_APPDATA, ignore_errors=True)  # a new player's empty hard disk, every run
    os.makedirs(GATE_APPDATA)
    with tempfile.TemporaryDirectory() as tmp:
        ini = os.path.join(tmp, "rejet.ini")
        with open(ini, "w") as f:
            f.write(SETTINGS)
        env = dict(os.environ, REJET_INI=ini, REJET_PERFLOG="1", REJET_INPUT=route(), REJET_JUMP=JUMP_MISSION,
                   REJET_SKIPWARNING="1", LOCALAPPDATA=GATE_APPDATA)
        before = set(glob.glob(os.path.join(BUILD, "logs", "perf_*.csv")))
        gpu_before = set(glob.glob(os.path.join(BUILD, "logs", "gpu_*.csv")))
        print(f"  ....  scripted run ({RUN_SECONDS} s; a game window opens)")
        r = subprocess.run([os.path.join(BUILD, "ReJet.exe"), os.path.join(game, "default.xbe"), str(RUN_SECONDS)],
                           cwd=BUILD, env=env, timeout=RUN_SECONDS + 120)
        with open(os.path.join(BUILD, "loader.log"), errors="replace") as f:
            log = f.read()
        ok &= check_music_stress(game, env)
    fatal = [l for l in log.splitlines() if l.startswith("stop:") or l.startswith("EXCEPTION")]
    ok &= step("no crash", r.returncode == 0 and not fatal and "timeout: stopping" in log,
               fatal[0] if fatal else f"exit code {r.returncode}")
    trouble = music_trouble(log)
    ok &= step("the music never stuck", not trouble, trouble[0] if trouble else "")  # froze a Deck, 2026-12-23
    new_csv = sorted(set(glob.glob(os.path.join(BUILD, "logs", "perf_*.csv"))) - before)
    if not step("frame recording", bool(new_csv)):
        return 1
    m = metrics(new_csv[-1])
    ok &= step("no hang", m["last_ms"] > (RUN_SECONDS - 10) * 1000, f"frames until {m['last_ms'] / 1000:.0f} s")
    presses = route().count(",") + 1
    ok &= step("scripted input reached the game", f"input: script with {presses} presses" in log,
               f"{presses} presses expected in the log")  # the whole route was once ignored, unnoticed
    ok &= step("reached Dogenzaka Hill", f"area jump to mission {int(JUMP_MISSION):04d}" in log and
               f"hud: area: stage {JUMP_STAGE}" in log, "the jump and the area's load are in the log")
    ok &= step("reached 3D gameplay", m["max_draws"] >= 150, f"up to {m['max_draws']:.0f} draws a frame")

    share = None
    for path in sorted(set(glob.glob(os.path.join(BUILD, "logs", "gpu_*.csv"))) - gpu_before)[:1]:  # the scripted run's
        with open(path, newline="") as f:
            share = on_time_share(csv.DictReader(f))
    ok &= step("frames ready on time", share is not None and share >= ON_TIME_SHARE,
               "no graphics card timings (gpu_*.csv)" if share is None else
               f"{share}% within {ON_TIME_MS:g} ms of when they were due, at least {ON_TIME_SHARE:g}% wanted")

    with open(UNIMPLEMENTED) as f:
        known = {l.strip() for l in f if l.strip() and not l.startswith("#")}
    new = sorted(unimplemented(log) - known)
    ok &= step("no new unimplemented functions", not new, ", ".join(new))
    problems = listing_problems(log)
    ok &= step("Decomp Buddy listing", not problems, "; ".join(problems) or os.path.basename(LISTING))

    print(f"        this run: work median {m['work_median_ms']} ms, worst 1% {m['work_p99_ms']} ms, "
          f"{m['stutters_per_min']} stutters a minute, {m['loading_stalls']} loading stalls")
    if args.update_baseline and not ok:  # a failed run's numbers aren't a baseline (one was saved, 2026-12-14)
        ok &= step("baseline saved", False, "not saved: the run failed a check above")
    elif args.update_baseline:
        with open(BASELINE, "w") as f:
            json.dump(m, f, indent=1)
        step("baseline saved", True, os.path.relpath(BASELINE, ROOT))
    elif not os.path.isfile(BASELINE):
        step("performance", True, "no baseline on this machine yet: run with --update-baseline")
    else:
        with open(BASELINE) as f:
            b = json.load(f)
        ok &= step("work per frame (median)", m["work_median_ms"] <= b["work_median_ms"] * WORK_MEDIAN_SLACK,
                   f"{m['work_median_ms']} vs baseline {b['work_median_ms']} ms")
        ok &= step("work per frame (worst 1%)", m["work_p99_ms"] <= b["work_p99_ms"] * WORK_P99_SLACK,
                   f"{m['work_p99_ms']} vs baseline {b['work_p99_ms']} ms")
        ok &= step("stutters", m["stutters_per_min"] <= b["stutters_per_min"] * STUTTER_SLACK + 1,
                   f"{m['stutters_per_min']} vs baseline {b['stutters_per_min']} a minute")
    if not args.no_setup and (args.setup or setup_changed()):
        iso = find_iso(args.iso)
        if iso:
            ok &= check_setup(iso)
        else:
            ok &= step("first-run setup", False, "setup code changed but no disc image found: pass --iso")
    else:
        step("first-run setup", True, "skipped (--no-setup)" if args.no_setup else
             "skipped: setup code unchanged since the last release")
    if args.skip_runs:
        print("  ....  US disc, save and memory runs skipped (--skip-runs)")
    else:
        sys.path.insert(0, os.path.join(ROOT, "tools"))  # make_release.py starts this with -I, which leaves it out
        import release_runs  # it uses this module
        ok &= release_runs.run(game)
    print("RELEASE CHECK PASSED" if ok else "RELEASE CHECK FAILED")
    if ok and not args.skip_runs:
        write_badges(unit_line)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())

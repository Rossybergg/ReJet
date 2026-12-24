"""The quick check: before every push on this PC (tools/hooks/pre-push), and on GitHub for every push and pull
request (.github/workflows/build.yml). It needs nothing from the game, so it can run anywhere.

    python tools/quick_check.py [--public-only]

1. Only our own files are public: every file git tracks is of a kind we know, none is a disc image, an Xbox program or
   a save, and none is huge. It can't tell whose picture a PNG is: new images still need a look.
2. The loader builds and its unit tests pass.
3. The other discs' address table covers every address the loader uses (gen_disc_maps.py --check).

The game itself is played by tools/release_check.py, on a PC with the player's own disc only.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# A new kind of file fails until it is added here on purpose.
KINDS = {".bat", ".c", ".csv", ".gitignore", ".h", ".ico", ".java", ".json", ".lock", ".md", ".png", ".ps1", ".py",
         ".rc", ".sha1", ".ttf", ".txt", ".yml"}
NAMES = {".gitignore", "LICENSE", "VERSION", "pre-push"}
MAX_BYTES = 4 * 1024 * 1024
SIGNATURES = ((0, b"XBEH", "an Xbox program"), (0x10000, b"MICROSOFT*XBOX*MEDIA", "an Xbox disc image"),
              (0, b"XPR0", "an Xbox texture pack"), (0, b"MZ", "a Windows program"), (0, b"PK\x03\x04", "an archive"))


def problem(path):
    """Why this file mustn't be public, or None."""
    name = os.path.basename(path)
    if name not in NAMES and os.path.splitext(name)[1].lower() not in KINDS:
        return "not a kind of file the project has (KINDS in tools/quick_check.py)"
    full = os.path.join(ROOT, path)
    if not os.path.isfile(full):  # deleted, not committed yet
        return None
    if os.path.getsize(full) > MAX_BYTES:
        return f"{os.path.getsize(full) / 1e6:.0f} MB: too big to be ours"
    with open(full, "rb") as f:
        data = f.read()
    return next((what for at, magic, what in SIGNATURES if data[at:at + len(magic)] == magic), None)


def main():
    tracked = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, capture_output=True, check=True).stdout
    files = [f for f in tracked.decode("utf-8").split("\0") if f]
    bad = [(f, why) for f in files if (why := problem(f))]
    for f, why in bad:
        print(f"  {f}: {why}")
    print(f"{'FAIL' if bad else 'PASS'}  only our own files are public ({len(files)} files)", flush=True)
    if bad or "--public-only" in sys.argv:
        return 1 if bad else 0

    env = dict(os.environ, PATH=os.path.dirname(sys.executable) + os.pathsep + os.environ["PATH"])
    build = subprocess.run(["cmd", "/c", os.path.join(ROOT, "tools", "loader", "build.bat")], cwd=ROOT, env=env,
                           capture_output=True, text=True, errors="replace")
    print(f"{'FAIL' if build.returncode else 'PASS'}  build", flush=True)
    if build.returncode:
        print(build.stdout[-6000:], build.stderr[-2000:])
        return 1
    tests = subprocess.run([os.path.join(ROOT, "build", "loader", "rejet_tests.exe")], capture_output=True, text=True)
    lines = tests.stdout.strip().splitlines() or ["no output"]
    print(f"{'FAIL' if tests.returncode else 'PASS'}  unit tests: {lines[-1]}", flush=True)
    if tests.returncode:
        print(tests.stdout)
    maps = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "loader", "gen_disc_maps.py"), "--check"],
                          capture_output=True, text=True)
    print(f"{'FAIL' if maps.returncode else 'PASS'}  disc address table: {(maps.stdout + maps.stderr).strip()}")
    return 1 if tests.returncode or maps.returncode else 0


if __name__ == "__main__":
    sys.exit(main())

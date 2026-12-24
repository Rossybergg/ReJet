"""The quick check: before every push on this PC (tools/hooks/pre-push), and on GitHub for every push and pull
request (.github/workflows/build.yml). It needs nothing from the game, so it can run anywhere.

    python tools/quick_check.py [--public-only] [--pushing]

1. Only our own files are public: every file git tracks is of a kind we know, none is a disc image, an Xbox program or
   a save, and none is huge. With --pushing (the hook: git gives it the refs on stdin), so is every file in the
   commits about to leave, since one deleted again later would still be in the public history. It can't tell whose picture a PNG is: new images still need a look.
2. The loader builds and its unit tests pass.
3. The other discs' address table covers every address the loader uses (gen_disc_maps.py --check).

The game itself is played by tools/release_check.py, on a PC with the player's own disc only.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join("build", "check")  # not build\loader: Windows locks it while the game is played from there
# A new kind of file fails until it is added here on purpose.
KINDS = {".bat", ".c", ".csv", ".gitignore", ".h", ".ico", ".java", ".json", ".lock", ".md", ".png", ".ps1", ".py",
         ".rc", ".sha1", ".ttf", ".txt", ".yml"}
NAMES = {".gitignore", "LICENSE", "VERSION", "pre-push"}
MAX_BYTES = 4 * 1024 * 1024
SIGNATURES = ((0, b"XBEH", "an Xbox program"), (0x10000, b"MICROSOFT*XBOX*MEDIA", "an Xbox disc image"),
              (0, b"XPR0", "an Xbox texture pack"), (0, b"MZ", "a Windows program"), (0, b"PK\x03\x04", "an archive"))


def git(*args, **kw):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, check=True, **kw).stdout


def problem(path, size, read):
    """Why this file mustn't be public, or None."""
    name = os.path.basename(path)
    if name not in NAMES and os.path.splitext(name)[1].lower() not in KINDS:
        return "not a kind of file the project has (KINDS in tools/quick_check.py)"
    if size > MAX_BYTES:
        return f"{size / 1e6:.0f} MB: too big to be ours"
    data = read()
    return next((what for at, magic, what in SIGNATURES if data[at:at + len(magic)] == magic), None)


def tracked():
    """[(path, why or None)] of the files git tracks, as they are in the working folder."""
    out = []
    for path in git("ls-files", "-z").decode("utf-8").split("\0"):
        full = os.path.join(ROOT, path)
        if path and os.path.isfile(full):  # not there: deleted, not committed yet
            with open(full, "rb") as f:
                out.append((path, problem(path, os.path.getsize(full), f.read)))
    return out


def outgoing(refs):
    """The same for every file in the commits a push sends: refs is what git gives the hook, a line for each ref,
    '<local ref> <local commit> <remote ref> <remote commit>' (a commit of zeros: none, the ref is deleted)."""
    commits = [c for c in (line.split()[1] for line in refs.splitlines() if line.strip()) if c.strip("0")]
    if not commits:
        return []
    out = []
    for line in git("rev-list", "--objects", *commits, "--not", "--remotes").decode("utf-8").splitlines():
        oid, _, path = line.partition(" ")
        if path and git("cat-file", "-t", oid).strip() == b"blob":
            out.append((path, problem(path, int(git("cat-file", "-s", oid)), lambda: git("cat-file", "blob", oid))))
    return out


def main():
    files = tracked() + (outgoing(sys.stdin.read()) if "--pushing" in sys.argv else [])
    bad = sorted({(f, why) for f, why in files if why})
    for f, why in bad:
        print(f"  {f}: {why}")
    print(f"{'FAIL' if bad else 'PASS'}  only our own files are public ({len(files)} files)", flush=True)
    if bad or "--public-only" in sys.argv:
        return 1 if bad else 0

    env = dict(os.environ, PATH=os.path.dirname(sys.executable) + os.pathsep + os.environ["PATH"])
    build = subprocess.run(["cmd", "/c", os.path.join(ROOT, "tools", "loader", "build.bat"), BUILD], cwd=ROOT, env=env,
                           capture_output=True, text=True, errors="replace")
    print(f"{'FAIL' if build.returncode else 'PASS'}  build", flush=True)
    if build.returncode:
        print(build.stdout[-6000:], build.stderr[-2000:])
        return 1
    tests = subprocess.run([os.path.join(ROOT, BUILD, "rejet_tests.exe")], capture_output=True, text=True)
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

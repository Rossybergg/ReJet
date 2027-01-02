"""Build a ReJet release package for testers: dist/ReJet-<version>/ and dist/ReJet-<version>.zip.

    python tools/make_release.py [--allow-dirty] [--skip-check] [--nightly]

The version comes from the VERSION file (semantic: MAJOR.MINOR.PATCH; bump it before every
release). Releases are built from a clean, committed tree, tagged v<version>, so the build
string shown in the ReJet menu and in every log and capture is the version alone (development
builds add the commit, tools/loader/gen_version.py); --allow-dirty is for trying the packaging only. The package holds ReJet.exe,
rejet.dll, a player readme and the GPL-3.0 licence; never game files (the script refuses anything else).
The release gate (tools/release_check.py: unit tests, a scripted run against this machine's
performance baseline) must pass first; --skip-check is for trying the packaging only.

--nightly is GitHub's (.github/workflows/nightly.yml): a package of a -dev version, always called
ReJet-nightly.zip so its link stays the same, with its page's text in dist/nightly-notes.md. The
release gate needs the game, so a nightly only has the quick check behind it.
"""
import datetime
import hashlib
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "loader"))
import fetch_sdl

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build" / "loader"
ALLOWED = {"ReJet.exe", "rejet.dll", "README.txt", "LICENSE.txt", "ADDITIONAL-TERMS.txt", "ASSETS-LICENSE.txt",
           "FONT-LICENSE.txt", "SDL3.dll", "SDL-LICENSE.txt"}


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()


def changes(since):
    """What players get that `since` hasn't, as a list: the summaries of the feat, fix and perf commits,
    but for those on the build itself."""
    lines = []
    for subject in git("log", "--no-merges", "--format=%s", f"{since}..HEAD").splitlines():
        m = re.fullmatch(r"(feat|fix|perf)(?:\(([^)]*)\))?!?: (.+)", subject)
        if m and m[2] != "build":
            lines.append(f"- {m[3][0].upper()}{m[3][1:]}")
    return "\n".join(lines)


def nightly_notes(version, build):
    """The nightly page's text: docs/release/NIGHTLY.md with the build, and what has changed since the last nightly and
    the last release. Roboy reads the build and the first of those lists for Discord, and posts only if it's there."""
    last = git("describe", "--tags", "--abbrev=0", "--match", "v*")
    everything = changes(last)
    new = changes("refs/tags/nightly") if git("tag", "--list", "nightly") else everything
    text = (ROOT / "docs" / "release" / "NIGHTLY.md").read_text(encoding="utf-8")
    today = datetime.date.today()
    for key, value in (("version", version.split("-")[0]), ("build", build), ("date", f"{today.day} {today:%B %Y}"),
                       ("last", last[1:]), ("new", f"### New in this build\n\n{new}\n\n" if new else ""),
                       ("changes", everything or "- Nothing yet")):
        text = text.replace("{" + key + "}", value)
    return text


def main():
    nightly = "--nightly" in sys.argv
    allow_dirty = "--allow-dirty" in sys.argv
    version = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
    # Every version shown (menu, hints, setup, splash, logs, the exe's version resource) is built
    # from VERSION, so a release must bump it: a version already tagged would ship old numbers.
    if git("tag", "--list", f"v{version}") and not allow_dirty:
        sys.exit(f"v{version} is already released: bump VERSION (patch for fixes, minor for features) first.")
    # as gen_version.py: what differs, whatever a generated file's line endings
    if git("diff", "HEAD", "--name-only") and not allow_dirty:
        sys.exit("The working tree has uncommitted changes: commit first (or --allow-dirty to test packaging).")

    if nightly != ("-" in version) and not allow_dirty:
        sys.exit(f"VERSION is {version}: a nightly needs a -dev version, and a release one without.")

    if not fetch_sdl.right(fetch_sdl.KEPT):
        fetch_sdl.fetch()  # the build leaves it out on GitHub, where only a package needs it
    if nightly:
        subprocess.run(["cmd", "/c", str(ROOT / "tools" / "loader" / "build.bat")], cwd=ROOT, check=True)
    elif "--skip-check" in sys.argv:
        print("Skipping the release check: this package is for trying the packaging, not for testers.")
        subprocess.run(["cmd", "/c", str(ROOT / "tools" / "loader" / "build.bat")], cwd=ROOT, check=True)
    elif subprocess.run([sys.executable, "-I", str(ROOT / "tools" / "release_check.py")], cwd=ROOT).returncode:
        sys.exit("The release check failed: fix it before packaging (tools/release_check.py).")
    build = (ROOT / "loader" / "core" / "version.gen.h").read_text(encoding="utf-8")
    build = build.split('#define REJET_BUILD "')[1].split('"')[0]
    # a clean release: the version alone
    if build != version and not ((allow_dirty or nightly) and build.startswith(version + "+")):
        sys.exit(f"Built {build}, expected version {version}")

    name = "ReJet-nightly" if nightly else f"ReJet-{version}"
    # The package is assembled in a staging folder that holds nothing else. dist/ReJet-<version>/
    # may be someone's test install (game files, settings, saves, captures): only the program
    # files there are refreshed, nothing is deleted.
    stage = ROOT / "dist" / ".stage" / name
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    if not fetch_sdl.right(BUILD / "SDL3.dll"):
        sys.exit("build/loader has no SDL3.dll, or not the expected one: run tools/loader/build.bat with a network connection")
    for f in ("ReJet.exe", "rejet.dll", "SDL3.dll"):
        shutil.copy2(BUILD / f, stage / f)
    readme = (ROOT / "docs" / "release" / "README.txt").read_text(encoding="utf-8")
    (stage / "README.txt").write_text(readme.replace("{version}", build), encoding="utf-8", newline="\r\n")
    licence = (ROOT / "LICENSE").read_text(encoding="utf-8")  # GPL-3.0 travels with the program
    (stage / "LICENSE.txt").write_text(licence, encoding="utf-8", newline="\r\n")
    # the GPL's section 7 terms, and the art's own licence (not GPL), travel with the program too
    for src, dst in (("LICENSE-ADDITIONAL-TERMS.md", "ADDITIONAL-TERMS.txt"), ("ASSETS-LICENSE.md", "ASSETS-LICENSE.txt")):
        (stage / dst).write_text((ROOT / src).read_text(encoding="utf-8"), encoding="utf-8", newline="\r\n")
    # Barlow, embedded in rejet.dll for the menu and HUD: its SIL Open Font License travels with it
    fonts = (ROOT / "loader" / "res" / "fonts" / "OFL.txt").read_text(encoding="utf-8")
    (stage / "FONT-LICENSE.txt").write_text(fonts, encoding="utf-8", newline="\r\n")

    sdl = (ROOT / "third_party" / "SDL3-LICENSE.txt").read_text(encoding="utf-8")  # zlib licence
    (stage / "SDL-LICENSE.txt").write_text(sdl, encoding="utf-8", newline="\r\n")

    files = sorted(p.name for p in stage.iterdir())
    if set(files) != ALLOWED:
        sys.exit(f"Unexpected files in the package: {files}")
    archive = ROOT / "dist" / f"{name}.zip"  # not with_suffix: the version has dots
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
        for f in files:
            z.write(stage / f, f"{name}/{f}")
    if nightly:
        (ROOT / "dist" / "nightly-notes.md").write_text(nightly_notes(version, build), encoding="utf-8", newline="\n")
        print(f"{archive.relative_to(ROOT)}  build {build}")
        return
    install = ROOT / "dist" / name
    install.mkdir(parents=True, exist_ok=True)
    for f in files:
        shutil.copy2(stage / f, install / f)
    # Each release's symbols stay on this machine: they turn a crash log's rejet.dll offsets into function names
    symbols = ROOT / "dist" / "symbols"
    symbols.mkdir(exist_ok=True)
    shutil.copy2(BUILD / "rejet.pdb", symbols / f"rejet-{version}.pdb")
    digest = hashlib.sha256(archive.read_bytes()).hexdigest()
    print(f"{archive.relative_to(ROOT)}  ({archive.stat().st_size / 1e6:.1f} MB)  build {build}")
    print(f"SHA-256 {digest}")
    print(f"{install.relative_to(ROOT)} updated (other files there kept)")


if __name__ == "__main__":
    main()

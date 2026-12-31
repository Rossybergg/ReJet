"""Get SDL3.dll, ReJet's controller library (loader/core/input/pads.c), into a build folder.

    python tools/loader/fetch_sdl.py <build folder>

SDL is the only third-party program file ReJet ships. No program files are kept in this repository
(tools/quick_check.py), so the build fetches SDL's own release from GitHub once and keeps it in build/deps. Both the
archive and the DLL must match the SHA-256 written here, whatever the server sends; to move to a newer SDL, change the
three constants after checking the new archive. Without it (no network) the build still works: that ReJet sees XInput
controllers and the keyboard only. tools/make_release.py refuses to package a build without it.
"""
import hashlib
import io
import os
import shutil
import sys
import urllib.request
import zipfile
from pathlib import Path

VERSION = "3.4.22"
ARCHIVE_SHA256 = "8e2abf2c6a0d91593b1cc9af6da5368f916da7fc8defae1bb1921247ba30954b"
DLL_SHA256 = "2aee8bc9b9dc4fdb00890013ab872dbdd4f04c2c474f9d6f96c116835d0d6ef8"
URL = f"https://github.com/libsdl-org/SDL/releases/download/release-{VERSION}/SDL3-devel-{VERSION}-VC.zip"
MEMBER = f"SDL3-{VERSION}/lib/x86/SDL3.dll"
ROOT = Path(__file__).resolve().parents[2]
KEPT = ROOT / "build" / "deps" / f"SDL3-{VERSION}-x86.dll"


def right(path):
    return path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == DLL_SHA256


def fetch():
    print(f"Fetching SDL {VERSION} (17 MB, once) from {URL}")
    with urllib.request.urlopen(URL, timeout=60) as r:
        data = r.read()
    if hashlib.sha256(data).hexdigest() != ARCHIVE_SHA256:
        sys.exit("SDL: the archive is not the one expected (SHA-256 differs); nothing was kept")
    dll = zipfile.ZipFile(io.BytesIO(data)).read(MEMBER)
    if hashlib.sha256(dll).hexdigest() != DLL_SHA256:
        sys.exit("SDL: the DLL in the archive is not the one expected (SHA-256 differs); nothing was kept")
    KEPT.parent.mkdir(parents=True, exist_ok=True)
    KEPT.write_bytes(dll)


def main():
    out = Path(sys.argv[1]) / "SDL3.dll"
    if right(out):
        return
    if not right(KEPT):
        if os.environ.get("CI"):  # GitHub's check compiles and runs the unit tests, which don't need it
            print("SDL: not fetched on CI")
            return
        try:
            fetch()
        except OSError as e:
            print(f"SDL: not fetched ({e}): this build sees XInput controllers and the keyboard only")
            return
    out.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(KEPT, out)


if __name__ == "__main__":
    main()

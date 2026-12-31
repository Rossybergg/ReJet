# Building ReJet from source

Requirements:

- Visual Studio with **Desktop development with C++** installed (Visual Studio 2026 is the tested version).
- Python 3.

From the repository root, run:

```bat
tools\loader\build.bat
```

This builds `ReJet.exe` and `rejet.dll` in `build\loader`.

Developers can also launch the game directly:

```text
ReJet.exe <path to default.xbe> [seconds]
```

Developer tools include scripted input, screenshots, captures and a hidden debug menu for area navigation, health and spray can controls, HUD testing and logging. Saving is disabled for the session once a debug tool modifies the game.

Versions follow [Semantic Versioning](https://semver.org/) using the `VERSION` file. Release ZIPs are created from a committed working tree with `python tools/make_release.py`.

<p align="center"><img src="docs/images/banner.png" alt="ReJet" width="600"></p>

<p align="center"><b>Jet Set Radio Future on your PC, from your own disc, with a few modern upgrades.</b></p>

<p align="center">
  <a href="https://github.com/Rossybergg/ReJet/releases"><img alt="Latest release" src="https://img.shields.io/github/v/release/Rossybergg/ReJet?include_prereleases&sort=semver&label=release"></a>
  <a href="https://github.com/Rossybergg/ReJet/releases"><img alt="Downloads" src="https://img.shields.io/github/downloads/Rossybergg/ReJet/total"></a>
  <img alt="Platform: Windows and Steam Deck" src="https://img.shields.io/badge/platform-Windows%20%7C%20Steam%20Deck-0078D6">
  <img alt="Needs your own PAL disc" src="https://img.shields.io/badge/needs-your%20own%20PAL%20disc-orange">
  <br>
  <a href="tests/README.md"><img alt="Unit tests" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2FRossybergg%2FReJet%2Fmain%2Fdocs%2Fbadges%2Ftests.json"></a>
  <a href="tests/README.md"><img alt="Release check" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2FRossybergg%2FReJet%2Fmain%2Fdocs%2Fbadges%2Frelease-check.json"></a>
  <a href="https://github.com/Rossybergg/ReJet/issues"><img alt="Open issues" src="https://img.shields.io/github/issues/Rossybergg/ReJet"></a>
  <a href="https://github.com/Rossybergg/ReJet/commits/feat/alpha9"><img alt="Last commit on alpha 9" src="https://img.shields.io/github/last-commit/Rossybergg/ReJet/feat%2Falpha9?label=alpha%209%20last%20commit"></a>
  <a href="LICENSE"><img alt="Licence" src="https://img.shields.io/github/license/Rossybergg/ReJet"></a>
</p>

---

Jet Set Radio Future never got a PC release. ReJet lets you play your own Xbox copy natively on Windows, at any resolution, in widescreen, with a controller or keyboard, without an emulator.

It works a bit like a translator. Xbox games are 32-bit x86 programs, just like Windows programs, so ReJet loads the game's original code as it is and swaps out the parts that only exist on an Xbox (the graphics chip, the sound hardware, the controllers) for their PC equivalents. The game itself doesn't know the difference. Anything ReJet adds, like widescreen, is a setting you can turn off to get the original back.

> **ReJet is in alpha.** It boots, plays smoothly at 60 fps with music and sound, and the opening chapters have been played through, but you'll find bugs. If you do, please [tell us about them](#found-a-bug): that's the most useful thing you can do right now.

## Screenshots

| | |
|---|---|
| ![Skating in widescreen with the ReJet HUD](docs/images/gameplay.png) | ![A cutscene with a speech bubble](docs/images/dialogue.png) |
| ![The title menu](docs/images/title.png) | ![The map screen](docs/images/map.png) |
| ![2-player versus in split screen with the ReJet HUD](docs/images/versus-race.png) | ![Versus character select](docs/images/versus-select.png) |
| ![An achievement banner in play](docs/images/achievement-banner.png) | ![The achievements wall](docs/images/achievements.png) |
| ![The ReJet menu](docs/images/rejet-menu.png) | ![The ReJet menu's display settings](docs/images/rejet-display.png) |
| ![The ReJet menu's graphics settings](docs/images/rejet-graphics.png) | ![First-time setup](docs/images/setup.png) |

## What you need

- **Windows 10 or 11** (64-bit) and pretty much any graphics card from the last 15 years.
- **About 2.5 GB** of free space.
- **Steam Deck and Linux** work too, through Steam's Proton: see [Playing on a Steam Deck](#playing-on-a-steam-deck). Tested now and then, not for every release.
- **Your own copy of Jet Set Radio Future**, as a disc image (`.iso`) or a folder you've already extracted it to. ReJet doesn't include any part of the game, and never will.

### Which version of the game?

Right now ReJet supports **one version: the European (PAL) Xbox release** of Jet Set Radio Future, the disc sold in Europe and Australia with PAL on the case. The US (NTSC) and Japanese releases lay their game code out differently, so each needs its own support; that's planned but not done yet.

You don't need to work out which version you have: ReJet checks your disc image when you set it up and tells you if it isn't the one it supports. Both trimmed and full-size disc images work.

## Getting started

1. Download the latest release from the [Releases](../../releases) page and unzip it somewhere you can write to, like your Documents folder.
2. Run **ReJet.exe**.
3. The first time, ReJet asks for your game. Pick your disc image and it copies the game files into `%LOCALAPPDATA%\rejet\Game` (you'll see a progress bar), or pick a folder where you've already extracted the game. That's done once: newer versions of ReJet find the game there, next to your saves.
4. That's it. ReJet starts full screen at your screen's own resolution and shape, with all of its improvements on (widescreen, the ReJet HUD, sharp textures and smooth edges) and the game in your Windows language if it has it. Change anything in the ReJet menu; **Display > Use original settings** gives you the Xbox's look, and **Use recommended settings** brings these back.
5. From then on, ReJet.exe goes straight into the game.

Your saves and settings are kept between sessions. **Updating from an older version?** ReJet keeps your settings as they were; choose **Display > Use recommended settings** once to get the new ones.

### Playing on a Steam Deck

1. In **Desktop mode**, unzip ReJet somewhere with room for the game (the SD card is fine), and copy your disc image there too.
2. In Steam, choose **Add a Game > Add a Non-Steam Game**, and pick **ReJet.exe**.
3. Right-click ReJet in your library: **Properties > Compatibility**, tick **Force the use of a specific Steam Play compatibility tool**, and choose a **Proton** version.
4. Back in **Game mode**, start ReJet. The first time, it asks for your game like on a PC.

ReJet spots the Deck and picks settings made for it: full screen on its own screen, running at a smooth 60 fps. To quit, use **Quit ReJet** in the ReJet menu (**Back**, the Deck's button with two squares, left of the screen). To type a bug report note, open the on-screen keyboard with **Steam + X**.

Want artwork in your library? The source code has `tools/art/make_steam_art.ps1`, which makes a cover and banners with ReJet's logo on a PC; set them with **right-click > Manage > Set custom artwork**.

### Controls

| | Controller | Keyboard |
|---|---|---|
| Move | Left stick | W A S D |
| Jump | A | Space or Z |
| Boost dash (needs 10 cans) | B | X |
| Tricks | X / Y | C / V |
| Spray graffiti, talk | RT | E |
| Camera behind you | LT | Q |
| Look around (standing still) | Right stick | I J K L |
| Shuffle | Left stick click | Shift |
| Map | Start | Enter |
| Menus | D-pad | Arrow keys |
| **ReJet menu** | **Back** | **F1** |
| Full screen on or off | | Alt + Enter |

## The ReJet menu

Press **F1**, or **Back** on a controller (the View button on newer Xbox pads), at any time; press it again, or Start, to carry on. The game pauses and the ReJet menu slides in, styled after the game's own Garage screens: a row of tiles on the pause page, and a picture of the paused game beside the settings. It works with a controller (with proper button icons) or the keyboard, and everything you change is saved straight away. Its pause page also leads to the Achievements wall, and the Quit page has **Restart ReJet** to get back to the title screen after a wrong pick.

**Changed in 0.8:** the controller button is now **Back** on its own. Up to 0.7 it was Back and Start together, which Steam also uses (on a PC it brought up Steam's on-screen keyboard when ReJet was added to a Steam library). The game itself never uses Back, so nothing is lost: ReJet keeps the button for its menu and the game never sees it.

## What's new compared with the Xbox

- **Any resolution**, up to 4K: much sharper than the Xbox's 640×480, changed live from the menu.
- **Widescreen** in 16:10, 16:9 or 21:9. You see more of the city at the sides rather than a stretched picture, and the HUD keeps its proper shape. Menu and loading screens, built only for 4:3, are stretched to fill the screen.
- **Full screen or a window**, at whatever size you like, sharp on high-DPI screens.
- **Anti-aliasing** (2x, 4x or 8x MSAA) for smooth edges on the outlines and the city.
- **Sharper textures** with anisotropic filtering (great on floors and roads at an angle).
- **Cleaner 2D**: no dark fringes or stray lines around text and menus at high resolutions.
- **A smoother, clearer boost**: on the Xbox the boost picture only changes every other frame and ghosts over the last one; ReJet shows a fresh, clear picture every frame.
- **Less building pop-in** (new in 0.8, Graphics > Draw distance): the buildings of the nearest zones are drawn as well as the game's own pick, so groups of buildings no longer appear all at once as you skate, and items such as spray cans show from further away.
- **Set up for your machine**: the first start picks full screen at your screen's resolution with everything on; on a Steam Deck, settings that hold a steady 60 fps.
- **Volume control**, mute while you're in another window, an FPS counter, VSync.
- **Smooth frame pacing**: on 60, 120 and 240 Hz displays every frame lines up with the screen's refresh, so motion stays even.
- **Always 60 Hz**: the European disc's 50 Hz mode is gone, so the game always runs at full speed.
- **A choice of HUD** (Game > HUD):
  - *ReJet* (the default): our own HUD, built from the game's look. Everything leans into the direction of travel; trick names in ReJet's own lettering; one boost arrow per 10 cans your character can carry; a health bar that shows each hit; a speed meter that lights up while you boost; scores with thousands separated; how many of the stage's tags are done, with ReJet's own tag marker; the area's name as you enter it (every area); and the current goal on a line under it, in your language. The bottom-left strips slide out of the way while someone calls you. In races: your position, a lap counter and your item. In 2-player split screen (new in 0.8) each player gets their own, smaller copy in their half of the screen.
  - *Refined*: the game's own HUD redrawn in a cleaner cel-shaded style, with new artwork that stays sharp at any resolution. Single player only; split screen uses Classic.
  - *Classic*: the game's own HUD, unchanged.
- **Achievements** (new in 0.8): 66 of ReJet's own, for every area's tags and souls, every character you unlock, each chapter and some big combos. They count what your save already has and stay earned even after a new game. The ReJet menu's Achievements page is a wall of trophies by group that says how to earn each one and how far along you are, and when you earn one a banner slides in on the right with the radio DJ's "goal" call, taken from your own game (Game > Achievement pop-ups and Achievement sound). Details: [docs/ACHIEVEMENTS.md](docs/ACHIEVEMENTS.md).
- **Local versus in widescreen** (new in 0.8): the versus setup screen and 2-player split screen line up in widescreen, each half keeps its HUD in its own place, and Flag matches no longer flick to 4:3.
- **Skip the graffiti warning** at start-up with Start or A, like the logo movies.
- **First-time setup** that finds and checks your game for you.
- **Built-in bug reporting**: one menu option saves everything needed to look into a problem.

### Sharper picture: before and after

The same frame of the intro fly-through, rendered by ReJet with the original look and with its enhancements (zoomed 2x so the pixels show).

**Anti-aliasing** smooths the jagged edges on rails, outlines and buildings:

![Without and with 8x MSAA](docs/images/compare-antialiasing.png)

**Texture filtering** keeps surfaces at an angle, like roofs and roads, crisp instead of smearing:

![Original and 16x texture filtering](docs/images/compare-filtering.png)

## What's planned

- **The rest of the ReJet HUD**: the yellow sign's other states.
- **Right-stick camera control** and **button remapping**.
- **Your own music**: the Xbox let Jet Set Radio Future play songs from its hard drive, and ReJet could map that to a folder on your PC.
- **Fixes from play:** camera clipping, and the last Garage icon that flickers on the Steam Deck.
- Controller rumble on/off.
- **The US and Japanese releases** of the game.
- Further out: HD texture packs, and an experimental smooth-motion mode for high-refresh monitors. The game's logic runs at exactly 60 updates a second, so going above 60 fps means generating in-between frames; [here's why](docs/HIGH_FRAME_RATE.md).

The full list lives in [docs/ENHANCEMENTS.md](docs/ENHANCEMENTS.md), and the plan for the next alpha in [docs/ROADMAP.md](docs/ROADMAP.md).

## Known issues

- The game could occasionally freeze while the music kept playing. 0.6.2 should fix it; if you still get freezes, please report them. If 0.6.2 makes the sound worse for you, open `rejet.ini` next to `ReJet.exe` and add `AudioLock=0` under `[Audio]` to go back to how 0.6.1 handled it (and please tell us).
- The player's shadow on the ground is missing (shadows on the environment are fine).
- A few flickering dark patches on grind rails in the intro fly-through.
- Mostly tested in the first part of the game and in 2-player versus; later levels, 3- and 4-player games and custom soundtracks haven't been tried much yet.
- 60 fps only, as on the Xbox.
- On a Steam Deck, the middle icon on the Garage's Graffiti page can lose its picture while it's selected.
- The ReJet HUD supports single player, practice and 2-player versus. 3- and 4-player versus aren't supported yet, so ReJet shows the Classic HUD there by itself. They will come once more important compatibility work is done.
- With anti-aliasing on, OBS's **Game Capture** records the game without the ReJet HUD (it shows on screen and in screenshots). Use **Window Capture**, or turn anti-aliasing off, for now.
- Some fine textures shimmer as you move (the blinds near the burger shop in Shibuya, and lots in 99th Street).
- In practice Flag the picture can, rarely, flick to 4:3 for a moment.
- With the ReJet HUD, the game's own "GET No." text for a graffiti soul may sometimes still show alongside ReJet's. If you see it, please report it (ReJet menu > Report a bug) while it's on screen.

### The original game's own behaviour

ReJet runs the game's original code as it is, so a few things happen exactly as they did on the Xbox. These aren't ReJet bugs, and ReJet doesn't change the game's own code (at least not until ReJet itself runs as well as we want). Where ReJet can help from the outside, it's planned as a setting you can switch off.

- **Buildings popping in:** each area is split into zones, and each zone has a list of buildings to draw, picked by the original developers to keep the Xbox fast. Crossing into a new zone can make a group of buildings in the distance appear at once. **Graphics > Draw distance** (Nearby or Far) also draws the buildings of the zones around you, so they no longer pop in; Original draws only what the Xbox did. On the Steam Deck it starts on Original: Far drops it to 20 to 30 fps there, and even Nearby dips to 45 when you turn quickly.

The current list is in [docs/KNOWN_BUGS.md](docs/KNOWN_BUGS.md).

## Found a bug?

Thank you! ReJet can gather everything for you:

1. While the problem is on screen, open the ReJet menu (F1, or Back) and choose **Report a bug**. Pick what went wrong and add a short note if you like.
2. ReJet saves a folder in `captures\` next to `ReJet.exe`. Zip it up (right-click it, then *Send to* → *Compressed (zipped) folder*).
3. [Open an issue](../../issues/new/choose) and drag in the zip and `loader.log` from the ReJet folder. `loader.log` is the session you just played; the `logs\` folder only holds older ones.

If ReJet crashed or froze, just attach `loader.log`. Every log and capture records which ReJet version made it.

## Building it yourself

You'll need Visual Studio (2026 is what's tested) with **Desktop development with C++**, and Python 3. Then run:

```
tools\loader\build.bat
```

That puts `ReJet.exe` and `rejet.dll` in `build\loader`. Developers can also pass the game directly (`ReJet.exe <path to default.xbe> [seconds]`); the testing switches (scripted input, screenshots, captures) and the hidden debug menu (jump to any area, full health and cans, a HUD test, logs; saving is off for that session once a tool changes the game) are in [docs/TESTING.md](docs/TESTING.md). How the pieces fit together is in [docs/SUBSYSTEMS.md](docs/SUBSYSTEMS.md), and the day-by-day story is in [docs/PROGRESS.md](docs/PROGRESS.md).

Versions follow [semantic versioning](https://semver.org/) (the `VERSION` file); release zips are made with `python tools/make_release.py` from a committed tree.

## The fine print

- ReJet is a fan project and isn't affiliated with or endorsed by Sega, Smilebit or Microsoft. *Jet Set Radio Future* and *Jet Set Radio* are trademarks of their owners. Please support official releases.
- ReJet contains no game code or assets. You need your own copy of the game, and ReJet checks it before using it.
- ReJet was written independently; it doesn't use code from any other Jet Set Radio Future decompilation or port.
- Most of ReJet's code and notes were written with [Claude Code](https://claude.com/claude-code) (Anthropic), with a human directing, reviewing and play testing.

## Licence

ReJet is free software under the [GNU General Public License v3.0](LICENSE): you can use, share and change it, and if you share a modified version, you share its source code under the same licence too. The licence covers ReJet's own code and files only, never the game. The menu and HUD use the [Barlow](https://github.com/jpt/barlow) font, under the SIL Open Font License 1.1 ([loader/res/fonts/OFL.txt](loader/res/fonts/OFL.txt)).

## Thanks

- **Smilebit and Sega**, for Jet Set Radio Future.
- **ReWhacked**, ReJet's sister project, which proved this approach on *Whacked!*.
- The tools that made the research possible: [Ghidra](https://github.com/NationalSecurityAgency/ghidra), [ghidra-xbe](https://github.com/XboxDev/ghidra-xbe) and the [XbSymbolDatabase](https://github.com/Cxbx-Reloaded/XbSymbolDatabase) it uses, and [Capstone](https://www.capstone-engine.org/).
- The Xbox homebrew and preservation community, for documenting the console in public.

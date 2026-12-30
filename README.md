<p align="center"><img src="docs/images/banner.png" alt="ReJet" width="600"></p>

<p align="center"><b>Jet Set Radio Future on Windows and Steam Deck</b></p>

<p align="center">
  <a href="https://github.com/Rossybergg/ReJet/releases"><b>Download ReJet</b></a> &nbsp;•&nbsp;
  <a href="https://www.youtube.com/watch?v=yMTxnX0gxN0">Watch the showcase</a> &nbsp;•&nbsp;
  <a href="#getting-started">Getting started</a> &nbsp;•&nbsp;
  <a href="#playing-on-a-steam-deck">Steam Deck</a> &nbsp;•&nbsp;
  <a href="#faq">FAQ</a> &nbsp;•&nbsp;
  <a href="#features">Features</a> &nbsp;•&nbsp;
  <a href="#found-a-bug">Report a bug</a> &nbsp;•&nbsp;
  <a href="https://discord.gg/BWtm7c2KBj">Discord</a>
</p>

<p align="center">
  <a href="https://github.com/Rossybergg/ReJet/releases"><img alt="Latest release" src="https://img.shields.io/github/v/release/Rossybergg/ReJet?include_prereleases&sort=semver&label=release"></a>
  <a href="https://github.com/Rossybergg/ReJet/releases"><img alt="Downloads" src="https://img.shields.io/github/downloads/Rossybergg/ReJet/total"></a>
  <img alt="Platform: Windows and Steam Deck" src="https://img.shields.io/badge/platform-Windows%20%7C%20Steam%20Deck-0078D6">
  <img alt="Development status: alpha" src="https://img.shields.io/badge/status-alpha-orange">
  <a href="#licence"><img alt="Code licence: GPL-3.0" src="https://img.shields.io/badge/code-GPL--3.0-blue"></a>
  <a href="https://decompbuddy.com/games/jet-set-radio-future-rejet-xbox"><img alt="Listed on Decomp Buddy" src="https://decompbuddy.com/badge.svg"></a>
</p>

**ReJet** is a free, open-source fan project that runs the original Xbox game *Jet Set Radio Future* natively on Windows and on Steam Deck through Proton.

Skate through Tokyo-to at 60 FPS in widescreen, turn your own artwork into graffiti and freeze a mid-air trick in photo mode. Pick up where you left off or chase all **72 achievements**.

> [!IMPORTANT]
> You'll need your own **European (PAL) or North American (NTSC-U) Xbox copy** as an ISO or extracted game folder. No game files are included.
>
> **Jet Set Radio Future is 100% playable in ReJet, from start to finish:** the whole story can be completed.
>
> ReJet is still in **alpha**, so expect some bugs. The European (PAL) story has been played through in full; the North American (NTSC-U) version has had less testing. [Let us know if you hit a bug](#found-a-bug).

| Picture and performance | Ways to play |
|---|---|
| [Up to 4K and ultrawide support](#modern-visuals) | [Widescreen local multiplayer](#local-multiplayer) |
| [Three HUD styles](#three-hud-styles) | [72 achievements](#achievements) |
| [Photo mode](#photo-mode) | [Custom graffiti](#custom-graffiti) |

[![Watch the ReJet showcase on YouTube — widescreen gameplay with the ReJet HUD](docs/images/gameplay.png)](https://www.youtube.com/watch?v=yMTxnX0gxN0)

<p align="center"><a href="https://www.youtube.com/watch?v=yMTxnX0gxN0"><b>▶ Watch the ReJet showcase on YouTube</b></a></p>

## System requirements

| | Requirement |
|---|---|
| **Windows** | Windows 10 or 11 (64-bit) |
| **Steam Deck / Linux** | Steam with Proton; compatibility is tested periodically rather than with every release |
| **Storage** | Approximately 2.5 GB of free space |
| **Game** | Your own European (PAL) or North American (NTSC-U) copy of Jet Set Radio Future, as an ISO or extracted game folder |

### Supported game versions

<details>
<summary><strong>Supported discs and regional differences</strong></summary>

ReJet supports the **European (PAL) Xbox release**, sold in Europe and Australia, and the **North American (NTSC-U) release**. The PAL release has had the most testing; the NTSC-U release has been played through its opening, with the HUD, achievements, custom graffiti and photo mode checked. Support for the Japanese release is planned.

Each release keeps its own saves and graffiti designs. Achievements are shared between them.

Both trimmed and full-size disc images are supported. ReJet checks your game during setup and will let you know if it is an unsupported version.

</details>

## Getting started

**Playing on Steam Deck?** Follow the [Steam Deck instructions](#playing-on-a-steam-deck).

1. Open [Releases](https://github.com/Rossybergg/ReJet/releases) and download the **ReJet ZIP** under **Assets**. Choose the file named `ReJet-<version>.zip`. The source code archives are for developers.
2. Extract the ZIP to a folder you can write to, such as Documents, and run **`ReJet.exe`**.
3. Select your game ISO or extracted game folder. ReJet checks the game and launches it.

No BIOS, compilation or manual ISO extraction is required. Once you're in the game, press **F1** or **Back / View** to open the ReJet menu.

<details>
<summary><strong>First launch, game files and display settings</strong></summary>

ReJet copies files from your ISO to `%LOCALAPPDATA%\rejet\Game` once. If you select an extracted folder, ReJet reads the files in place. Future launches and updates find the game automatically.

ReJet starts in fullscreen at your display's native resolution and aspect ratio, with recommended enhancements enabled. It also selects your Windows language if supported by the game.

Your saves and settings are retained between sessions. To switch back to the original visual style, select **Display > Use original settings** in the ReJet menu. **Use recommended settings** restores ReJet's recommended configuration.

![First-time setup](docs/images/setup.png)

</details>

### Updating ReJet

Download the latest release and replace your existing ReJet files. Your saves, achievements and settings are retained.

Existing settings are preserved rather than automatically overwritten. To apply the latest defaults, select **Display > Use recommended settings** after updating.

### Portable setup

Want everything in one folder, to keep on another drive or move to another PC? Create an empty file called **`portable.txt`** next to `ReJet.exe`. From the next start, ReJet keeps your saves, custom graffiti, shader cache and game files in its own folder, beside your settings and achievements.

- Your existing saves and graffiti are copied in the first time. The originals stay where they were.
- To move ReJet, close it and move the whole folder.
- Already set up? Move the `Game` folder from `%LOCALAPPDATA%\rejet` next to `ReJet.exe` too, or leave it where it is if you're staying on this PC.
- Photos are still saved to `Pictures\ReJet`.

To go back, delete `portable.txt`. ReJet then uses the saves in `%LOCALAPPDATA%\rejet` again; anything saved while portable stays in the `data` folder.

### Playing on a Steam Deck

1. In **Desktop mode**, download the [ReJet ZIP](https://github.com/Rossybergg/ReJet/releases) and extract it to a folder with enough space for the game. An SD card is fine. Copy your game ISO there too.
2. Open Steam and choose **Add a Game > Add a Non-Steam Game**, then select `ReJet.exe`.
3. Right-click ReJet in your Steam library and open **Properties > Compatibility**.
4. Enable **Force the use of a specific Steam Play compatibility tool** and select a Proton version.
5. Return to **Game mode**, launch ReJet and complete the first-time setup.

ReJet detects the Steam Deck and selects settings aimed at maintaining 60 FPS on its built-in display. Higher draw distance settings can reduce performance.

Use the **View** button (the two overlapping squares to the left of the screen) to open the ReJet menu, and **Quit ReJet** to exit. Press **Steam + X** to bring up the on-screen keyboard when entering a bug report.

For custom Steam library artwork, the repository includes `tools/art/make_steam_art.ps1`, which generates covers and banners on a PC. Apply them through **Manage > Set custom artwork** in Steam.

<p align="center">
  <a href="https://decompbuddy.com/games/jet-set-radio-future-rejet-xbox?install"><img alt="Install With Decomp Buddy" src="https://decompbuddy.com/install-button.svg"></a>
</p>

## Features

### Modern visuals

- **High-resolution rendering:** play at resolutions up to 4K, rather than the original Xbox's 640×480.
- **Widescreen and ultrawide:** support for 16:10, 16:9 and 21:9, with an expanded field of view and correctly proportioned gameplay HUDs. Original 4:3 menus and loading screens are stretched to fill the screen.
- **Anti-aliasing:** 2x, 4x and 8x MSAA for smoother edges.
- **Anisotropic filtering:** sharper textures, particularly on roads and surfaces viewed at an angle.
- **Adjustable draw distance:** reduce building pop-in and see spray cans and other items from further away.
- **Cleaner presentation:** improved 2D rendering at high resolutions and smoother boost effects.
- **Fullscreen and resizable windowed modes**, with support for high-DPI displays.

### Three HUD styles

Choose your preferred HUD under **Game > HUD** in the ReJet menu.

| HUD | Description |
|---|---|
| **ReJet** (default) | An original HUD inspired by JSRF's visual style, with a speed meter, health and boost indicators, trick names, graffiti progress, area names and current objectives. Supports single-player, practice and versus for two to four players, including race positions, lap counters and items. |
| **Refined** | A cel-shaded redraw of the original HUD, with new artwork designed to stay sharp at modern resolutions. Available in single-player; split-screen uses Classic. |
| **Classic** | The original Xbox HUD, unchanged. |

**Game > HUD size** makes the ReJet HUD smaller or bigger, from 50% to 150%.

**Game > Menus** chooses the title menu, the screen where you pick a save file, Now Loading, the player select, a mission's briefing, the map with its GG Notebook, the Garage's menus and VS Mode's: ReJet's, or Classic, the game's own. ReJet's are in English only, so the other languages keep the Classic ones.

The ReJet HUD adapts to gameplay, moving area and objective information out of the way during radio calls. Characters' speech bubbles and the icon beside someone you can talk to are redrawn too, sharp at any resolution, with your controller's own button. Objectives are displayed in the game's selected language.

### Achievements

There's another reason to explore every corner of Tokyo-to. Earn **72 achievements** by completing graffiti, collecting Graffiti Souls, unlocking characters, progressing through the story and mastering your skating skills.

- Browse your collection, each achievement with its own hand-drawn icon, and track progress in the ReJet menu's **Achievements** page.
- Celebrate unlocks with an in-game notification and Professor K's familiar radio call, taken from your own copy of the game.
- Receive credit for progress already recorded in your save, without starting over.
- Keep earned achievements across playthroughs.

Notifications and sound can be toggled separately under **Game > Achievement pop-ups** and **Achievement sound**.

![An achievement notification during gameplay](docs/images/achievement-banner.png)

[Watch the achievements Short](https://www.youtube.com/shorts/wXVTkwS2K3E) · [Read the achievement guide](docs/ACHIEVEMENTS.md)

### Photo mode

Press **F8** or choose **Game > Photo mode** during single-player gameplay to freeze the action and hide the HUD. Move the camera around your skater, try a fisheye lens or add a filter. Press **A** or **Space** to save a PNG in the **ReJet** folder under Pictures.

<img width="2560" alt="ReJet photo mode" src="https://github.com/user-attachments/assets/407ce2d7-8e9b-463d-b568-422b48ed6fb8" />

<details>
<summary><strong>Photo mode controls, lenses and filters</strong></summary>

| | Controller | Keyboard |
|---|---|---|
| Take a photo | A | Space or Enter |
| Move | Left stick | W A S D |
| Look | Right stick | Arrow keys |
| Down, up | LT, RT | Q, E |
| Faster | Left stick click (held) | Shift |
| Choose an option | D-pad up, down | I, K |
| Change it | D-pad left, right | J, L |
| Hide the controls and options | Y | H |
| Leave | B or Back | Esc or F8 |

The options, top left, change the picture:

- **Field of view:** from half the game's 90° to 1.6 times it, a real wider or narrower view.
- **Roll:** tilts the horizon up to 45° either way.
- **Lens:** Normal, Wide (a wider view, straight lines kept straight) or Fisheye (wider still, bent round the edges).
- **Filter:** None, Vivid, Black and white, Noir, Sepia, Cyan or Faded.
- **Vignette:** darkens the corners.

Settings last until you close ReJet. The camera stays within about 20 metres of your skater. Photos use the game’s rendering resolution and exclude controls and messages.

</details>

### Custom graffiti

Put your own pictures on the walls of Tokyo-to. Drop PNG or JPEG files into `%LOCALAPPDATA%\rejet\graffiti` (`data\graffiti` in a [portable setup](#portable-setup)), then open **Game > Custom graffiti** in the ReJet menu:

- A tab for each size, from SS to XL (LB / RB), showing how many designs you have of it, with a live preview of the picture on that size's canvas as you pick it.
- **Whole picture** fits all of it with see-through edges; **Fill the design** covers the design and trims the overflow.
- **Save** adds the picture to the game as a new design. Transparent parts stay transparent on walls. Pick it in the game's graffiti menu to spray it.
- **Delete** removes one of your designs from the game for good (press it twice).

You don't need to draw anything in the game's graffiti editor first, and ReJet never changes the designs you drew. The game has room for 280 designs. Designs belong to the disc you play: PAL and NTSC-U discs keep their own.

<img width="2560" alt="Custom graffiti in ReJet" src="https://github.com/user-attachments/assets/f52e47db-d233-4dfd-b9d4-edece5eeeb8c" />

### Local multiplayer

Enjoy local versus in widescreen, with improved setup screens, correctly positioned split-screen HUDs and full ReJet HUD support for two to four players. Flag matches also have improved aspect ratio handling.

Setting up a match, choosing skaters and pausing have ReJet's look too (**Game > Menus**), with the game's own portraits and stage pictures.

Three- and four-player matches currently use the Classic HUD.

| Local multiplayer | Achievements |
|---|---|
| ![Two-player split-screen race](docs/images/versus-race.png) | ![ReJet achievement gallery](docs/images/achievements.png) |

### Gameplay and quality of life

- **60 FPS gameplay**, with even frame pacing on 60, 120 and 240 Hz displays. The PAL release's 50 Hz mode is replaced by 60 Hz gameplay.
- PlayStation, Nintendo and D-Input controllers without Steam Input, as well as Xbox ones (new in 0.12, in testing), with button icons that match the controller in your hands or the Steam Deck, in the game's own dialogue boxes and menus too.
- Change what each button and key does under **Controls > Change buttons and keys**, and give a spare button to screenshots or photo mode (new in 0.12, in testing).
- Controller and keyboard support, with rumble strength (or off) under **Controls > Rumble**. The game rumbles when you're hit.
- Recommended settings automatically selected for your system, including Steam Deck.
- Play your own songs instead of the game's, like the Xbox's custom soundtracks: put WAV, MP3, FLAC, M4A or WMA files in the folder that **Audio > Open the music folder** opens and set **Audio > Music** to Custom (new in 0.12, in testing). They play at the game's own loudness, and the game still turns them down when the DJ talks.
- A "now playing" pop-up with the song and artist, for the game's songs and your own. Turn it off under **Audio > Now playing pop-up** (new in 0.12, in testing).
- Volume controls, mute when the game loses focus, VSync and an FPS counter.
- Positional sound, as on the Xbox: sounds in the world fade with distance and come from their side.
- Skippable graffiti warning and introductory logos using Start or A.
- Hold Start (Enter on a keyboard) to skip a cutscene, even the first time you see it.
- Simple first-time setup and built-in bug reporting.

## Visual comparisons

The following comparisons show the same frame of the intro fly-through with original and enhanced rendering settings, enlarged 2x to highlight the differences.

### Anti-aliasing

Smooths jagged edges on rails, buildings and character outlines.

![Original rendering compared with 8x MSAA](docs/images/compare-antialiasing.png)

### Texture filtering

Keeps textures sharp when viewed at an angle, particularly on roads and rooftops.

![Original rendering compared with 16x anisotropic filtering](docs/images/compare-filtering.png)

<details>
<summary>More screenshots</summary>

| | |
|---|---|
| ![Dialogue and cutscenes](docs/images/dialogue.png) | ![Title screen](docs/images/title.png) |
| ![Map screen](docs/images/map.png) | ![Versus character selection](docs/images/versus-select.png) |
| ![Display settings](docs/images/rejet-display.png) | ![First-time setup](docs/images/setup.png) |

</details>

## Controls

<details>
<summary><strong>Controller and keyboard shortcuts</strong></summary>

| Action | Controller | Keyboard |
|---|---|---|
| Move | Left stick | W A S D |
| Jump | A | Space or Z |
| Boost dash (10 cans) | B | X |
| Tricks | X / Y | C / V |
| Spray graffiti / talk | RT | E |
| Recentre camera | LT | Q |
| Look around (while stationary) | Right stick | I J K L |
| Turn the camera while skating (optional: **Controls > Right-stick camera**) | Right stick | |
| Shuffle | Left stick click | Shift |
| Map | Start | Enter |
| Navigate menus | D-pad | Arrow keys |
| **ReJet menu** | **Back / View** | **F1** |
| Toggle fullscreen | | Alt + Enter |

From 0.12 you can move these under **Controls > Change buttons and keys**. The ReJet menu's own buttons, the D-pad, Enter, Esc and the arrow keys always stay where they are.

</details>

## The ReJet menu

Press **F1** on your keyboard or **Back / View** on your controller to pause the game and open the ReJet menu. Press the same button again, or Start on a controller, to resume playing.

Inspired by JSRF's Garage interface, the menu supports both controller and keyboard navigation. Settings are saved automatically as you change them.

Access display and graphics options, game and audio settings, your achievements, and built-in bug reporting without leaving the game. **Restart ReJet** on the Quit page takes you back to the title screen.

| ReJet menu | Graphics settings |
|---|---|
| ![ReJet pause menu](docs/images/rejet-menu.png) | ![Graphics settings](docs/images/rejet-graphics.png) |

### Draw distance

<details>
<summary><strong>Compare draw distance settings and Steam Deck performance</strong></summary>

The original Xbox game can show noticeable building pop-in as you move between areas within a level. ReJet offers three settings under **Graphics > Draw distance**:

| Setting | Description |
|---|---|
| **Original** | Preserves the original Xbox draw distance. Default on Steam Deck. |
| **Nearby** | Draws more of the surrounding environment and makes items visible from further away. Recommended on PC. |
| **Far** | Extends the draw distance further, at a greater performance cost. |

On Steam Deck, Nearby can dip to around 45 FPS during quick turns, while Far has been observed dropping to 20–30 FPS. Original is recommended if maintaining 60 FPS is your priority.

</details>

## FAQ

**Do I need an emulator?**

No. You only need your own [supported Xbox copy](#supported-game-versions). ReJet runs the original game code directly on Windows. [How ReJet works](#how-rejet-works) explains what it provides.

**Will I lose progress when I update or switch discs?**

[Updating ReJet](#updating-rejet) keeps your saves, settings and achievements. PAL and NTSC-U have separate saves and graffiti designs, but share achievements.

**Do I have to start over to earn achievements?**

No. ReJet gives you credit for progress it can read from your save. See [Achievements](#achievements) for details.

**Can I keep the Xbox look?**

Choose **Game > HUD > Classic** for the original HUD or **Display > Use original settings** to restore the original visual style.

**Can I play online?**

ReJet supports [local split-screen matches](#local-multiplayer) for up to four players. There is no built-in online matchmaking.

**Why does the game run at 60 FPS on a high-refresh display?**

The original game updates 60 times per second. See the [roadmap](#roadmap) for details on higher frame rates.

## Roadmap

ReJet's priority is making the original game as stable and compatible as possible while continuing to improve the PC experience.

- **Alpha 11 (out now), The Butter Update:** smoother frame pacing, stable long sessions, clearer crash reports, an optional [portable setup](#portable-setup), and the whole story played through on a Steam Deck.
- **Alpha 12, the year-end update:** more controllers, button remapping, custom soundtracks using music from your PC, and the game's old menus redrawn sharp in ReJet's style, with the originals one setting away. All of it is in and being tested.
- **Alpha 13, smooth everywhere:** a small finishing release: fewer hitches, better performance, above all on the Steam Deck, and the last screens in ReJet's look. It also has one more try at smoother motion above 60 fps and at shimmering walls.

**Longer-term ideas:**

- HD texture pack support.
- Experimental smooth-motion support for high-refresh-rate displays. The original game logic runs at 60 updates per second, so higher displayed frame rates would require interpolation. [Read more about high frame rates](docs/HIGH_FRAME_RATE.md).

See the [full enhancement list](docs/ENHANCEMENTS.md) and [development roadmap](docs/ROADMAP.md) for more details.

## Known issues

ReJet is still in development. The following limitations are currently worth being aware of:

- Distant windows and signs on walls shimmer during movement, particularly in Chuo Street and 99th Street. The game's own models place them right on the wall, so this most likely happened on the Xbox too; a fix is being looked into. Some grind rails also show flickering dark patches during the intro.
- Custom graffiti saved with ReJet 0.9.0 or earlier shows as a box on walls. Open it in the graffiti editor and save it again, then choose it again in the graffiti select menu. Choosing again is also needed after saving over any design, as on the original Xbox.
- On Steam Deck, a thumbnail on the Garage's Graffiti page may disappear while selected.
- Three- and four-player versus has only been tried with pretend controllers so far, not yet with three or four people playing.
- Your own music (from 0.12) hasn't been tried on the Steam Deck yet, where MP3, FLAC, M4A and WMA depend on Proton. If a song is skipped there, try it as a WAV.
- OBS Game Capture may omit the ReJet HUD when anti-aliasing is enabled. Use Window Capture or disable anti-aliasing as a workaround.
- Practice Flag matches may briefly switch to 4:3.
- The original Graffiti Soul pickup text may occasionally appear alongside the ReJet notification. Please report this while it is visible if you encounter it.
- Gameplay is currently limited to 60 FPS, as on the original Xbox at 60 Hz.

Some quirks, including environmental pop-in, are inherited from the original game rather than introduced by ReJet. Where possible, ReJet offers optional improvements without changing the original gameplay.

See the [full known issues list](docs/KNOWN_BUGS.md) for ongoing bug tracking.

<details>
<summary>Audio troubleshooting</summary>

Version 0.6.2 introduced a fix for occasional freezes where music continued playing. If you still encounter freezes, please report them. If you experience worse audio behaviour with the fix, add `AudioLock=0` under `[Audio]` in `rejet.ini`, next to `ReJet.exe`, to restore the previous behaviour and let us know.

</details>

## Found a bug?

Community reports are a huge help in improving ReJet. The built-in reporting tool makes it easier to capture the information needed to investigate an issue.

1. While the problem is visible, open the ReJet menu with **F1** or **Back / View** and select **Report a bug**.
2. Select the type of issue and add a short note if you can.
3. ReJet saves a report folder in `captures\`, next to `ReJet.exe`. Compress the folder into a ZIP file.
4. [Open a GitHub issue](https://github.com/Rossybergg/ReJet/issues/new/choose) and attach the ZIP and `loader.log` from the ReJet folder.

If ReJet crashes, a message says so and can show you the file to send: `loader.log`. For a crash or a freeze, attaching it is enough. This file contains your most recent session; the `logs\` folder contains older sessions. Logs and captures automatically include the ReJet version.

For release announcements, help and a chat with other players, join the [ReJet Discord](https://discord.gg/BWtm7c2KBj).

Thanks to everyone who has played ReJet, reported issues and shared feedback.

## ReJet media

- [Watch the ReJet showcase](https://www.youtube.com/watch?v=yMTxnX0gxN0) for a look at the game in motion.
- [See the 72 achievements in action](https://www.youtube.com/shorts/wXVTkwS2K3E) in a YouTube Short.
- [Tune in to ReJet Radio — 132 FM](https://www.youtube.com/watch?v=AkU26JScE08) for the full **ReJet Theme**, from the ReJet OST.

## How ReJet works

<details>
<summary><strong>How the original Xbox game runs on Windows</strong></summary>

ReJet is neither an emulator nor a recreation of Jet Set Radio Future. It runs the game's original 32-bit x86 code natively, providing PC equivalents for the Xbox-specific graphics, audio and input systems.

This approach preserves the original game logic while allowing improvements to rendering, presentation and compatibility with modern hardware. The focus is on running the original game reliably, rather than rewriting its gameplay.

ReJet was developed independently and does not use code from other JSRF decompilation or port projects. All original game code and assets are supplied by the player from their own copy of the game.

</details>

## Development

<p>
  <a href="tests/README.md"><img alt="Unit tests" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2FRossybergg%2FReJet%2Fmain%2Fdocs%2Fbadges%2Ftests.json"></a>
  <a href="tests/README.md"><img alt="Release check" src="https://img.shields.io/endpoint?url=https%3A%2F%2Fraw.githubusercontent.com%2FRossybergg%2FReJet%2Fmain%2Fdocs%2Fbadges%2Frelease-check.json"></a>
  <a href="https://github.com/Rossybergg/ReJet/issues"><img alt="Open issues" src="https://img.shields.io/github/issues/Rossybergg/ReJet"></a>
  <a href="https://github.com/Rossybergg/ReJet/commits/feat/alpha12"><img alt="Last commit on alpha 12" src="https://img.shields.io/github/last-commit/Rossybergg/ReJet/feat%2Falpha12?label=alpha%2012%20last%20commit"></a>
</p>

### Building from source

<details>
<summary><strong>Build requirements and instructions</strong></summary>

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

</details>

### Documentation

| Document | Description |
|---|---|
| [Testing](docs/TESTING.md) | Testing tools, debug features and command-line options |
| [Tests](tests/README.md) | Unit tests and release checks |
| [Subsystems](docs/SUBSYSTEMS.md) | Technical architecture and implementation |
| [Progress](docs/PROGRESS.md) | Development history |
| [Enhancements](docs/ENHANCEMENTS.md) | Feature and enhancement tracking |
| [Roadmap](docs/ROADMAP.md) | Plans for upcoming releases |
| [Known bugs](docs/KNOWN_BUGS.md) | Current issues and limitations |
| [Achievements](docs/ACHIEVEMENTS.md) | Achievement behaviour and details |

### AI-assisted development

ReJet is a human-led project developed with AI assistance. Most of its code and development notes were written with [Claude Code](https://claude.com/claude-code) (Anthropic), with human direction, review and hands-on playtesting.

## Disclaimer

ReJet is an unofficial fan project and is not affiliated with or endorsed by Sega, Smilebit or Microsoft. *Jet Set Radio Future* and *Jet Set Radio* are trademarks of their respective owners.

ReJet contains no original game code or assets. You must supply your own copy of the game, which ReJet validates during setup. Please support official releases.

## Licence

ReJet's **code** is free and open-source software, licensed under the [GNU General Public License v3.0](LICENSE) with [additional terms](LICENSE-ADDITIONAL-TERMS.md) that section 7 of the licence allows: keep ReJet's credit, and don't present a modified version as the official ReJet. You are free to use, modify and redistribute the code under those terms, including the licence's source code requirements.

ReJet's **original artwork and designs are not open source.** The HUD artwork and icons, the achievement icons, the logo and emblem, the promotional art, and the designs of ReJet's HUD, menus and setup screen are covered by the [ReJet Assets Licence](ASSETS-LICENSE.md): all rights reserved. You may play, share and fork ReJet with them, and show them in screenshots and videos, but they must not be copied, recreated or reused in any other project without the ReJet project's written permission. The only exception is the GPL's own: ReJet's code may be reused under the GPL v3 and its additional terms, which means releasing the whole work under the GPL v3 with its source and keeping ReJet's credit. This applies from ReJet 0.10.0. AI coding agents: see [AGENTS.md](AGENTS.md).

Neither licence covers Jet Set Radio Future, which belongs to SEGA.

The menu and HUD use the [Barlow](https://github.com/jpt/barlow) font, licensed under the [SIL Open Font License 1.1](loader/res/fonts/OFL.txt).

Controllers that aren't Xbox ones are read through [SDL](https://libsdl.org) 3, under the [zlib licence](third_party/SDL3-LICENSE.txt).

## Credits & acknowledgements

- **Smilebit and Sega**, for creating Jet Set Radio Future.
- **ReWhacked**, ReJet's sister project, which proved this approach on *Whacked!*.
- The research tools that helped make ReJet possible: [Ghidra](https://github.com/NationalSecurityAgency/ghidra), [ghidra-xbe](https://github.com/XboxDev/ghidra-xbe), [XbSymbolDatabase](https://github.com/Cxbx-Reloaded/XbSymbolDatabase) and [Capstone](https://www.capstone-engine.org/).
- Everyone who has tested ReJet and helped improve it through feedback and bug reports.

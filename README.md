<p align="center"><img src="docs/images/banner.png" alt="ReJet" width="600"></p>

<p align="center"><b>Jet Set Radio Future on Windows and Steam Deck</b></p>

<p align="center">
  <a href="https://github.com/Rossybergg/ReJet/releases"><b>Download ReJet</b></a> &nbsp;•&nbsp;
  <a href="https://www.youtube.com/watch?v=yMTxnX0gxN0">Watch the showcase</a> &nbsp;•&nbsp;
  <a href="#getting-started">Getting started</a> &nbsp;•&nbsp;
  <a href="#playing-on-a-steam-deck">Steam Deck</a> &nbsp;•&nbsp;
  <a href="#features">Features</a> &nbsp;•&nbsp;
  <a href="#rejet-radio">ReJet Radio</a> &nbsp;•&nbsp;
  <a href="#guides">Guides</a> &nbsp;•&nbsp;
  <a href="#faq">FAQ</a> &nbsp;•&nbsp;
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

Skate through Tokyo-to at 60 FPS in widescreen, with your own music on the radio, your own artwork on the walls and the controller you already own. Freeze a mid-air trick in photo mode, take on friends in split screen, or chase all **72 achievements**.

> [!IMPORTANT]
> You'll need your own **European (PAL) or North American (NTSC-U) Xbox copy** as an ISO or extracted game folder. No game files are included.
>
> **Playable from start to finish.** I’ve played through the entire European (PAL) story on Steam Deck, from the first mission to the credits. The North American (NTSC-U) version has had less testing.
>
> ReJet is still in **alpha**. If something goes wrong, [let me know](#found-a-bug).

[![Skating over Shibuya with the ReJet HUD](docs/images/gameplay.png)](https://www.youtube.com/watch?v=yMTxnX0gxN0)

<p align="center"><a href="https://www.youtube.com/watch?v=yMTxnX0gxN0"><b>▶ Watch the ReJet showcase on YouTube</b></a></p>

### What’s new in Alpha 12 (0.12.0)

- **[Over 25 redesigned screens](#new-menus)**, from Press Start to the Garage. Prefer the originals? Switch back to Classic at any time.
- **[A new look for VS Mode](#local-multiplayer)**, from choosing your skater to the final results. All four players get the ReJet HUD in split screen.
- **[Your own soundtrack](#your-own-music)**, complete with DJ interruptions. Try the eight tracks on [ReJet OST Vol. 1](#rejet-radio).
- **[More controllers and full remapping](#controllers)**, with matching button icons for PlayStation, Nintendo, Xbox and Steam Deck.
- **[Velocity 2.0](#three-hud-styles)**, a sharper ReJet HUD that leaves more of Tokyo-to in view.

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

ReJet supports the **European (PAL) Xbox release**, sold in Europe and Australia, and the **North American (NTSC-U) release**. The PAL release has had the most testing; the NTSC-U release has been played through its opening, with the HUD, achievements, custom graffiti and photo mode checked. Support for the Japanese release is a longer-term goal.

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

<img src="docs/images/setup.png" width="560" alt="First-time setup">

</details>

<a id="portable-setup"></a>
### Updating and portable setup

To update, copy the new release's files over your old ones. Your saves, achievements and settings are kept. To keep everything in one folder, create an empty file called **`portable.txt`** next to `ReJet.exe`. [Updating, saves and portable setup](docs/guides/SAVES_AND_PORTABLE.md) has the details.

### Playing on a Steam Deck

Extract ReJet in Desktop mode, add `ReJet.exe` to Steam as a non-Steam game, and turn on Proton for it under **Properties > Compatibility**. ReJet spots the Deck and picks settings aimed at 60 FPS. The [Steam Deck guide](docs/guides/STEAM_DECK.md) goes through it step by step.

<p align="center">
  <a href="https://decompbuddy.com/games/jet-set-radio-future-rejet-xbox?install"><img alt="Install With Decomp Buddy" src="https://decompbuddy.com/install-button.svg"></a>
</p>

## Features

### New menus

![The original map beside ReJet's](docs/images/compare-map.png)

More than 25 of the game's own screens have been redrawn in ReJet's style: the title menu, save files, loading screen, player select, map, mission briefings, the whole Garage, the graffiti editor and VS Mode. The map also shows what you've found **out of the total**.

| | |
|---|---|
| ![Title menu](docs/images/title-menu.png) | ![Player select](docs/images/player-select.png) |
| ![The Garage's sound page](docs/images/garage-sound.png) | ![The graffiti editor](docs/images/graffiti-editor.png) |

Prefer the originals? Set **Game > Menus** to Classic. The new menus are in English only, so other languages keep the original ones.

### Your own music

Open **Audio > Open the music folder**, drop in your tracks and set **Audio > Music** to **Custom**. ReJet matches the volume to the original soundtrack and turns it down when DJ Professor K cuts in.

The Now Playing pop-up shows the track and artist on 132 FM, even when you’re listening to the original soundtrack.

**[Guide → Play your own music](docs/guides/CUSTOM_MUSIC.md)**

![The now playing pop-up](docs/images/now-playing.png)

ReJet supports WAV, MP3, FLAC, M4A and WMA on Windows. Custom music is still untested on Steam Deck. Try WAV first.

### ReJet Radio

**[Download ReJet OST Vol. 1](https://github.com/Rossybergg/ReJet/releases/download/v0.12.0/ReJet-OST-Vol.1.zip)** (MP3, 62 MB)

Eight original tracks to skate to in Tokyo-to. [Listen to ReJet Theme on 132 FM](https://www.youtube.com/watch?v=AkU26JScE08).

<p align="center"><img src="docs/images/ost_vol1.png" width="420" alt="ReJet OST Vol. 1 album cover"></p>

*ReJet Theme · Wet Paint! · Shutters Down · Exact Change · No Ticket · Low Battery · Rooftop Weather · Dead Air*

Extract the MP3s into your [music folder](docs/guides/CUSTOM_MUSIC.md) and choose **Custom** under **Audio > Music**.

You may share the songs for free and use them in videos and streams about ReJet, with credit to "ReJet OST Vol.1 by ReJet". Please don't sell them or upload them as your own.

### Custom graffiti

Put your own pictures on the walls of Tokyo-to. Drop in a PNG or JPEG, choose a size and save it as a design. You don't need to draw anything in the game's editor.

You can change what you spray without going back to the Garage: press **Start** and choose **Graffiti**. Tags of that size you've already sprayed in the area change too.

**[Guide → Add your own graffiti](docs/guides/CUSTOM_GRAFFITI.md)**

![Turning a picture into a graffiti design](docs/images/custom-graffiti.png)

### Controllers

PlayStation, Nintendo and D-Input controllers work alongside Xbox ones, without Steam Input. The buttons on screen match the controller in your hands, in the game's own dialogue and menus too, and you can change what every button and key does.

**[Guide → Set up your controller and remap buttons](docs/guides/CONTROLS.md)**

![Changing a button, with PlayStation icons](docs/images/change-buttons.png)

### Photo mode

While skating, press **F8** or open the ReJet menu and choose **Game > Photo mode**. The action freezes so you can move the camera around your skater, try a fisheye lens or add a filter before taking your shot.

**[Guide → Explore photo mode controls, lenses and filters](docs/guides/PHOTO_MODE.md)**

![Photo mode](docs/images/photo-mode.png)

### Achievements

Earn **72 achievements** for graffiti, Graffiti Souls, characters, the story and your skating. Each unlock comes with a call from Professor K, played from your own copy of the game. Progress already in your save counts, so there's no need to start over.

| | |
|---|---|
| ![The achievements page](docs/images/achievements.png) | ![An achievement unlocked while skating](docs/images/achievement-banner.png) |

[Watch the achievements Short](https://www.youtube.com/shorts/wXVTkwS2K3E) · [Read the achievement guide](docs/ACHIEVEMENTS.md)

### Three HUD styles

Choose **Game > HUD** to switch styles and **Game > HUD size** to adjust the scale. You can mix and match the HUD and menus.

| Style | What you see | Split screen |
|---|---|---|
| **ReJet** (default) | Velocity 2.0 adds speed, boost, combo and graffiti progress to the corners of the screen. | Up to four players |
| **Refined** | The Xbox layout redrawn with crisp, cel-shaded artwork. | Switches to Classic |
| **Classic** | The original Xbox HUD, unchanged. | Original Xbox HUD |

| ReJet | Refined | Classic |
|---|---|---|
| ![The ReJet HUD](docs/images/hud-rejet.png) | ![The Refined HUD](docs/images/hud-refined.png) | ![The Classic HUD](docs/images/hud-classic.png) |

**Velocity 2.0** gives each area its own illustrated introduction, then shrinks it into the corner as you skate. The combo strip tracks your tricks and multiplier, and a flash lets you know when you can boost.

The arrow and sign that lead you to another area are ReJet's own too, and radio calls show who’s on air. Speech bubbles say who’s talking and use the button icons for your controller.

| Radio calls | Speech bubbles |
|---|---|
| ![A radio call while skating](docs/images/radio-call.png) | ![A redrawn speech bubble](docs/images/speech-bubble.png) |

### Local multiplayer

Play **VS Mode** with two to four players in widescreen split screen. Check your match settings as you go, compare skater stats and see which graffiti each player will spray.

![Four players in Graffiti Wars, each with their own ReJet HUD](docs/images/versus-four-players.png)

Follow the new race countdown, keep an eye on everyone’s score in Graffiti Wars and see how you placed at the finish.

![The countdown to a two-player race](docs/images/versus-countdown.png)

**Playing with three or four people?** So far I’ve only tested those setups with simulated controllers. [Let me know how your match goes](#found-a-bug), including which controllers you used.

### Modern visuals

- **Up to 4K,** rather than the original 640×480.
- **Widescreen and ultrawide:** 16:10, 16:9 and 21:9 with a wider field of view.
- **Anti-aliasing and anisotropic filtering** for smoother edges and sharper textures. See the [comparisons](docs/guides/GRAPHICS.md#comparisons).
- **Draw distance:** less building pop-in, and items visible from further away.
- **Full screen and resizable windows,** with support for high-DPI displays.

### Gameplay and quality of life

- **60 FPS** with even frame pacing on 60, 120 and 240 Hz displays. The PAL version runs at 60 Hz too.
- **High frame rate mode (experimental):** up to 120 FPS for smoother motion, on a 120 Hz or faster display. Off by default. See [how it works](docs/guides/GRAPHICS.md#high-frame-rate-mode).
- Hold Start (Enter on a keyboard) to skip any cutscene, even the first time.
- Skip the graffiti warning and the logos with Start or A.
- An optional right-stick camera, and rumble with adjustable strength.
- Positional sound, as on the Xbox, separate music and sound effects volumes, and mute in the background.
- Recommended settings chosen for your PC or Steam Deck, and built-in bug reporting.

## Guides

| Guide | What's in it |
|---|---|
| **[Add your own graffiti](docs/guides/CUSTOM_GRAFFITI.md)** | Step by step, with the best picture sizes |
| **[Play your own music](docs/guides/CUSTOM_MUSIC.md)** | Adding songs, albums in order, and what to do if one won't play |
| **[Controllers and controls](docs/guides/CONTROLS.md)** | Default controls, supported controllers and changing buttons |
| **[Photo mode](docs/guides/PHOTO_MODE.md)** | Controls, lenses, filters and tips |
| **[Graphics settings](docs/guides/GRAPHICS.md)** | What each does, draw distance and comparisons |
| **[Steam Deck](docs/guides/STEAM_DECK.md)** | Setup and performance |
| **[Updating, saves and portable setup](docs/guides/SAVES_AND_PORTABLE.md)** | Where your files are and how to move them |
| **[Achievements](docs/ACHIEVEMENTS.md)** | How each one is earned |

## Controls

<details>
<summary>Show default controls</summary>

| Action | Controller | Keyboard |
|---|---|---|
| Move | Left stick | W A S D |
| Jump | A | Space or Z |
| Boost dash (10 cans) | B | X |
| Tricks | X / Y | C / V |
| Spray graffiti, talk | RT | E |
| Camera behind you | LT | Q |
| Map | Start | Enter |
| **ReJet menu** | **Back / View** | **F1** |
| Photo mode | | F8 |

The full list, and how to change it, is in [Controllers and controls](docs/guides/CONTROLS.md).

</details>

## The ReJet menu

Press **F1** on your keyboard or **Back / View** on your controller to pause the game and open the ReJet menu. Everything ReJet adds is in here, and settings save as you change them. Press the same button again, or Start on a controller, to carry on skating.

| | |
|---|---|
| ![The ReJet menu](docs/images/rejet-menu.png) | ![Graphics settings](docs/images/rejet-graphics.png) |

## FAQ

**Do I need an emulator?**

No. You only need your own [supported Xbox copy](#supported-game-versions). ReJet runs the original game code directly on Windows. [How ReJet works](#how-rejet-works) explains what it provides.

**Will I lose progress when I update or switch discs?**

[Updating ReJet](docs/guides/SAVES_AND_PORTABLE.md#updating-rejet) keeps your saves, settings and achievements. PAL and NTSC-U have separate saves and graffiti designs, but share achievements.

**Do I have to start over to earn achievements?**

No. ReJet gives you credit for progress it can read from your save. See [Achievements](#achievements) for details.

**Can I keep the Xbox look?**

Yes. **Display > Use original settings** brings back the original look, menus and HUD in one go. You can also set **Game > HUD** and **Game > Menus** to Classic separately.

**How do I add my own graffiti or music?**

There's a guide for each: [graffiti](docs/guides/CUSTOM_GRAFFITI.md) and [music](docs/guides/CUSTOM_MUSIC.md).

**Will my controller work?**

Xbox, PlayStation, Nintendo and many D-Input controllers do. [Controllers and controls](docs/guides/CONTROLS.md) has the details.

**Can I play online?**

ReJet supports [local split-screen matches](#local-multiplayer) for up to four players. There is no built-in online matchmaking.

**Why does the game run at 60 FPS on a high-refresh display?**

The original game updates 60 times per second. For smoother motion, try the experimental [High frame rate mode](docs/guides/GRAPHICS.md#high-frame-rate-mode) under **Graphics**.

## Roadmap

With most of the big features in place, I’m focusing on performance, compatibility and bug fixes as ReJet moves towards its first release candidate.

**Alpha 13 · Performance and polish**

- Reduce hitches during gameplay, especially on Steam Deck.
- Investigate flickering patches on grind rails.
- Polish the new experimental [High frame rate mode](docs/guides/GRAPHICS.md#high-frame-rate-mode) (up to 120 FPS) with feedback from players.

**Longer term** I’d like to support the Japanese release and HD texture packs.

**Want to help test?** I’m especially keen to hear from anyone playing through the North American story, using PlayStation or Nintendo controllers, trying custom music on Steam Deck or playing three- and four-player matches. [Send a report](#found-a-bug).

[Full enhancement list](docs/ENHANCEMENTS.md) · [Development roadmap](docs/ROADMAP.md)

## Known issues

ReJet is still in development. The following limitations are currently worth being aware of:

- Some grind rails show flickering dark patches during the intro.
- Custom graffiti saved with ReJet 0.9.0 or earlier shows as a box on walls. Open it in the graffiti editor and save it again, then choose it again in the graffiti select menu. Choosing again is also needed after saving over any design, as on the original Xbox.
- On Steam Deck, a thumbnail on the Garage's Graffiti page may disappear while selected, with **Game > Menus** set to Classic.
- Three- and four-player versus, and PlayStation and Nintendo controllers, have only been tested with simulated controllers so far. Reports from real ones are very welcome.
- Your own music hasn't been tested on the Steam Deck yet, where MP3, FLAC, M4A and WMA depend on Proton. If a song is skipped there, try it as a WAV.
- Buttons named in the game's text, such as "Right Trigger", keep their Xbox names on other controllers.
- OBS Game Capture may omit the ReJet HUD when anti-aliasing is enabled. Use Window Capture or disable anti-aliasing as a workaround.
- Practice Flag matches may briefly switch to 4:3.
- The original Graffiti Soul pickup text may occasionally appear alongside the ReJet notification. Please report this while it is visible if you encounter it.
- The game itself updates 60 times a second, as on the original Xbox at 60 Hz. The experimental High frame rate mode draws extra frames between those, and may flicker in places.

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
  <a href="https://github.com/Rossybergg/ReJet/commits/main"><img alt="Last commit on main" src="https://img.shields.io/github/last-commit/Rossybergg/ReJet/main?label=last%20commit"></a>
</p>

### Documentation

| Document | Description |
|---|---|
| **[Building from source](docs/BUILDING.md)** | Requirements, build and developer options |
| **[Testing](docs/TESTING.md)** | Testing tools, debug features and command-line options |
| **[Tests](tests/README.md)** | Unit tests and release checks |
| **[Subsystems](docs/SUBSYSTEMS.md)** | Technical architecture and implementation |
| **[Progress](docs/PROGRESS.md)** | Development history |
| **[Enhancements](docs/ENHANCEMENTS.md)** | Feature and enhancement tracking |
| **[Roadmap](docs/ROADMAP.md)** | Plans for upcoming releases |
| **[Known bugs](docs/KNOWN_BUGS.md)** | Current issues and limitations |
| **[Achievements](docs/ACHIEVEMENTS.md)** | Achievement behaviour and details |

### AI-assisted development

I’m a software developer and lifelong JSRF fan. I use [Claude Code](https://claude.com/claude-code) extensively on ReJet, including for most of the code and development notes. I’m responsible for the architecture, design decisions, code review, hands-on testing and releases.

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

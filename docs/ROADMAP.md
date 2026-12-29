# Roadmap

What's being worked on, what comes after, and what each release delivered. Plans change with what testing finds. How things were done is in [PROGRESS.md](PROGRESS.md), open problems in [KNOWN_BUGS.md](KNOWN_BUGS.md), and enhancements in [ENHANCEMENTS.md](ENHANCEMENTS.md).

## Alpha 11: The Butter Update (in progress, 0.11.0-dev)

The opening chapters have had most of the testing so far. This alpha is about being able to play the whole game with confidence: finish the story, and stay stable in long sessions. A bug that blocks the story comes before anything else on this list.

1. **Long sessions:** measure how ReJet's memory grows as you move between areas, and free what the game has finished with.
2. **Crashes and saved data:** say so when ReJet crashed, with a log that shows where, and never leave a half-written achievements file.
3. **The whole story, played through** (done, on a Steam Deck) on the PAL disc, fixing what gets in the way. A save is kept at each chapter (privately: it's game data), so later builds can be checked anywhere in the story.
4. **Checks that run by themselves** (done): the build and unit tests on GitHub for every push; in the release gate, the NTSC-U disc, a save and load, and a limit on memory growth.
5. **Smooth frame pacing** (done, [KNOWN_BUGS.md](KNOWN_BUGS.md)): frames are now finished before they're due, so they show for the right length of time even when the graphics card is saving power (99% in play at 240 Hz, from about 85%). 60 Hz and the Steam Deck are checked too, and the release gate now measures it. The last few late frames (0.3% to 0.5%) were looked into and left as they are.
6. **Portable setup** ([issue 12](https://github.com/Rossybergg/ReJet/issues/12)): done. With a file called `portable.txt` beside ReJet.exe, the saves, graffiti, shader cache and game files stay in that folder too.

## Alpha 12: Your controls, your music

- **Controllers** ([issue 11](https://github.com/Rossybergg/ReJet/issues/11)): pads that aren't XInput, such as an 8BitDo in D-Input mode or a PlayStation pad, without Steam Input. SDL is the likely way. It would be ReJet's first third-party library, so what it brings is looked at before deciding.
- **Remapping** for controllers and the keyboard, extra buttons included, and button prompts that match the pad.
- **Custom soundtrack:** your own music from a folder, the way the Xbox played music from its hard disk.

## Alpha 13: Smooth everywhere

- **Less work per frame**, above all for longer draw distances on the Steam Deck.
- **The white effects on some Intel graphics** ([issue 10](https://github.com/Rossybergg/ReJet/issues/10)); sooner if its cause is found.
- **The Japanese disc.**
- **Smooth motion above 60 fps, a trial:** the camera alone first, dropped if it looks wrong or feels late ([HIGH_FRAME_RATE.md](HIGH_FRAME_RATE.md)).

## Beta, when

- the story has been finished on the PAL and NTSC-U discs, and once on a Steam Deck;
- no known crash, lost save or bug that blocks progress is open;
- two hours of play stay stable;
- every versus mode has been checked;
- other players have finished the game too.

## Backlog

Not promised, in no order:

- **Precise depth:** a reversed floating-point depth buffer, so layers a model puts almost on top of each other keep their order on every graphics chip (the Garage's Graffiti icon on the Deck). It changes every 3D draw, so it needs a release's worth of testing.
- **Shimmering windows** (Chuo Street, 99th Street): the cause and what has been tried are in [SHIMMER.md](SHIMMER.md).
- **The ReJet HUD in OBS's Game Capture** with anti-aliasing on. OBS reads render target 0, so bind the back buffer just before PresentEx and the game's surface again after it, then restore the viewport, which SetRenderTarget resets.
- **The ReJet HUD's last pieces:** the race finish time, race item 1 (shown as "!"), the yellow tile's other states, the unknown nodes 0x101BC0, 0x1017A0 and 0x105A90, and 3 or 4 players.
- **To check against the original:** the camera going through scenery, and incoming calls that sometimes cut off near the end.
- **Saves from a real Xbox or xemu:** those are signed with the console's key, which ReJet leaves empty and can't ship; see whether the game accepts one.
- **Mission times and personal bests**, an accessibility page, HD texture packs, supersampling (it needs the game's picture kept apart from the swap chain, and a better downscale).
- **Release gate:** comparing screenshots (the scripted run has to repeat exactly first), and known-answer tests for the shader translators on local, git-ignored data.

Not planned:

- **Online versus:** the game has no network play or System Link to build on, so it would mean running identically on two PCs. Remote play apps such as Parsec should already work (untested).
- **Changing the game's own code,** including its 60 Hz logic.
- **Post-process anti-aliasing, HDR and sharpening:** they blur or fight the flat cel-shaded look, which MSAA handles better.
- **Moving the original HUD to the screen's edges:** tried and dropped for ReJet's own HUD (ENHANCEMENTS.md).

## Released

| Version | Date | Alpha | What it delivered |
|---|---|---|---|
| 0.2.1 | 2026-10-28 | 1 | The first public alpha: playable from your own disc, any resolution, widescreen, first-run setup, the ReJet menu. |
| 0.3.0 | 2026-10-29 | 3 | The alpha 2 plan: a performance baseline and the release gate (`tools/release_check.py`), MSAA, frame pacing locked to the display, borderless full screen and Alt+Enter, the Garage-style ReJet menu (design notes in [MENU_DESIGN.md](MENU_DESIGN.md)). |
| 0.4.2 | 2026-10-30 | 4 | The ReJet HUD (health, cans, boost, speed, score, tricks, tags, race timer, soul pickups) and menu polish. |
| 0.5.0 | 2026-10-30 | 5 | A good long play: front-end screens shown stretched in widescreen, boost trails as an option, character select and camera fixes, the game shared between versions in `%LOCALAPPDATA%\rejet\Game`. |
| 0.5.1 | 2026-11-01 | 5 | Fix: first-time setup said "not enough space" on a fresh PC. |
| 0.6.0 | 2026-12-06 | 6 | The Steam Deck (issues 1 and 2): no cutscene freeze or music crackle under Proton, 60 fps with the Deck's own settings, clean quit, recommended settings on a first start for every machine. |
| 0.6.1 | 2026-12-07 | 6 | Issue 3: the Garage's Graffiti and System pages fill the screen, and their icons keep their picture (one Deck icon remains, see KNOWN_BUGS). |
| 0.6.2 | 2026-12-12 | 6 | Issue 4: an occasional freeze on Windows (music still playing). ReJet's CRI ADX lock, used on the Deck since 0.6.0, is now on for Windows too; `[Audio] AudioLock=0` goes back. Kept if testers confirm. |
| 0.7.0 | 2026-12-13 | 7 | The new ReJet HUD as the default (every area named, the goal on screen, out of the way of calls), the graffiti editor's small canvases and stamp preview fixed, a hidden debug menu for testers (jump to any area; saving off for that session). |
| 0.7.1 | 2026-12-13 | 7 | Hotfix: a long objective shows in full on ReJet's strip (it stopped at the game's line wrap), and the tags counter no longer switches to the police count in a fight. |
| 0.8.0 | 2026-12-14 | 8 | Achievements (66, a trophy wall, a banner with the DJ's call), local versus in widescreen with the ReJet HUD for 2 players, Graphics > Draw distance against pop-in (issue 6), the Deck's slowdown with black bars fixed (issue 5), Back alone opens the menu, ReJet's own font, Restart ReJet and more debug tools, a release gate that plays a real area. |
| 0.9.0 | 2026-12-15 | 9 | The player's ground shadow, an icon for each achievement, HUD size, rumble strength, hold Start to skip cutscenes, and a right-stick camera (off by default). |
| 0.10.0 | 2026-12-22 | 10 | Photo mode with its options, custom graffiti from your own pictures, the North American (NTSC-U) disc, 3D sound, six more achievements (72). |
| 0.10.1 | 2026-12-23 | 10 | Hotfix: a crash that stopped the story in Chapter 6 (issue 13), the music freezing the game (mostly on the Steam Deck), and sounds looping behind the ReJet menu and photo mode. |
| 0.10.2 | 2026-12-23 | 10 | Hotfix: textures going missing in a long session, and then a crash, because ReJet never freed the graphics memory the game had finished with. |
| 0.10.3 | 2026-12-29 | 10 | ReJet says so when it crashes and offers its log, the achievements file is saved whole or not at all, and the freeze report can no longer crash the game. |

# Roadmap

What's being worked on, what comes after, and what each release delivered. Plans change with what testing finds. How things were done is in [PROGRESS.md](PROGRESS.md), open problems in [KNOWN_BUGS.md](KNOWN_BUGS.md), and enhancements in [ENHANCEMENTS.md](ENHANCEMENTS.md).

## Alpha 13: Performance and polish

A small finishing release, planned as the last with new features before 1.0 (the user, 2026-12-30).

- **Hitches:** find and smooth out what's left, starting with the freeze on entering a new area (now a quarter of what it was; KNOWN_BUGS.md).
- **Less work per frame**, above all for longer draw distances on the Steam Deck. Done so far: settings that haven't changed are no longer sent to the graphics card again for every object (a busy Shibuya: 6.6 to 4.7 ms a frame on the development PC).
- **Smooth motion above 60 fps, one last trial:** drawing in-between frames, the camera alone first; dropped if it looks wrong or feels late ([HIGH_FRAME_RATE.md](HIGH_FRAME_RATE.md)).
- **Shimmering windows and walls, one last try** ([SHIMMER.md](SHIMMER.md)), with **an "Insane" draw distance** to see what drawing everything does, for pop-in too.
- **The white squares when grinding on some Intel graphics** ([issue 10](https://github.com/Rossybergg/ReJet/issues/10), [issue 19](https://github.com/Rossybergg/ReJet/issues/19)): fixed in the development build; a player who had them still has to confirm it.
- **Black water** ([issue 20](https://github.com/Rossybergg/ReJet/issues/20)): fixed, waiting for a player to confirm.
- **Nightly builds** for anyone who wants fixes early, while everyone else waits for the full alpha ([TESTING.md](TESTING.md)).
- **The echo in the sewers:** the game asks the Xbox for one and ReJet left it out; now it's there.
- **Separate volumes in the ReJet menu** (suggested by Ya3se7r, [issue 17](https://github.com/Rossybergg/ReJet/issues/17)): music, effects, dialogue, the skaters' voices and passers-by, so a player can turn the crowds down and the conversations up. An accessibility option as much as a preference. Music and the recorded dialogue are told apart by the file they play from; the skaters and passers-by have sound banks of their own, and the first step is to prove that a sound being played can be matched to its bank. If it can't, those two stay with the effects. At 100% everything sounds as it does now.
- **Change your graffiti without going back to the Garage** (suggested on Discord, [issue 18](https://github.com/Rossybergg/ReJet/issues/18)): pick the design for each size out in the levels, the game's own and the player's. Today the ReJet menu can make a new design from a picture anywhere, but choosing which one to spray is still the Garage's Graffiti > Pick. The first step is to find out whether the game loads a changed design in the middle of a level, or only when a level starts; that decides whether it can sit in the ReJet menu, at the save points as suggested, or both.
- **The arrow and sign for travelling to another area, in ReJet's style** (the user, 2027-01-02): they are still the original game's. ReJet's own HUD design, with the arrow cel-shaded like the 3D models in the new menus.
- **What players report** from 0.12.0, above all what hasn't been tried with the real thing yet: PlayStation and Nintendo controllers ([issue 11](https://github.com/Rossybergg/ReJet/issues/11)), three and four-player matches, and custom music on the Steam Deck.
- If there's time: the Classic Garage's Graffiti icon on the Steam Deck. ReJet's own Garage menu comes first.

An alpha 14 only if the fixes need one.

## Beta, when

- the story has been finished on the PAL and NTSC-U discs, and once on a Steam Deck;
- no known crash, lost save or bug that blocks progress is open;
- two hours of play stay stable;
- every versus mode has been checked;
- other players have finished the game too.

## Release candidates, then 1.0

After alpha 13, fixes only: finish the story on the NTSC-U disc, check every versus mode, and fix what players find. Once the list above is met, 1.0.0 goes out as release candidates for players to test, as many as it takes, and then as 1.0.0.

## Backlog

Not promised, in no order:

- **The Japanese disc**, if players ask for it.
- **Precise depth:** a reversed floating-point depth buffer, so layers a model puts almost on top of each other keep their order on every graphics chip (the Garage's Graffiti icon on the Deck). It changes every 3D draw, so it needs a release's worth of testing.
- **The ReJet HUD in OBS's Game Capture** with anti-aliasing on. OBS reads render target 0, so bind the back buffer just before PresentEx and the game's surface again after it, then restore the viewport, which SetRenderTarget resets.
- **The ReJet HUD's last pieces:** the race finish time, race item 1 (shown as "!"), the yellow tile's other states, the unknown nodes 0x101BC0 and 0x105A90.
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
| 0.11.0 | 2026-12-29 | 11 | The Butter Update: frames finished before they're due, so motion is even; the whole PAL story played through on a Steam Deck; portable setup (issue 12); combo totals, Jet Technique's HUD (issue 15) and the story's last achievement (issue 16) fixed; a rare hang at start-up fixed. The release gate now also plays the NTSC-U disc, saves and loads, and limits memory growth. |
| 0.12.0 | 2026-12-31 | 12 | The year-end update: over 25 of the game's screens redrawn in ReJet's style (Menus: Classic / ReJet), VS Mode redesigned with the ReJet HUD for up to four players, custom music with a now playing pop-up, PlayStation, Nintendo and D-Input controllers with matching button icons (issue 11), full remapping, Velocity 2.0, and a separate soundtrack, ReJet OST Vol.1. |

# Testing ReJet by hand

How to play-test and report problems so they can be found and fixed quickly. Everything below is written next to the loader, in `build\loader\`.

## Starting the game

- `play.bat` runs `build\loader\ReJet.exe` until you close the window. `play.bat <default.xbe> <seconds>` runs a given game for a while (0 = until closed).
- Or run `ReJet.exe` without arguments: it uses the saved game folder (`[Game] Folder` in `rejet.ini`), else `Game\` next to it, else shows the first-run setup. `REJET_SETUP_IMAGE=<iso>` starts the setup with that image (tests).
- Controller: an Xbox-style pad on port 1. Keyboard (when no pad is plugged in): WASD steer, Space or Z = A, X or Esc = B, C = X, V = Y, Q and E = triggers, Enter = Start, Backspace = Back, arrow keys = d-pad.
- Saves are kept in `%LOCALAPPDATA%\rejet\hdd\Partition1\UDATA\49470018\` and survive restarts and rebuilds. With a `portable.txt` beside ReJet.exe they are in `data\hdd\...` there; the `data:` line near the top of `loader.log` says which.

## The ReJet menu

Press **F1**, or **Back** on any controller, to pause the game and open the ReJet menu (Back + Start up to 0.7; the game never sees Back: `input/padkit.h`). Move with the d-pad, left stick or arrow keys; A / Enter selects, B / Esc goes back, Start, Back or F1 resumes. Settings are saved at once and kept for the next session. Resolution sets how sharp the game is drawn, aspect ratio its shape (widescreen shows more at the sides) and window size how big the window is; all change live. Only the language (marked *) waits for the next start.

**Report a bug** in the menu is the easiest way to report a problem: pick what went wrong, optionally type a note, and save. It makes a bug capture (below) of the game screen with your note in `note.txt`.

**Which disc:** every report says which disc was running (PAL or NTSC-U, with its title ID), because game addresses differ between discs: the log's `disc:` line and every `EXCEPTION` line, a capture's `info.txt` and `note.txt`, the frame-time CSV's header, and the ReJet menu's build line (bottom right), so screenshots show it too.

## The debug menu

With the ReJet menu open, press **LB, RB, LB, RB, Y** on a controller (or type `rejet` on the keyboard) to add **Debug** to the menu, for this session only. Its tools:

- **Area / Go to area:** the city's areas, found from the mission files (every mission of an area carries the area's data, so its `.dat` files share a size); named where confirmed, otherwise "Unnamed" with its first mission. Going there loads the area's first mission (the chapter's first visit). For an unnamed one, turn on Area info, jump, and the stage number shows: add the name in `hudkit.c` (and its first mission in `debugkit_known_stage`).
- **Mission / Jump there:** every mission file on the disc, by number; each belongs to an area, so jumping to a mission takes you there. The jump waits until you're in play, then leaves the area the way an exit does (fade, the next mission's area). Missions marked *(seen)* were loaded by the game this session and use the game's own number for them; the others use the usual one for a move within the story.
- **Area info:** the stage, area name, mission, flow state and tags, top centre.
- **Player, HUD, logs** (a page of its own):
  - **Full health**, **Full cans:** fill them once, with the game's own stat setter (stat 1 health against its maximum, stat 0; stat 5 cans against their cap, stat 4; FUN_00109060), on the game's thread.
  - **No damage:** keeps health at its maximum every frame while it's on.
  - **HUD test:** one ReJet HUD state, looping every 6 seconds, until set to Off: Boost ready, Health (drains and refills), Area name, Objective (typing in), Call (the strips slide out of the way), Items (2 to 8 on the tile), Combo, Soul, Area done, Race (timer, position, lap). The state also shows over the paused game behind the menu, so each can be seen while picking it. The texts are ReJet's own; the game isn't changed, and saving stays allowed. The ReJet and Refined HUDs only.
  - **HUD log**, **Area log**, **Text log:** `REJET_HUDLOG`, `REJET_STAGELOG` and `REJET_TEXTLOG`, switched while playing. The first time one is switched on its hooks go in (from the menu, with the game paused) and stay; off stops the lines.

Not every mission can be jumped to from anywhere: mission 0252 (a later one in 99th Street) crashed loading after a jump from the Garage (a stale object read at 0x11B6E4, 2026-12-13), probably a story event that needs an earlier step. Go to an area (its first mission) is the safe way.

Once a tool that changes the game is used (the jump, or a player tool), **saving is blocked until ReJet closes**: writing or deleting a save or a graffiti design is refused (reading still works), and a DEBUG tag says so. Nothing about it is stored, so the next start saves as usual and the menu is locked again. How it works: docs/SUBSYSTEMS.md ("Areas, stages and missions").

**Restart ReJet** (on the Quit page, not only in debug): ReJet closes and starts again with the same command line, back at the title. The new one waits for the old one to be gone (up to 15 s) before it opens its log and window. Saving works again after a restart.

## Keys for testing

The window title lists them. Each shows a short confirmation in the top left corner.

| Key | What it does | Where it goes |
|---|---|---|
| **F12** | Screenshot of what's on screen: the game, ReJet's HUD and messages, or the ReJet menu | `Screenshots\jsrf_<date>_<time>.bmp` |
| **F11** | **Bug capture** of the next frame: screenshot, every draw call with its state (the vertex-program constants that changed since the last draw, the model-space z range drawn, and the raw vertices of small draws), the pairs of draws meeting at the same depth (docs/SHIMMER.md), screen clears, materials and lights, each off-screen render texture as an image, and a summary with the Xbox render-state array | `captures\capture_NNN_<date>_<time>\` (`screen.bmp` the game's picture, `screen_hud.bmp` as seen with ReJet's HUD and messages, `draws.txt`, `rendertarget*.bmp`, `info.txt`) |
| **F9** | **Screenshot burst**: every 4th frame for 4 seconds (60 images), to study an animation, ReJet's overlay included (works in menus too) | `Screenshots\burst_<date>_<time>\frame_NNN.bmp` |
| **F8** | Photo mode on or off (the game stands still, a free camera; A or Space saves a PNG) | `Pictures\ReJet\rejet_<date>_<time>.png` |
| **F10** | Marker: writes `MARK 1`, `MARK 2`, ... with the frame number into the log | `loader.log` |

## Reporting a problem

1. When something looks wrong, press **F11** while it is on screen (for a short effect such as the boost, press it during the effect; press it a few times if unsure). Press **F10** just before trying something risky, so the log shows where it started.
2. Say in a sentence what you saw and what you did, for example "boost: screen grey and red, capture 3", or "crashed after mark 2 when I opened the map".
3. Leave the files where they are: the next session reads them from `build\loader\`.

Parked problems are listed in [KNOWN_BUGS.md](KNOWN_BUGS.md).

## Logs

- `loader.log` is the current session. When a new session starts, the previous one is moved to `logs\loader_<date>_<time>.log`, so nothing is lost between sessions.
- `memory:` lines, one a minute and one 10 s into each area: ReJet's memory in use, the address space left (a 32-bit program has 4 GB), the graphics resources the game made and ReJet freed, and the textures cached. In use should settle, not climb with every area (`python tools/memory_tour.py` tests it).
- If the game stops, the reason is at the end of the log (`stop:` and an `EXCEPTION` or `KERNEL` line with a backtrace). The `rejet.dll:` offsets are ReJet's own calls; the version's symbols name them (`build\loader\rejet.pdb`; `tools/make_release.py` keeps each release's in `dist\symbols\`, on this machine only). A player also gets a message, from a second ReJet started as the first one ends; timed runs don't.

## Before a release: the manual checklist

`python tools/release_check.py` covers crashes, regressions in the tested code, newly reached unimplemented functions and performance (tests/README.md). These need a person, about 15 minutes:

1. **First run:** copy ReJet.exe and rejet.dll into an empty folder, run it, and set up from a disc image. The progress bar finishes and the game starts.
2. **Controller and keyboard:** open the ReJet menu with Back and with F1 (and close it with Back); move through every page with each.
3. **Display:** change the internal resolution, the aspect and full screen from the menu while playing. The picture is right after each change, with no stretching and the HUD in place.
4. **Play for 10 minutes** with `REJET_PERFLOG=1`: the Garage, a street stage, a cutscene, the map, spraying graffiti. Nothing looks wrong (the known bugs aside), and `python tools/perf_report.py` shows no new stutters.
5. **Achievements:** load a save with some progress; what it already has unlocks with one banner and the DJ's "goal", the Achievements page (LB / RB through the groups) shows each one's description and progress, and spraying a tag moves its area's count (`achievements:` lines in loader.log say what was read). docs/ACHIEVEMENTS.md.
6. **Sound:** music, effects and voices play; the menu's three volumes work (at 0, Music volume silences songs and Sound effects volume the rest, and calls are still heard). With a few songs in the music folder and Audio > Music on Custom, they play instead of the game's, Next song skips, and the now playing pop-up shows in play only, never over a cutscene.
7. **The build string** in the menu (bottom right) matches the release.
8. **README badges, before merging into `main`:** the release check has rewritten `docs/badges/tests.json` and `release-check.json`. Check they show the new test count and version, and commit them with the release. When a new alpha branch starts, repoint the "last commit" badge at it on `main` as well, since GitHub shows `main`'s README, then merge `main` into the new branch (tests/README.md, "The README badges").
9. **The Decomp Buddy listing** (`.decompbuddy.json`): the release check fails if it misses a supported disc or the achievement count; also make sure its description mentions the release's headline features. Decomp Buddy reads it from `main`, so it goes live with the merge. It also fails if the file breaks one of their rules, since they then ignore all of it. Facts such as "playable start to finish" come from sentences in the README. After publishing, tell them there is a new version (they otherwise check once a day; it sends only the project's link): `curl -fsS -X POST https://tanookistudios.com/api/decomp-ping -d "repo=https://github.com/Rossybergg/ReJet"`.

## Nightly builds

For players who want fixes before the next alpha, without telling everyone about each one. `.github/workflows/nightly.yml` looks each night (03:17 UTC) and, if anything players get has changed since the last nightly, builds the development branch, runs the quick check and replaces `ReJet-nightly.zip` on the one page tagged `nightly`. That page stays a pre-release, so "Latest" is always the last real release. Roboy posts each new one in the nightly channel on Discord, with what is new in it, and nowhere else.

- **Which branch:** the repository variable `NIGHTLY_BRANCH`, set when a new alpha branch starts: `gh variable set NIGHTLY_BRANCH --body feat/alpha14`. Delete it to stop nightlies (`gh variable delete NIGHTLY_BRANCH`). The branch's `VERSION` must end in `-dev`.
- **The workflow file counts on `main`:** GitHub only runs schedules from there. Keep the development branch's copy the same, as GitHub may refuse to tag a commit whose workflows differ.
- **One right now:** `gh workflow run nightly.yml`.
- **The page's text** is `docs/release/NIGHTLY.md`; the list of changes is made from the `feat`, `fix` and `perf` commits since the last release (not `fix(build)`), so write their summaries for players to read.
- **Not played:** a nightly has no release check behind it (that needs the game), so don't push to the development branch what hasn't been tried in the game.
- **Logs from a nightly** name the exact commit. Its symbols are kept for 90 days with that night's run (Actions > Nightly > `symbols-<commit>`).
- **Saves:** the first run of a `-dev` version copies the saves to `save-backups\before-<version>` in the data folder, once per version (`datadir_backup`).

## Switches for scripted runs (developers)

Set as environment variables before starting `ReJet.exe`:

| Switch | Effect |
|---|---|
| `REJET_INPUT='<s>[@<port>]:<button>[/<held s>],...'` | Timed button presses (0.2 s each, the D-pad 0.1 s as the menus take a longer one as two, or as long as given: `36.8:ls_up/0.94`), e.g. `36:start,45:a,72:ls_up`. Sticks pushed fully: `ls_up`/`ls_down`/`ls_left`/`ls_right` and `rs_up`/`rs_down`/`rs_left`/`rs_right`; presses 0.2 s apart join into one hold. `unplug` takes that port's controller away for as long as it's held (`66@2:unplug/5`) |
| `REJET_INPUTLOG=1` | Logs what is pressed on port 1 as `input: pressed <s>:<button> held <s>, frame <n>`, in `REJET_INPUT`'s names and clock: play a route by hand once, then script it |
| `REJET_SHOTS=<n>` | `shot_NNNNN.bmp` every n frames (`tools/contact_sheet.py` makes a labelled sheet). With `REJET_SHOTSOVERLAY=2`, each frame twice, before ReJet draws (`shot_`) and after (`hud_`), to compare HUD designs on the same picture. With `REJET_SHOTSOVERLAY=1`, `menu_NNNNN.bmp` too, every n frames of the ReJet menu, while it holds the game |
| `REJET_CAPTURE_AT=<frame>` | Bug capture of that frame (as F11) |
| `REJET_DRAWLOG=<frame>` | That frame's draws in `loader.log` |
| `REJET_TRACE=1` | Every kernel call in the log |
| `REJET_TEXTLOG=1` | Each string the game prints through its 2D text functions (0x3DD60, 0x3DDA0), once per calling code, with position, scale and colour (`text:` lines; ui/gametext.c) |
| `REJET_STAGELOG=1` | Each stage and mission load the world manager is asked for (vtable 0x1F1D08 slots 0, 3, 4), with the stage, the frame and the calling code (`stage:` lines; stagetrace.c): research for the debug menu's area jump |
| `REJET_JUMP=<mission>` | The debug menu's area jump, asked for at start: it happens once the game is in play (for example `110` for Dogenzaka Hill, a stage-12 mission; the menu's Area list shows the others; use an area's first mission, such as `230` for Chuo Street, which opens with its fly-over). Saving is blocked from the jump on (not before: the game writes its title files on the hard disk as it starts). Used by the release gate |
| `REJET_CRASHTEST=1` or `2` | Crashes on purpose 10 s in, in ReJet's code (1) or as the game's would (2), to check the message and the log |
| `REJET_TOUR=<mission>,<mission>,...`, `REJET_TOUREVERY=<s>` | The area jump over and over, round the list, s seconds (30) in each area, for long unattended runs. `python tools/memory_tour.py` uses it to see whether memory keeps growing |
| `REJET_PHOTO=<frame>` | Photo mode at that frame, a photo 60 frames later, a turn and climb, another photo, then out 60 frames after (`photo: on / saved / off` in the log). For scripted checks. |
| `REJET_PHOTOLOOK=fov,roll,lens,filter,vignette` | With `REJET_PHOTO`: the options in steps (field of view in 5% steps, roll in 5°, lens 0 to 2, filter 0 to 6, vignette 0 or 1), to check the picture pass. |
| `REJET_PHOTODIR=<folder>` | Photos go to this folder instead of Pictures\ReJet, so scripted checks keep theirs apart. |
| `REJET_PLAYERTOOLS=health,cans,nodamage` | The debug menu's player tools, asked for at start (any of the three, comma separated): done the first time the player's health is drawn, and logged (`debug: player tools: ...`). Saving is blocked. For scripted checks. |
| `REJET_ACHTEST=1` | The achievement banner and sound every 15 s in play, to check them without earning anything (ui/achievements.c) |
| `REJET_HUDTEST=<n>` | A HUD test state from the start (1 Boost ready, 2 Health, 3 Area name, 4 Objective, 5 Call, 6 Items, 7 Combo, 8 Soul, 9 Area done, 10 Race). `REJET_SHOTS` screenshots are taken before ReJet's HUD is drawn, so look at the window or use F12. |
| `REJET_HANGDUMP=<s>` | Thread dump after s seconds (also written on timeout). A freeze (no frame for 5 s with the ReJet menu shut) writes one by itself, with CRI ADX's lock holder. So does music that has had nothing new written to it for 2 s (`music: playing for ... ms`) |
| `REJET_PERF=<ms>` | Frames slower than ms, with a time breakdown |
| `REJET_PERFLOG=1` | Every frame to `logs\perf_<time>.csv` (work and wait times, ReJet's hot paths, draws, F10 markers); `python tools/perf_report.py [csv]` summarises it (time on screen per frame, stutters and their causes) |
| `REJET_DUMPHLSL=1` | The HLSL ReJet generates for each vertex program and combiner to `hlsl\vs_NNN.hlsl` / `hlsl\ps_NNN.hlsl` (NNN as in captures' `vs` / `ps` numbers) |
| `REJET_HUDTEX=1` | Saves each texture the game's HUD uses as a PNG, once, into `hud_textures\` (git-ignored; your disc's art, for reference only, never committed) |
| `REJET_TEXFULL=1` | Texture change checks read every word instead of a sample (to rule out missed CPU writes); texture changes after the first upload are always logged (`tex: changed`) |
| `REJET_PERFLOG=1` (also) | `logs\gpu_<time>.csv`: when each frame was due, handed over and finished by the graphics card, with the display's refresh, to see how evenly frames can be shown |
| `REJET_PACING=60` | Frame pacing on a fixed 60 Hz clock instead of the display's refresh (for comparisons) |
| `REJET_SMOOTHSHOT=<n>` | High frame rate mode: twelve pictures drawn between frames, from the nth on (`smooth_NNh.bmp`), each with the frame after it (`smooth_NNn.bmp`). F9 saves them too, as `frame_NNNh.bmp` |
| `REJET_SKIPWARNING=1` | Skip the graffiti warning at start-up without pressing anything |
| `REJET_MEMDUMP=1` | Each F10 marker writes the game's memory to `memdump\mark<N>.bin` (hundreds of MB, game data: stays local); `python tools/memdiff.py <marks> --steps +,-1` finds a value from how it changed between marks |
| `REJET_PROFILE=1` | Samples the game thread while it works on a frame and logs where the time goes every 30 s (ReJet functions by name from `rejet.pdb`, other modules by name, game code by address) |
| `REJET_AUDIODUMP=1` | The final audio mix to `mix.wav` |
| `REJET_DUMPVS=1` | Vertex programs and declarations to `vsh\` |
| `REJET_INI=<file>` | Another settings file instead of `rejet.ini` |
| `REJET_NOREVERB=1` | The echo of places like the sewers off, as before 0.13 (for comparing) |
| `REJET_NOPREPARE=1` | Textures uploaded only when first drawn, as before 0.13 (for comparing the freeze on entering an area) |
| `REJET_TEXCHECK=1` | Every texture in use read whole every frame to see whether it changed, as before 0.13 (for comparing, or if a picture is ever slow to change) |
| `REJET_ALLSTATES=1` | Every setting sent to Direct3D for every draw, as before 0.13 (for comparing the work per frame, or if something is drawn wrongly) |
| `REJET_NO3D=1` | 3D sound off: every sound at full volume, centred, as before 0.10 (for comparing) |
| `REJET_HIDEPATH=vs` or `ff` | Hide every draw by vertex programs (`vs`) or every fixed-function draw (`ff`), to see which path a layer is drawn by |
| `REJET_REVERSEDEPTH=0` | The depth test from near to far, as before 0.13 (for comparing the shimmering windows, or if something is drawn in the wrong order) |
| `REJET_XDKDEPTH=0` | Vertex programs' depth the old way (divided in the shader, then multiplied back); for comparing the issue 3 icon fix |
| `REJET_ADXSTRESS=1`, `REJET_ADXSTRESSFILE=<D:\...adx>` | Stops and starts the last sound (or this one) again and again at the worst moments for CRI ADX's threads. `2`: the same without the lock around the game's calls, which must log `adx: BUFFER INCONSISTENT`. `3`: the lock sticks for good after 20 s, to check that the game goes on. The release check runs `1` |
| `REJET_ADXLOCK=0` | CRI ADX's original lock instead of ReJet's real one (the default everywhere since 0.6.2, issue 4). Wins over `[Audio] AudioLock` in `rejet.ini`, the players' way back; the log says which is in use (`hle: CRI ADX ...`) |
| `REJET_HOSTLAYOUT=1` | Keep host threads off the Xbox core by hard affinity, as under Proton |
| `REJET_AUTOPRESS=1` or `=2`, `REJET_AUTOPRESS_UNTIL=<s>` | Keep pressing buttons to get through menus unattended (1: Start then A; 2: A only), stopping after s seconds |
| `REJET_NOXINPUT=1` | Ignore controllers of every kind (keyboard only) |
| `REJET_VIRTUALPAD=ps4`, `ps5`, `switch` or `xbox`, `REJET_PADINPUT=<presses>` | A pretend controller of that make, made by SDL, pressing what `REJET_PADINPUT` says (`REJET_INPUT`'s format, also `ls` and `rs` for the stick clicks, `misc`, `paddle1` to `paddle4` and `touchpad`). Unlike `REJET_INPUT` it goes the whole way a real one does, so it opens and works ReJet's menu too |
| `REJET_RUNSECONDS=<s>` | Quit after s seconds (the release gate's setup run) |
| `REJET_GAMEDIR=<folder>` | Extract the game there instead of `%LOCALAPPDATA%\rejet\Game` (the release gate's fresh install) |
| `REJET_FULLBRIGHT=1` | Vertex colours forced to white (rules vertex lighting in or out) |
| `REJET_PSOUT=<hlsl>` | Combiner output replaced by an expression, e.g. `v0`, `t0`, `r1` |
| `REJET_DUMPTEX=<width>`, `REJET_DUMPHOST=<width>` | Level 0 of textures at least that wide to `texdump\`, as the Xbox stored it or as converted for the PC |
| `REJET_DUMPMOVIE=1` | Movie frames (640x480 and up) to `movie\` in order |
| `REJET_WATCH=<hex address>` | A hardware write watchpoint on 4 bytes of game memory; each write is logged with the writer |
| `SteamDeck=1` | With Wine, makes ReJet treat the machine as a Steam Deck (Steam sets it on a Deck) |

# Roadmap

What's being worked on now, what comes after, and what each alpha delivered. The day-by-day detail is in [PROGRESS.md](PROGRESS.md), open problems in [KNOWN_BUGS.md](KNOWN_BUGS.md), and enhancement ideas in [ENHANCEMENTS.md](ENHANCEMENTS.md).

## Alpha 7 (released as 0.7.0, 2026-12-13)

Single player first: finish the ReJet HUD and the bugs found in play, before any split-screen work. Any HUD piece ReJet doesn't redraw yet shows the game's own, so the game stays fully playable meanwhile.

**Housekeeping first (user, 2026-12-07)**
1. **Refactor**, with no change in behaviour (the unit tests and the release gate pass before and after):
   - done (2026-12-13): one shared helper for reading `REJET_*` switches (`env.c`; it replaced 41 copies across 16 files);
   - done (2026-12-13): the screenshots, log markers and bug captures moved out of `d3d/d3d.c` (3,585 lines, now 3,366) into `d3d/capture.c`. Only what reads the renderer's own state stays in d3d.c: each captured draw's details and the render-target pictures.

**Found while fixing issue 3 (user, 2026-12-07)**

2. Done (2026-12-13): **Graffiti area walk-through:** a full bug pass over the Garage's graffiti area, the "create your own graffiti" editor above all: every size from SS to XL, every tool, saving, and using the result in play. Two bugs found and fixed (docs/PROGRESS.md).
   - Done (2026-12-13): the editor's canvas was invisible for sizes SS, S and M: Boost trails off took their 128x128 render target for the boost's (docs/PROGRESS.md).

**Single-player ReJet HUD** (docs/HUD.md)

Done (2026-12-13): the new ReJet HUD (the "Velocity" design from the HUD vision board) is the default; the earlier one is now *Refined*. It draws trick names itself, boost arrows per character, a damage trail, a speed meter that lights while boosting, grouped scores, and the area's name. Items 5 to 9 apply to it.

- Done (2026-12-13): **Area names:** every area the debug menu's Area list finds is named (stage: name in `hudkit.c`), confirmed with the area jump: Garage 00, Shibuya Terminal 10, Chuo Street 11, Dogenzaka Hill 12, Hikage Street 13, Rokkaku-dai Heights 20, Tokyo Underground Sewage Facility 21, Kibogaoka Hill 22, Bottom of the Sewage Facility 23, Fortified Residential Zone 24, 99th Street 30, Sky Dinosaurian Square 31, Future Site of Rokkaku Expo Stadium 32, Highway Zero 33, Skyscraper District and Pharaoh Park 34, Showa Park 50, Raden Park 51, Tsuzura Park 52; 08 is a cutscene's set (no name).
- Done (2026-12-13), to check in play: **A tag icon of its own** (user): ReJet's own tag marker (a ring over a stepped arrow) on the cyan tile, picked from options; no word after the count.
- Done (2026-12-13), one check left: **Area objectives as text** (user): the game's objective banner is text from the mission files, in every PAL language; the ReJet HUD shows it on a line under the area name instead (docs/HUD.md). To check with more play: an objective completed with no new one given at once should disappear, not stay on screen.
- Done (2026-12-13), to check in play: **The tags counter when an area is done** (user): the tile stays cyan and the whole counter turns cyan, no badge.
- Done (2026-12-13), area jump and save block play-checked: **A debug menu** (user, 2026-12-13; docs/TESTING.md): unlocked by a button sequence in the ReJet menu, with tools for testing without playing through: first, a jump to any area (find the game's own area loader and call it on demand), which also speeds up confirming area names and tags; other tools to be proposed.



## Alpha 11 (in progress, 0.11.0-dev)

1. **Custom soundtrack:** a Windows music folder played as the Xbox's hard-disk soundtrack, as the original allowed (moved from alpha 10; find how the game uses the soundtrack API first).
2. **Portable setup** (issue 12): settings and saves beside ReJet.exe, as an option.
3. **SDL controllers** (issue 11): DirectInput pads (such as an 8BitDo in D-Input mode) without Steam Input or DS4Windows, through SDL3; look at mapping extra buttons (screenshot) too. It would be ReJet's first third-party library in the code: investigate what the dependency brings before committing to it (the user, 2026-12-22), and ask before downloading it. ReJet reads controllers through XInput only today (`input/xpp.c`).

## Alpha 10 (released as 0.10.0, 2026-12-22)

From the user's picks (below), in this order:

1. **Done, play-checked (user): photo mode:** the game stands still, a free camera, no HUD or skate trails, a PNG saved (F8 or Game > Photo mode; works while grinding and in the air). Then its options, also play-checked: field of view, roll, Normal / Wide / Fisheye lenses, seven filters and a vignette.
2. **Moved to alpha 11 (the user, 2026-12-22): custom soundtrack.** Alpha 10 ships with what's done.
3. **Done, play-checked (user): the North American (NTSC-U) disc** (item 8 below): setup accepts it.

Also in alpha 10:
- **Done, play-checked (user, every size): custom graffiti from a picture** (alpha 11 item 7, brought forward by the user, 2026-12-22): first, designs drawn in the game's editor showed as boxes on walls (fixed); then pictures from ReJet's graffiti folder become new designs, from the ReJet menu, with a tab per size, a live preview and Delete (PROGRESS). No design needs drawing in the game first, and the player's own are never changed.

Also in alpha 10 (2026-12-16, the user: no hotfix for these):
- **Done, checked on the Deck (user): the graffiti warning skips in Game Mode** (issue 9): shown frames waited for the screen there, so the skip ran at normal speed; skipped frames are no longer shown.
- **Done, play-checked (user, PC): 3D sound:** sounds fade with distance and pan left and right, as on the Xbox (the hum after Chuo Street's tank cutscene was heard everywhere).
- **Parked: shimmering windows** (Chuo Street, 99th Street): caused by the game's own models (windows on the wall's plane); a depth-bias fix didn't help yet. Research and next steps: docs/SHIMMER.md; the try is on `wip/steady-wall-details`.
- **To check:** incoming calls sometimes cut off near the end (user, PC, with 3D sound on and off); maybe the original.

## Alpha 9 (released as 0.9.0, 2026-12-15)

Done, play-checked (user, PC): **the player's ground shadow** (missing since the first builds), and **an icon for each achievement** (the user's request; art picked by the user). Then the user moved the quick wins and the camera in (2026-12-15), in this order:

1. **Done, play-checked (user, PC): HUD size:** a scale for the ReJet HUD (about 0.5x to 1.5x), live, on the Game page.
2. **Done, checked from a play session's log (user, PC): Rumble:** on/off and strength (XInput vibration is passed through already).
3. **Done, play-checked (user, PC): Hold Start to skip cutscenes** (story scenes and areas' fly-overs; no setting, at the user's request): find the game's own skip (if any) and the cutscene state, then a hold (not a tap, so nobody skips by accident).
4. **Done, play-checked (user, PC): Right-stick camera** (off by default, the user's choice): orbit with the right stick, invert and sensitivity, and the camera kept out of walls (the camera clipping item below goes with it). ReWhacked's orbit camera is the model.

**OBS's Game Capture** (alpha 8 item 4) is left out: recording the whole window works (the user), so it stays a known issue with that workaround.

## Alpha 8 (released as 0.8.0, 2026-12-14)

Agreed with the user 2026-12-14, in this order. Done: items 1, 2, 3, 5 and 6, plus achievements (the user's addition; docs/ACHIEVEMENTS.md), the Display / Graphics split and ReJet's own font. Item 4 (OBS) moved to alpha 9 (low priority, the user).

1. **Done 2026-12-14 (PC and Deck): A picture that doesn't fill the screen** (issue 5, reproduced on our Deck 2026-12-14): at 16:9 or 4:3 on the Deck's 16:10 screen, busy areas ran in slow motion (600 frames in 770 refreshes with 2x anti-aliasing) and the bars kept leftovers of earlier screens. Every 16:10 setting held 60. Present hands the swap chain a back buffer smaller than the window with a destination rectangle, and the bars are painted with GDI, which DXVK's Vulkan swap chain never shows. Fix: when the picture doesn't fill the window, present a window-sized frame (an additional swap chain cleared to black, the game's back buffer copied into its middle); when it fills the window, keep today's path. Check: the release gate's frame times, F9 to F12 and captures, anti-aliasing off and 2x/4x/8x, and on the Deck 16:9 and 4:3 at 720p down Dogenzaka Hill (steady 60, clean black bars).
2. **Done 2026-12-14 (2 players): Versus mode:** its menus were badly broken (user, 2026-12-13). Walk through every versus screen, list what's wrong next to the original, then fix each, with tests. Begins 2026-12-14. Versus is split screen: use the Classic HUD there automatically; the split-screen ReJet HUD stays for later (After alpha 7).
   - Done 2026-12-14: the setup screen in widescreen; the ReJet HUD in races (area banner hidden, position and lap top left, the item tile; PROGRESS). The versus "can x20" is the game's boost-ready icon (item 0), shown by ReJet's arrows; item 1 is still unseen and shows "!" for now.
   - Small extra for the debug tools item: the ReJet menu has no way back to the title screen (user, 2026-12-14: a wrong menu pick means quitting and relaunching).
   - Done 2026-12-14: each player's HUD lined up in widescreen split screen, the ReJet HUD for each player in their own half (up to 2-player versus), the 4:3 flicker in Flag (PROGRESS).
3. **Done 2026-12-14: Release gate in a real area** (no save needed: a new game, then `REJET_JUMP=110` to Dogenzaka Hill; PROGRESS): the gate's scripted route only reaches the title's attract demo. Copy one of the user's saves into the gate's own save folder (git-ignored, never the user's real folder), script loading it from the title (the user will show the button sequence), then use the debug menu's area jump to go to a fixed area such as Dogenzaka Hill and measure there. Using the debug menu locks saving, so the gate can't change that save. Then re-baseline. This gives the pop-in work (item 5) and the letterbox fix (item 1) real numbers in busy areas.
4. **Moved to alpha 9: The ReJet HUD in OBS's Game Capture:** with anti-aliasing on, the HUD is missing from Game Capture recordings, though it shows on screen, in F12 screenshots and in Window Capture. The HUD is drawn on the window's back buffer, then the anti-aliased surface is bound again, so at present time render target 0 is the copy without the HUD. OBS's Direct3D 9 hook reads render target 0. Fix: bind the back buffer just before PresentEx and the game's surface again just after. That is two state changes a frame, with no measurable cost. Watch for: SetRenderTarget resets the viewport, so restore it after switching back. Check with the release gate's frame times, Game Capture with anti-aliasing off and at 2x/4x/8x, F9–F12 captures, boost trails and the Steam Deck. Until then: Window Capture, or anti-aliasing off.
5. **Less building pop-in** (issue 6, the original game's own behaviour): each zone has a hand-made list of scenery groups to draw (docs/KNOWN_BUGS.md, "The original game's own behaviour"). Try adding the lists of nearby zones (or the zones ahead) after the game picks its own, as a setting, off on the Deck if it costs too much. Watch for groups that are effects rather than buildings (stencil shapes, see-through layers) drawn outside their zone. Measure the cost on the Deck before deciding the default. An experiment: if it doesn't work out, it's dropped without holding up the release. **Done (2026-12-14):** Graphics > Draw distance adds the 3 (Nearby) or 6 (Far) nearest zones; both cured the reported pop-in (user). Items such as spray cans reach 750 or 1000 units instead of 500 (user: much better). On the Deck (user, 2026-12-14) Far tanks the frame rate (20 to 30 fps) and Nearby still drops frames on a quick 180 (45 to 60 fps), so it stays Original there, by default and in the recommended settings.
6. **More debug tools** (the approved plan, 2026-12-13): player tools (full cans and health, no damage), a HUD test page, live log switches. **Done 2026-12-14** (PROGRESS), with Restart ReJet on the Quit page for the way back to the title.

Left for later: OBS's Game Capture (item 4; not planned, Window Capture works), and everything still under "To choose" below (precise depth needs an alpha of its own, since it changes every 3D draw).

## Planned: the user's picks (2026-12-15)

Chosen by the user after a look at what other JSRF ports and recent recomps offer (their public feature lists only: no code, and anything they report is confirmed in our own play first). The quick wins and the camera went into alpha 9, photo mode and the soundtrack into alpha 10 (above); the rest, grouped by size:

**Alpha 10, things to make and keep:**
5. **Photo mode:** pause the game, move the camera freely, hide the HUD, save a PNG.
6. **Custom soundtrack:** a Windows music folder played as the Xbox's hard-disk soundtrack, as the original allowed (find how the game uses the soundtrack API first).

**Alpha 11 and later, larger:**
7. **Import your own graffiti:** done in alpha 10 (above), as new designs.
8. **The NTSC-U (US) and Japanese discs:** each disc's own addresses, found by our own analysis of discs the user owns, keyed by the XBE's hash. **Started in alpha 10 (2026-12-17):** the US disc boots and plays behind `REJET_OTHERDISCS=1` (docs/SUBSYSTEMS.md, "Other discs"); play-checked by the user on 2026-12-22 (play and performance, the HUD, achievements with their banner, custom graffiti, photo mode); the setup screen accepts it from alpha 10 (no switch needed). The Japanese disc is still to do.

**To check (small): saves from a real Xbox or xemu.** ReJet keeps saves where the Xbox does, but Xbox saves carry a signature made with the console's signature key, which ReJet leaves zeroed (and can't ship). Copy a real save in and see whether the game accepts it; if it doesn't, look for a way that needs no key.

## To choose: alpha 10 or later (open from alpha 7, 2026-12-13)

Alpha 7 shipped without these; alpha 8 took the gate and debug-tool items (2026-12-14); alpha 9 took none of them.

- **Camera clipping:** find where the camera clips through scenery, and fix it or explain it (compare with the original first).
- **Precise depth:** a reversed float depth buffer (or equivalent), so layers a model puts less than 2 depth steps apart keep their order on every graphics chip. Test case: the middle icon on the Garage's Graffiti page on a Steam Deck (0.6.1 fixed it on PC). It changes every 3D draw's depth test, so check stages, cutscenes and shadows too.
- **Unknown HUD nodes** 0x101BC0 (seen with can pickups), 0x1017A0 and 0x105A90 (drawn in 3D): identify each, then redraw it or keep the game's.
- **The yellow tile's other states:** find what the alert, bombs, skull, bolt, ball and runner pictograms stand for in the game, and show them (the artwork is in).
- **Races:** the finish-screen time (laps and positions are done, alpha 8), and the race item still unseen (item 1, shown as "!").
- **Map screen and story scenes:** check that the right pieces hide and show.
- **Soul text:** the game's soul text that sometimes shows beside ReJet's "GET No. N" (a known bug): catch it with `REJET_HUDLOG=1`.
- **The game's own link from stage to area name** (optional): it would name every area in the player's language without play-testing each (what's known and where it stopped: docs/HUD.md).

## After alpha 7

- **Online versus (idea, user 2026-12-13; on hold since 2026-12-14):** the user dropped it for now: the game has no network play or System Link to build on, and netplay would mean making the game run identically on two PCs. Remote play apps (Parsec and similar) already work without ReJet code: a guest's virtual controller arrives as the next XInput slot, which ReJet maps to the next player (untested; with no controller on slot 1, the guest would take player 1 from the keyboard). The original idea: play versus mode with friends over the internet. Unlike Whacked!, JSRF has no System Link to carry (no XNET in the XBE), so ReWhacked's approach (a virtual LAN under the game's own network code) doesn't fit as is. The likely route is netplay of local split-screen versus: each PC sends its pad inputs and every copy runs the same game in lockstep (or with rollback). That needs the game to run identically on every PC given the same inputs (check random seeds, timing and frame-locked logic), plus a way to hide the other players' split-screen views. Reusable from ReWhacked (`loader/core/net/tunnel.c`): the single-UDP-socket transport, UPnP port opening, host/join by IP, and the menu's Multiplayer page. First step: a determinism test (two local copies fed the same recorded inputs, compare state each frame). Comes after versus mode works locally.
- **More release-gate checks:**
  - screenshot comparison (first make the scripted run repeatable);
  - known-answer tests of the shader translators on programs recorded from the game. These are game data, so they stay in a git-ignored `tests/data/`.
- **Supersampling** (deferred 2026-10-29). Rendering above the display already works, but Present shrinks it with the driver's bilinear filter. Doing it properly means separating the game's render surface from the swap chain (the boost trails need the back buffer kept), plus a box-filter downscale pass.
- The ideas in [ENHANCEMENTS.md](ENHANCEMENTS.md): right-stick camera, button remapping, custom soundtracks, and more.

## Released

| Version | Date | Alpha | What it delivered |
|---|---|---|---|
| 0.2.1 | 2026-10-28 | 1 | The first public alpha: playable from your own disc, any resolution, widescreen, first-run setup, the ReJet menu. |
| 0.3.0 | 2026-10-29 | 3 | The alpha 2 plan: a performance baseline and the release gate (`tools/release_check.py`), MSAA, frame pacing locked to the display, borderless full screen and Alt+Enter, the Garage-style ReJet menu (design notes in [MENU_DESIGN.md](MENU_DESIGN.md)). |
| 0.4.2 | 2026-10-30 | 4 | The ReJet HUD (health, cans, boost, speed, score, tricks, tags, race timer, soul pickups) and menu polish. |
| 0.5.0 | 2026-10-30 | 5 | A good long play: front-end screens shown stretched in widescreen, boost trails as an option, character select and camera fixes, the game shared between versions in `%LOCALAPPDATA%\rejet\Game`. |
| 0.5.1 | 2026-11-01 | 5 | Fix: first-time setup said "not enough space" on a fresh PC. |
| 0.6.0 | 2026-12-06 | 6 | The Steam Deck (issues 1 and 2): no cutscene freeze or music crackle under Proton, 60 fps with the Deck's own settings, clean quit, recommended settings on a first start for every machine. |
| 0.6.1 | 2026-12-07 | 6 | Issue 3: the Garage's Graffiti and System pages fill the screen, and their icons keep their picture (one Deck icon remains, alpha 7 item 4). |
| 0.6.2 | 2026-12-12 | 6 | Issue 4: an occasional freeze on Windows (music still playing). ReJet's CRI ADX lock, used on the Deck since 0.6.0, is now on for Windows too; `[Audio] AudioLock=0` goes back. Kept if testers confirm. |
| 0.7.0 | 2026-12-13 | 7 | The new ReJet HUD as the default (every area named, the goal on screen, out of the way of calls), the graffiti editor's small canvases and stamp preview fixed, a hidden debug menu for testers (jump to any area; saving off for that session). |
| 0.7.1 | 2026-12-13 | 7 | Hotfix: a long objective shows in full on ReJet's strip (it stopped at the game's line wrap), and the tags counter no longer switches to the police count in a fight. |
| 0.8.0 | 2026-12-14 | 8 | Achievements (66, a trophy wall, a banner with the DJ's call), local versus in widescreen with the ReJet HUD for 2 players, Graphics > Draw distance against pop-in (issue 6), the Deck's slowdown with black bars fixed (issue 5), Back alone opens the menu, ReJet's own font, Restart ReJet and more debug tools, a release gate that plays a real area. |

Decisions that still shape the work:
- **Single player before split screen** (user, 2026-10-30).
- **Settings:** the original is always one switch away. A first start uses the recommended settings for the machine (user, 2026-12-06).
- **Left out on purpose:** post-process AA (FXAA/SMAA) blurs the flat cel-shaded colours and the 2D art, which MSAA handles better. HDR and sharpening filters don't suit the art style.
- **The game's own HUD isn't moved to the screen edges:** tried in alpha 2 and dropped for ReJet's own HUD (ENHANCEMENTS.md).

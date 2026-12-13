# The HUD: how the game draws it, and the ReJet HUD

The menu setting **HUD: Classic / Refined / ReJet** (since 0.4.2, alpha 4; ReJet is the new "Velocity" design since 0.7.0). Classic is the game's own HUD, unchanged, in HD. ReJet draws our own HUD in the Garage style (the "Garage HUD" design board), close to the original's look (cel-shaded, not comic-like), with small improvements such as how many tags are left in the stage. It works in single player; split screen comes later ([ROADMAP.md](ROADMAP.md)).

It rests on two things: a way to leave out the original HUD, and the values it shows.

## How the game draws its HUD (found 2026-10-29)

- The 2D overlay is a tree of display nodes. `FUN_00011220` walks it: children at node + 0x28, siblings at + 0x30. For each node whose flags (+4) lack 0x40000, it pushes the matrix stack (0x1BB480), calls the node's draw method (vtable slot 3, thiscall, one argument 0) and pops it (0x1BB510).
- It is reached from the object list in `FUN_000131c0` through `FUN_00012650` (single player: straight to 0x11220; split screen: 0x11680 / 0x11450 / 0x118B0 / 0x11AE0, one per viewport flag at object + 0x40..0x4C, still to look at).
- The HUD's draw methods live in one block of game code, 0x100000-0x10F000. In single-player gameplay these node draw methods run (`REJET_HUDHIDE` logs them as `hud: node draw`):

| Draw method | Vtable | Draws (found by hiding one at a time, `REJET_HUDHIDE=cycle`) |
|---|---|---|
| 0x106AD0 | 0x1D5D60 | the health bar |
| 0x10E680 | 0x1D6138 | the can icon and the can count |
| 0x10DEA0 | 0x1D60F0 | the speed meter (bottom right) |
| 0x1080A0 | 0x1D5DE8 | the can icon, and the area name on the map screen (a shared sprite class) |
| 0x105A90 | 0x1D5D20 | nothing visible while skating; not seen after the first minutes of play |
| 0x10A590 | 0x1D5E28 | the **boost icon** (the yellow skater sign shown from 10 cans); confirmed in play 2026-10-30 |
| 0x03CA80, 0x07E2D0, 0x0BB4A0, 0x046540, 0x0F8030, 0x0FE6E0, 0x0F8A40, 0x0F8810 | | other 2D (title, map, effects) |

## Leaving out the original HUD

`loader/core/ui/hud.c` replaces `FUN_00011220` with the same walk in C (an HLE patch), so ReJet can skip chosen nodes. With `REJET_HUDHIDE=1` (a test switch for now) it skips every draw method in the HUD module:

- In gameplay the health bar, the can icon and count and the boost meter disappear; the 3D scene is untouched.
- On the map screen everything stays except the **area name** ("Garage" and its dotted bar), drawn by 0x1080A0, the same class as the can icon. So the setting skips a list of methods (health, cans, boost) and must leave 0x1080A0 alone while the map is open (for example: skip it only in frames where the HUD's other nodes draw).

## The values, read from the HUD's own nodes

The walker sees every HUD node, so the ReJet HUD can read what the original would draw from the same nodes, with no hunting for addresses that move between sessions (the can count's address did). `REJET_HUDLOG=1` logs these fields when they change:

| Node (draw method) | Field | Seen | Meaning |
|---|---|---|---|
| health (0x106AD0) | + 0x48 / + 0x60, + 0xA8 / + 0xC0, + 0x108 / + 0x120 | 395 / 585.5, 395 / 516.9, 395 / 516.9 then falling | quads in 640x480 space: the whole bar, this character's maximum, and the **current health** (+0x120 fell 516.9 to 406.1 under hits in play, 2026-10-30); lost health shows black |
| health | + 0x2B0 | 46 | the bar's length in 4-unit segments (0x1CB0B0 = 4.0), not the health |
| health | + 0x2B4 | a handle | the player (`FUN_00012890(handle)` returns the player object; draws while player + 0x16AC < 0) |
| cans (0x10E680) | + 0xB8 | 0 .. 15 in play | cans held (confirmed 2026-10-30: rises as cans are collected, falls when boosting or spraying) |
| cans | + 0xD8 | 30 | the can cap |
| cans | + 0xD0, + 0xD4 | 0 | digit glyphs of the count |
| speed (0x10DEA0) | + 0x1D0 / + 0x1D4 | 0 .. 2.31 | the **speed meter** (not a boost meter: it rises as you skate, full when boosting): current speed (clamped) over the maximum, as its update method 0x10DDA0 computes; that method also shifts the fill from blue to red with speed |

Confirmed in a real play session with `REJET_HUDLOG=1` (2026-10-30): the can count follows collecting and spending cans, and the speed meter reaches exactly 1.0 while boosting.

## The Refined HUD (the ReJet HUD until 2026-12-13)

Menu: Game > **HUD: Classic / Refined / ReJet** (`rejet.ini` [Display] `Hud=0/1/2`; the recommended settings pick ReJet, a bare rejet.ini Classic). Refined is the HUD this section describes, called ReJet until 2026-12-13; the ReJet HUD is now the Velocity design below. With ReJet, hud.c skips the original health bar (0x106AD0), cans (0x10E680) and speed meter (0x10DEA0), and `draw_rejet_hud` (menu.c) redraws them at the screen's edges, close to the game's shapes but cleaner: flat cel-shaded colour with a light top and shaded bottom, thin dark outlines and soft shadows (the user: modern, not comic-like). The can is red with no cans and yellow with some, as the game's. Each piece shows only when the game would show its own: the draw methods check the player's HUD flags at player + 0x16AC (player = *(manager + 0x98 + index * 4), manager at 0x236580, index in the node: health + 0x2B4, cans + 0x100, speed + 0x1D8), bit 31 for health, 0x4000000 for cans, 0x2000000 for speed. So the ReJet HUD is hidden in story scenes, on the map and in cutscenes, as the original. `REJET_SHOTSOVERLAY=1` makes `REJET_SHOTS` screenshots include ReJet's overlay.

## Score, tricks and tags (found 2026-10-30)

- **The stat getter** FUN_00108F00 (thiscall on the player, one id) feeds the popups. Named from two play sessions with `REJET_HUDLOG=1` (it logs all 17 when one changes): 0 / 1 health max / current, 4 / 5 can cap / cans, **6 the score**, **0xA tricks in the last combo**, 0xB the last graffiti soul picked up (0-based: 33 is soul 34), 0xC boost ready, **0xD / 0xE / 0xF the combo's points, multiplier (1, 2, 4, 8) and running total**. 2 and 3 are floats.
- **Popups** (each update method runs a state machine: slide in, hold 120 frames, fade):
  - 0x1009F0 (update 0x100790): points x multiplier in gold (0xE6C800), then the total; fade + 0x114, slide-in + 0x118, the total's fade + 0x11C; shown while player flag 0x100 is set. Its label is the full-width "X" at 0x1D1560.
  - 0x102940 (update 0x1027E0): "N TRICKS" from stat 0xA; fade + 0x134, slide-in + 0x13C; flag 0x20000000.
  - 0x104AD0 (update 0x1049D0): **"5/16"** when a tag is done; done + 0x48, total + 0x4C, fade + 0x134. Spawned by FUN_00108CA0 kind 1 from FUN_001077B0, which takes the numbers from **FUN_0004DC00** (thiscall on the object behind handle 9; fills a 0x118-byte summary: tags in the stage, then tags done, counted from the stage's tag spots by FUN_0003EEF0 / FUN_0003EF30).
  - 0x1054D0 (update 0x1053B0): **"GET No. N"** for a graffiti soul; the number + 0x11C (its player's stat 0xB + 1), fade 0..255 + 0x130, state + 0x128 (3 hold, 5 fade, 6 done). The pickup's camera spin hides it (flag 0x100000 off) and pauses its timer, so it shows on and off; meanwhile 0xFBD40 (vtable 0x1D58E8, outside the HUD module) draws a 3D title. ReJet skips both and shows one "GET No. N", large in the centre, from the node's first frame until it fades (it stays up while the node was last seen holding). ReJet tracks each popup node and shows the newest (a guard for two pickups close together; the user saw no wrong numbers before it). **Open:** on some runs the game's own soul text still appeared alongside ReJet's, though the logs show 0xFBD40 and 0x1054D0 skipped every time and no other new node drawing; it did not appear on the next run with the same drawing code. `REJET_HUDLOG=1` logs every node drawn while a soul popup is alive ("soul-time node") to catch it.
  - 0x104FF0: the trick's name (text from the language's string tables; flag 0x10000000). ReJet keeps the game's.
- **Race timer** 0x10F640 (update 0x10F540): the time in seconds is a float at + 0x84 (minutes, seconds and hundredths are made from it); hidden while + 0x48 has bit 31; mode + 0x160 (3 while racing). Its digits are a low-resolution sprite, so ReJet redraws it top centre in the game's blue (#6496FF), with fixed-width digits so the ticking hundredths don't shift it, hundredths small and raised as the game's. The race's other pieces stay the game's (sharp already): the countdown (0x10F180, 3D), "YOU WIN" and the mission text.
- ReJet (hud.c) reads these each frame, skips the three popups in ReJet mode and draws its own on their timing (menu.c): the score at the top left, the combo and "N TRICKS" sliding in below it, and **tags done / total** under the cans, which pops when a tag is done.

## Still to find

- Split screen: the per-viewport walkers (0x11680 etc.) need the same treatment.

## The ReJet HUD (the "Velocity" design, 2026-12-13)

`Hud=2`, the default in the recommended settings (the user, 2026-12-13); the earlier ReJet HUD is now *Refined* (`Hud=1`), saved settings keep their number. The merged direction of the HUD vision board: the "Velocity" layout and colour rules drawn with the game's own kit (black strips with bar marks, the keylined digits, tiles, Bahnschrift). Drawn by `draw_velocity_hud` (menu.c); its pure parts are in `ui/hudkit.c`, tested in `tests/test_hudkit.c`.

- **Layout:** score top left with the combo strip under it (points x multiplier, then the total) and "N TRICKS / trick name" in slanted lettering; health top right, then the paint row tucked just under it at 85% of its first size (can tile, cans / cap, boost arrows) and, only once a boost is ready, a small BOOST READY plate under the arrows (the user, 2026-12-13: the old plate was too big); HUD lettering is outlined at 12 points around a circle, as 4 left notched diagonals; the area (full name large for 2 s on entering, then a small strip; the four longest names have a short one for the strip, `hudkit_area_short_name`) and the tags bottom left (ReJet's own tag marker on a cyan tile: a ring over a downward arrow with a stepped corner, a nod to the game's 3D tag marker but drawn from scratch; then done / total, with no word after it (the marker says what's counted); when all are done the whole counter turns cyan, no badge: the user, 2026-12-13); speed segments bottom right; "GET No. N" on a yellow plate in the middle; races: a RACE strip and the timer top centre.
- **Colour has a job:** yellow is the player's (health, paint, boost ready), cyan is movement and progress (speed, tags), red only danger (health under a quarter), pink only while boosting (the speed segments and their sweep; the user: BOOST READY and the arrows stay yellow).
- **Motion only on change:** the combo strip slides in on the game's timing; a new multiplier kicks; a hit flashes the health bar and leaves a white trail that holds 0.35 s then drains; a bright sweep loops through the speed segments while boosting; a finished tag kicks its count; the area strip is large for two seconds on entering, then small.
- **Boost arrows:** a boost costs 10 cans and caps differ by character (20 to 35: fan sources, to confirm in play), so one arrow per 10 cans of this character's cap (`cans_max`, read live), each filling as its cans come in: dull ochre while filling, bright yellow with a light top when full.
- **Boosting** is the game drawing its boost composite (`boost_composite` in d3d.c, which Boost trails also uses): `d3d_boosting()`. The speed meter alone is full at top speed too, so it isn't used.
- **Trick names** (0x104FF0) are looked up as the game does: language `*(int *)0x258818` (0 Japanese .. 5 Italian), trick +0x44, kind +0x4C; kind 3 table 0x2233C4, below 0 table 0x222CBC, else table 0x223364 (0x17 per kind); each holds per language a list of string pointers. The node's fade is +0x60, slide-in +0x64, its row +0x54 (rows at 0x2270E0). The European tables are ASCII with a few Shift-JIS full-width letters, which convert; anything else (the Japanese tables) leaves the node to the game.
- **Numbers** are grouped by language: 11,520 (English, Japanese), 11.520 (German, Spanish, Italian), 11 520 (French).
- **The area** comes from the stage file the game opens (`Media\Stage\StgDA_...`, D the district, A the area: the format is `Stg%1d%1d_%s`), reported by the file layer (`hud_stage_opened`, kernel/io.c) and logged as `hud: area: stage NN`. Names are ReJet's own table of areas confirmed in play (hudkit.c): 00 Garage, 10 Shibuya Terminal, 12 Dogenzaka Hill; unconfirmed areas show no name. Stage 10 also loads behind the title screen (its attract demo).
- **Area names** (2026-12-13): all 18 areas are named in English in `hudkit.c`, each confirmed in play with the debug menu's area jump (list in SUBSYSTEMS.md). **Optional, still open: the game's own area names**, for the player's language. The game has them as text: table 0x2215A0, per language a list of 14 names (English at 0x221488: Shibuya Terminal, Chuo Street, Dogenzaka Hill, Hikage Street, ...). Its screens pick one through FUN_000756E0 on the object behind handle 0x128A (`*(manager + 0x98 + 0x128A * 4)`): lists at +0xB4, 16-byte entries whose first word is the name's index. That object (0x17C bytes, constructor 0x762A0, created by 0x76650) exists only while its screen is open: it was null all through play and with the pause map open. Its lists come partly from fixed tables (0x212AB0, 0x212BC0) and partly from code (0x75D00, 0x75DD0, 0x75EB0, 0x75F50); neither table dumped so far ties a stage file to a name. Finding that link would let ReJet show every area in the player's language.
- **The objective** (2026-12-13): the line the game shows in the centre when a mission gives you a goal. It is text, not a picture: each mission file (`Media\Mission\mssnNNNN.bin`) carries its lines in the five PAL languages, with markup (`$xNNN` position, `$n` line break, `$cN` colour, `$r` `$e` `$a`). The message window (draw method 0xF8A40) prints it through 0x3DD60 at 190,227 (found with `REJET_TEXTLOG`), typing it into the node at +0x54; the banner has flag 0x40000000 at +0x48 (talk boxes don't) and shows while its state (+0x170) is 2..7. The ReJet HUD leaves the banner out and shows the line, markup dropped (`hudkit_message_text`), on a thin strip under the area name, typing out as the game's does; it stays until the next mission file loads. The same banner also announces things that aren't objectives (a character joining you, after a race): those lines come from the talk-event files (`Media\Event\TalkEvent\*.bin`), not the mission file, so a banner counts as the objective only if its text starts one of the strings of the mission's `.bin` last opened (each follows a zero byte; the game opens the `.dat` next, which has no text). It is read when a banner first needs it (`hudkit_banner_in_file`), and decided once 5 letters are typed or the line is complete, the banner hidden until then: a couple of letters can match by chance anywhere in a binary file (the strip once showed just "De"). The others the game draws as usual. While a talk box shows (the DJ's call with his face, or anyone else's, bottom left: the same window without the banner flag, in any state from 1, a line starting, to 7, closing: `hudkit_talk_box_showing`), the area and objective strips slide out left, each by its own width past the screen's real edge (`hudkit_slide_away`; on a widescreen that edge is left of the canvas' 0), and come back after. Japanese (Shift-JIS) is refused and the game's banner shows instead; the small HUD font has Latin-1 for the accents. **To check in play:** an objective completed with no new one given at once should not stay on screen.
- **Not the objective:** the untextured stencil-filled shapes drawn through 0x6C2D0 near the end of a frame are scenery shown by zone (0x6B1C0 sets bit n of 0x212410 when the player is inside zone n's planes, 0x4AE80); they looked like lettering at first.

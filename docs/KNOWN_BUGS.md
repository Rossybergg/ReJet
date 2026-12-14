# Known bugs

Seen but parked until the main features work. Newest first; move an entry to `PROGRESS.md` when it is fixed.

| Seen | Where | What | Notes |
|---|---|---|---|
| 2026-12-14 | Fine textures, e.g. the blinds by the burger shop (Shibuya); lots in 99th Street | Some textures shimmer as you move | Not looked into yet; 99th Street is a good area to test. ReJet uploads every mip level the game gives, so the suspects are a texture with no mip levels or the game drawing it without them. Bug captures now list each draw's mip levels and filters (`stage0 mips ... filter ...` in draws.txt); capture one with the shimmering surface filling the screen. If it has no mip levels, ReJet could make them on the PC, behind Texture filtering. |
| 2026-12-14 | ReJet HUD, 3- and 4-player versus | Not supported yet: 3 or 4 players get the Classic HUD | The ReJet HUD is made and play-checked for practice and 2-player versus only; there aren't enough controllers here to test more (user). With 3 or 4 players ReJet switches to the Classic HUD by itself (`hudkit_style`, counted from the HUD trees the game draws each frame), and back for 1 or 2. Comes once the more important compatibility work is through. |
| 2026-12-14 | Practice Flag, widescreen | The picture may still flick to 4:3 for a moment, rarely (2 in about 40 s, from about 20 a match) | Stale menu-code return addresses reached through calls via a pointer (0x110877, 0x1188EF), which `ws_call_links` can't check. Next: check the pointer call's target is the next function down, or log the chain when a menu screen is seen. |
| 2026-12-10 | Windows PC, Shibuya Terminal | The game froze after about half an hour, music still playing (issue 4) | The freeze dump matches issue 2: the game thread at priority 15 looping in 0x144260, CRI ADX's spinner running. 0.6.2 uses ReJet's real lock on Windows too; testers are asked to confirm. If it isn't the fix, `[Audio] AudioLock=0` (or `git revert` of the commit) goes back. Move to PROGRESS once confirmed. |
| 2026-12-07 | Garage Graffiti page, Steam Deck | The middle icon loses its picture while hovered (back when you move off); fine on PC | Issue 3 remainder. The icon's picture is under 2 depth steps in front of its tile, within 32-bit rounding; 0.6.1's one-divide depth fixed PC and the other icons. Needs precise depth (a reversed float depth buffer): alpha 7. |
| 2026-12-06 | Steam Deck, bug report note | The on-screen keyboard doesn't open by itself; Steam + X opens it | `steam://open/keyboard` from a Proton game doesn't reach Steam; Steam's own API would need the game to be a Steam app. The note's help says Steam + X. |
| 2026-10-30 | ReJet HUD, graffiti soul pickup | Sometimes the game's own soul text shows alongside ReJet's "GET No. N" | Intermittent: the logs show the game's soul title (0xFBD40) and popup (0x1054D0) skipped on every run, and no other node drawing. Next time: run with `REJET_HUDLOG=1` and check the "soul-time node" lines, plus a snip of the text (docs/HUD.md). |
| 2026-10-29 | Entering a new area | One frame of about 0.25 s as the new scene's textures are uploaded on first use (was 0.45 s) | Upload them while the loading screen is up instead: hook D3D's `Register` (0x1934A0) or pre-upload during idle loading frames. |
| 2026-10-28 | 2D text in batches | Quads drawn as one indexed batch (e.g. 24 indices) don't get the half-texel inset yet, so a faint line may remain along some text above 640x480 | `inset_quad_texcoords` handles single quads and non-indexed batches. |
| 2026-10-28 | Intro fly-through, grind rails | Shimmering: see-through black patches flicker over the rails as the camera moves | User report. Possibly the stencil shadow volumes (the shadow quad darkens where the stencil count is off: z-fighting between volume and rail, or volume caps). Capture with F11 when it happens. |
| 2026-10-28 | Intro fly-through (frame ~2400) | A large flat white shape covers the lower part of the screen | Not a regression (same with the 10-27 build). Check against the original: may be foreground geometry missing its texture or lighting. |
| 2026-10-27 | Garage | No ground shadow under the player | No character shadow volume is drawn there; find how the character shadow is made. |

## The original game's own behaviour

Not ReJet bugs: the original game does the same, because ReJet runs its code unchanged (see CLAUDE.md, "The original game's code"). Issues about these get the `original game` label. Anything ReJet can do about them from outside the game's code is an enhancement behind a setting.

| Seen | Where | What | Notes |
|---|---|---|---|
| 2026-12-14 | Dogenzaka Hill (any area) | A group of distant buildings appears at once (issue 6) | The game's own visibility lists: 0x6B1C0 finds the first zone (a 6-plane volume, 0x4AE80) containing the camera point and sets that zone's list of scenery groups in 0x212410; the draw passes 0x6BEF0, 0x6C140, 0x6C2D0 and 0x6CBB0 draw only those groups. Crossing into a zone switches its list on. ReJet's Graphics > Draw distance (Nearby, Far) adds the nearest zones' lists (popin.c); Original keeps the game's. |

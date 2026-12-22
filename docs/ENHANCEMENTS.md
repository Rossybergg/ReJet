# Enhancements

What ReJet adds to the original game, done and planned. Every enhancement is a setting in the in-game ReJet menu (F1, or Back on a controller), saved to `rejet.ini`, with the original behaviour available. Ideas are ordered roughly by value for the effort; each says what it needs.

## Done

| Enhancement | Notes |
|---|---|
| ReJet menu | In-game pause menu in the JSRF style with the ReJet logo and animations (slide in/out, staggered rows, gliding selection); controller and keyboard, with Xbox button icons when a controller is connected; settings saved at once. |
| Achievements | ReJet's own (docs/ACHIEVEMENTS.md): read from the game's progress object and the HUD's tag count, kept in `achievements.ini` beside `rejet.ini`, listed on the menu's Achievements page (a trophy wall), with a banner in the HUD's style and the radio DJ's "goal" call read from the player's own game, played on ReJet's own mixer voice. They change nothing in the game; Use original settings turns off the banner and the sound. |
| Presentation | ReJet icon (from the logo's R), clean window title, a start-up splash with the logo that fades into the game's first logo. |
| Bug reports | Menu → Report a bug: a capture of the moment plus a category and typed note (`note.txt`). F10/F11/F12 for markers, captures, screenshots, with on-screen confirmations. |
| Any resolution | 480 to 2160 lines in the chosen aspect (800 for the Steam Deck, and the display's own height marked "native"), live (device reset). VSync live too. |
| Widescreen (Hor+) | 16:10, 16:9, 21:9, live: the game's projection and its culling are widened (more visible at the sides, same vertical view, no pop-in at the old edges); 2D keeps 4:3 proportions in the middle (full-screen 2D such as fades and cutscene bars spans the screen). The front-end and pause screens (Now Loading, the load screen, character select, the map, the intro) are 3D sets built for 4:3, so they're shown as the original picture stretched to fill instead. |
| First-run setup | No launcher needed: with no game files found, ReJet asks for the disc image (checked, extracted to `Game\` with progress) or an extracted folder, and remembers it; the ReJet menu can ask again. |
| Cleaner 2D at high resolution | No dark seams around 2D art (DXT transparent texels get their neighbours' colour) and no coloured lines along text boxes (quad texture coordinates pulled in by half a texel). |
| Full screen, window size | Borderless full screen, and a window size independent of the resolution, live. DPI aware (sharp on scaled displays). |
| Texture filtering | Anisotropic 2x-16x, live. |
| FPS counter | Live. |
| Volume, mute in background | Live; music is lowered while the menu is open. |
| Always 60 Hz | The PAL disc runs as PAL60; 50 Hz is gone. |
| Anti-aliasing (MSAA 2x, 4x, 8x) | Smooth edges on outlines and geometry; Graphics page, live, off by default. The game draws into a multisampled colour and depth surface, resolved into the back buffer at Swap and before screen copies (d3d.c, `msaa_*`); render-to-texture targets stay single-sampled. |
| Recommended settings | A first start (no display settings in `rejet.ini`) sets ReJet up for the machine: full screen at the display's resolution and closest shape, ReJet HUD, 16x filtering, 4x MSAA, the game in Windows' language (`settings_recommended`). Display > Use recommended / Use original settings (the Xbox's look, keeping the resolution). Players' saved settings are never replaced. |
| Quicker start-up | The graffiti warning can be skipped with Start or A, like the game's logos (ReJet recognises its picture and stops waiting for vblanks until it's gone). |
| ReJet HUD | HUD: Classic / ReJet. ReJet redraws the health bar, cans, boost sign, speed meter, score, trick combos, tags done / total, the race timer and graffiti soul pickups, sharp at any resolution and at the screen's edges, in a modern cel-shaded style. Shown only when the game would show its own (docs/HUD.md). |
| Draw distance | Original, Nearby (the default on PC), Far. The game draws only the scenery groups of the zone holding the camera (0x6B1C0, mask at 0x212410), so groups pop in as you cross into a zone. Its 11 calls go through ReJet, which runs the game's pick unchanged and then adds the groups of the 3 or 6 nearest zones (distance outside each zone's volume and nearest sub-volume, by the game's own plane test: `popin.c`, `popin_game.c`). Items (spray cans and the like) also have their own range in FUN_00043EC0: hidden past 500 units, fading in from 450 (constants at 0x1CB2E0..E8, shared with other code). Its 8 calls go through ReJet, which sets the range only for the check (750 Nearby, 1000 Far, fading over the last tenth) and puts the game's values back. Original on the Steam Deck, measured 2026-12-14 (user): Far tanks the frame rate (20 to 30 fps), Nearby still drops frames on a quick 180 (45 to 60 fps). |
| Split screen in widescreen | 2-player versus: each viewport's 2D is squeezed around its own centre and clipped to its own 4:3 band (`ws_2d_pivot`, `ws_2d_band`), the versus setup screen is stretched like the other menus (`ws_is_flat_menu_code`), and menu detection takes only linked return addresses, so Flag no longer flicks to 4:3 (`ws_after_call`, `ws_call_links`). Each player gets the ReJet HUD in their half (`hudkit_hud_slot`); 3 or 4 players get the Classic HUD. Alpha 8. |
| HUD size | Game > HUD size, 50% to 150% in steps of 10, live: the ReJet HUD's layout scaled, keeping to the screen's edges, with the soul pickup in the same place on screen; split screen's HUDs scale the same way. Alpha 9. |
| Rumble | Controls > Rumble: Off, 25%, 50%, 75%, 100% (the original), live; stopped while the ReJet menu is open. The game itself rumbles only when you're hit and when its own Vibration option is switched on (docs/SUBSYSTEMS.md, Input). Alpha 9. |
| Hold Start to skip cutscenes | A cutscene (story scenes, and the fly-over that opens an area) skips when Start or Enter is held for 0.6 s, with a "Hold Start to skip" prompt that fills as you hold. The game lets you skip one with A or Start only after you've seen it once; ReJet holds that to its own skip (`cutscene.c`; docs/SUBSYSTEMS.md, Cutscenes). One hold skips one cutscene: to skip the next as well, let go and hold again. No setting: not holding Start is the original, so Use original settings leaves it on (a deliberate exception, like the clear boost). Alpha 9. |
| Right-stick camera | Controls > Right-stick camera (off by default, the user's choice): while skating, the right stick turns the game's own trailing camera round you, and it stays where you put it; up and down tilts it. Speed (Slow, Normal, Fast), invert either way, and Auto recentre (off by default: behind you after 3 s without the right stick, keeping your course while you hold a direction, once per swing as LT does). LT recentres as in the original. The turn goes on the camera's own tether, so the game keeps it out of walls; the tilt uses the game's own collision test (`camera.c`, `camkit.c`; docs/SUBSYSTEMS.md, Camera). A quicker follow behind the skater was tried and dropped: it fought the player (the user). Alpha 9. |
| Photo mode | F8 or Game > Photo mode, while skating, grinding or in the air: the game stands still (people, traffic, the skater) while it keeps drawing, a free camera moves within about 20 m of the skater (sticks, LT / RT, or WASD, arrows, Q / E), the HUD and skate trails are hidden, and A / Space saves a PNG of the game's picture alone to Pictures\ReJet. A controls line with button icons (Y / H hides it) shows each time it opens. Leaving puts the game and its camera back as they were. Nothing changes until the player opens it, so it needs no setting (`photo.c`, `photokit.c`; docs/SUBSYSTEMS.md, Photo mode). Alpha 10. |
| Custom graffiti from a picture | Game > Custom graffiti: PNG, JPEG or BMP pictures from `%LOCALAPPDATA%\rejet\graffiti` become new designs, a tab per size (LB / RB) with a live preview of the canvas; Delete removes a design. Whole picture or Fill; Save makes a new design save as the game's editor starts one (its own starting settings, from the game's tables), with the editor's picture, the thumbnail, the canvas and a DXT3 wall copy (a least-squares and colour-pair search per block, about 30% less error than a quick encoder), named and signed as the game names and signs saves. The player's own designs are never changed. Nothing changes until the player saves, so it needs no setting (`ui/graffiti.c`, `ui/graffkit.c`; docs/SUBSYSTEMS.md, Custom graffiti). Alpha 10. |
| Clear boost | While boosting the game alternates its scene between a 512x512 and a 128x128 target, so its picture moved at 30 fps and smeared. ReJet draws it every frame without the ghosting (d3d.c, `boost_big_target`, `boost_composite`; only while a boost is on, since the graffiti editor uses 128x128 targets too). The Xbox's trails were a setting (Boost trails) until 2026-12-14, when the user chose to keep only ReJet's. The one deliberate exception to "the original always one switch away": Use original settings doesn't bring the trails back. |
| Steam Deck (through Proton) | Detected (`platform.c`); its own settings (1280x800 full screen, no MSAA, 2x filtering) hold 60 fps, with a "Steam Deck detected" message. Under Proton CRI ADX's priority lock is replaced by a real one (`audio/adx_lock.c`): no cutscene freeze, no music crackle. Clean quit, no stutter after sleep. README: Playing on a Steam Deck; `tools/art/make_steam_art.ps1` for library artwork. |

## Next

The current alpha's plan is in [ROADMAP.md](ROADMAP.md); these are the candidates after it.

| Idea | Why | What it needs |
|---|---|---|
| Button remapping | Players expect it on PC; keyboard layout is fixed now. | A Controls page that edits bindings, saved to `rejet.ini`. |
| Custom soundtrack | The Xbox let JSRF play music ripped to the hard disk. Planned, alpha 10. | Map a Windows folder of music to the Xbox soundtrack API (XAPI soundtracks, DSound/WMA decode); check the game's use first. |
| Controller prompts | Xbox 360/One button names match; PlayStation names would need a controller library (below). | Small. |
| The US and Japanese discs | More players can use ReJet. Planned, alpha 11 or later. | Each disc's addresses from our own analysis, keyed by XBE hash. |
| PlayStation and Switch controllers | Without Steam they aren't XInput, so ReJet doesn't see them. Not picked yet. | A controller library beside XInput, or the Windows Gaming Input API. |

## Tried and dropped

- **The game's own HUD moved to the screen edges in widescreen** (alpha 2). HUD draws were recognised by the game code above them (the HUD layer at 0x1367B on the stack) and squeezed towards the edges. But the game draws its HUD several ways (screen-space quads, orthographic and perspective 3D, vertex programs, and the trick display partly through the sprite list cutscenes share); each needed its own fix, and centre pieces stretched. ReJet's own HUD replaced it; the code was removed in 0.4.0.

## Later / ideas

- **HD texture packs** (local ComfyUI pipeline, never distributed), the same as ReWhacked's plan.
- **Smooth motion above 60 fps** (experimental): the game's logic is locked to 60, so this would mean interpolating frames; see [HIGH_FRAME_RATE.md](HIGH_FRAME_RATE.md).
- **3- and 4-player versus with the ReJet HUD**: 2 players work (alpha 8); more need controllers to test with.
- **Graphics extras**: sharper shadows (stencil shadows are resolution-independent already), optional bloom-free/cleaner look.
- **Quality of life**: pause when the window loses focus, quick restart of a level (Restart ReJet, alpha 8, goes back to the title), speedrun timer overlay.

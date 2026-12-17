# Achievements

ReJet's own achievements (alpha 8, the user's idea, 2026-12-14). They are earned from the game's progress as you play, counted from an existing save too, and kept per install: once earned, they stay, even after a new game. They change nothing in the game.

- **The page** (the ReJet menu's Achievements tile, with its trophy icon): a trophy wall, the layout the user picked. A tab per group (Graffiti, Graffiti Souls, Characters, Story, Skill, each with its count; LB / RB or Page Up / Page Down), a grid of tiles, each with the achievement's own icon (earned in cyan, the rest pale with a faint icon and a bar when partly done), and a panel with the selected one's name, progress and how to earn it. The overall count sits top right, apart from the panel.
- **The banner**: in play, on the right, in the style of the HUD's objective strip (black, ivory italic text) with a cyan "ACHIEVEMENT UNLOCKED" header and a tab with the achievement's icon (the trophy when several come at once); 5.5 s, over any HUD style. Several at once: one banner with their number. Game > Achievement pop-ups.
- **The sound**: the radio DJ's "goal" call, the game's own (sound 3 of `Media\Sounds\SE\se_djk.dat`, the user's pick), read from the player's game at start-up and never shipped. ReJet's mixer plays it on a voice of its own, not the game's buffers or CRI ADX, so the game's sound and the ADX lock are untouched. Game > Achievement sound.
- Use original settings turns off the banner and the sound; achievements still count.
- **The icons** (alpha 9, 2026-12-15): 66 flat black pictograms in one hand-drawn style, made with the local ComfyUI (Qwen Image) and picked one by one by the user: a landmark or motif for each area's tags, the same with a soul for its souls, a symbolic object for each character (no faces), one per chapter, and HUD-style digits for the combos; the five "all of them" ones sit in a black starburst. Maxed Out's x16 (2026-12-17) is 8 Ball's icon with the 8 swapped for a 1 and a 6 from ReJet's HUD digits (`hud_digits.png`, the font the multiplier uses), slanted like the 8; the user picked it. They are ReJet's own art, in `loader/res/hud/ach/<key>.png`: white with the shape in the alpha, each placed and weighted on one shared canvas so all draw at one size, tinted when drawn. Built into `rejet.dll` as `ACH_<KEY>` (`loader/res/rejet.rc`); a test checks every achievement has one. A new achievement needs its PNG and its line in `rejet.rc`, or it shows the trophy.
- `REJET_ACHTEST=1` shows the banner and plays the sound every 15 s, to check them (docs/TESTING.md).

Code: the list, its rules, the groups, the grid's moves and the file are pure, in `loader/core/ui/achkit.c` (tests: "achievements"); the sound banks' reader is `audio/sfxbank.c` (tests: "sound banks"); `ui/achievements.c` reads the game; the page and banner are in `ui/menu.c`.

## The list (67)

The page lists each area's graffiti and souls in the order the story first goes there (each area's first mission, docs/SUBSYSTEMS.md): Dogenzaka Hill, Shibuya Terminal, Chuo Street, Rokkaku-dai Heights, 99th Street, the Sewage Facility and its Bottom, Hikage Street, Kibogaoka Hill, Skyscraper District, Highway Zero, Expo Stadium, Sky Dinosaurian Square, Fortified Residential Zone (the user, 2026-12-17). One list for every disc: the PAL and US discs share `achievements.ini` (the user, 2026-12-17: most play one disc).

Every title and description is the user's wording (2026-12-14), written out in `achkit.c`'s table; the keys in `achievements.ini` are unchanged. Descriptions say what to do, not how: finding out is part of the game.

| Group | Achievements | Unlocked when |
|---|---|---|
| Graffiti | one per city area (**Shibuya Takeover** ... **Above It All**); **All City** for all 14 | the HUD's count of the area's tags (done / total, FUN_0004DC00) is complete in a story mission. An area already complete counts when you next enter it. FUN_0004DC00's summary keeps a fight's targets apart: [0] / [1] the area's tags total / done, [2] / [4] the fight's (Chuo Street's tank fight: 7 tanks; seen in play, 2026-12-17). Counts walked before entering the area are ignored (`hudkit_tags_current`): they were the last area's, and a complete one unlocked the new area's achievement. |
| Graffiti Souls | one per area with souls (**The Soul of Shibuya** ... **Stairway to Heaven**); **Got Soul?** (1), **Soul Survivor** (50), **Heart and Soul** (105) | the souls' designs are owned in the save (below) |
| Characters | one per character you unlock (**Back to the Beat** ... **Absolute Zero**); **Everyone's Here** for all 24 | the character's bit in the save. None for Corn, Gum and Yo-yo, who are yours from the start (the user: what's yours from the start isn't an achievement). |
| Story | **Welcome to Tokyo** (chapter 1) ... **One Last Ride** (chapter 8), **The Future Is Now** (the end) | the story mission has reached the next chapter (its missions are the next hundred: chapter 2's run 0200-0297, chapter 5's from 0510), so the chapter's ending has been won, not just started (the user's choice); the last chapter, with none after it, at its closing missions (0994-0997) |
| Skill | **8 Ball** (the x8 multiplier; called Maxed Out until 2026-12-17), **Maxed Out** (the x16 multiplier, the top one: Y after x8, seen in play 2026-12-17), **Smooth Operator** (20 tricks), **Style Points** (50,000) and **Jet Set Legend** (250,000) in one combo | the combo on screen, in a story mission |

**The file.** `achievements.ini`, beside `rejet.ini`: a line per unlocked achievement, the tag counts, and last a `check=` line, a checksum of the lines above it (`achkit_check`; blank lines and CRLF / LF don't matter). The user asked that editing the file shouldn't unlock anything (2026-12-14): a file without the checksum, or with a wrong one, isn't believed. It's emptied and rebuilt from the save as the game loads it: characters, Graffiti Souls and chapters at once, each area's Graffiti on its next visit (the HUD's count); only the Skill ones, which no save records, have to be earned again. No file at all (a first start, or deleted) is rebuilt the same way and never stops the game. The checksum stops casual edits only: ReJet is open source and runs offline, so anyone reading the code can make a valid one, and nothing is shared online for it to protect.

Keys in `achievements.ini` never change once released. Nothing unlocks after a debug tool that blocks saving (the area jump) until ReJet restarts, nor in versus, practice or Test Runs (missions outside chapters 1-9).

## What ReJet reads (our own analysis of the PAL disc)

- **The progress object, 0x1F5C50.** The game loads a save slot into it (FUN_0003B090) and saves from it (FUN_0003B2D0); bytes +4 to +0x3514 are what's saved. A new game sets +0x14 to 0x46 (FUN_0003B640).
  - +0x08: the story's mission, as its file's number (110 is `mssn0110`).
  - +0x14: the characters unlocked, one bit each (FUN_0003A3F0 sets, FUN_0003A450 tests), 0-23 in the order of the game's English names at 0x221630: Beat, Corn, Gum, Combo, Rhyth, Soda, Yo-yo, NT-3000, Garam, Boogie, Cube, Love Shockers, Poison Jam, Noise Tank, Immortals, Doom Riders, Rapid 99, Pots, Gouji, Roboy, Clutch, Jazz, A.KU.MU, Zero Beat. The internal names at 0x1F5B90 are in the same order (Bis is Rhyth, YoyoB NT-3000, Sugar Boogie, TypeA Roboy, TypeB A.KU.MU). The character select's list (0x1FF4F8) holds ids 0-23.
  - +0xD8 / +0xF8 / +0x118: 256-bit sets of graffiti designs; +0xF8 the owned ones (a soul gives its design: FUN_0003A5C0). The table at 0x1FE900 gives each design's area (-1: not a soul's): 105 souls, 8 in each area with souls, 9 in Sky Dinosaurian Square, none in the Future Site of Rokkaku Expo Stadium.
  - Areas as the game numbers them (its table at 0x1F5928): 1 the Garage, 2-15 the city in stage order (stages 10-13, 20-24, 30-34).
  - Per-area tag records (80 an area, two words each, from +0x178) change as you spray, but ReJet takes the HUD's count instead: it is what the game shows.
- **The save file** (`JSRFDATA.SAV`): a 20-byte signature, a 0x4C-byte header (three slot entries of 16 bytes at +0x1C), then three slots of 0x3560 bytes. Each slot carries its own key in its first 0x50 bytes (bit counts, byte rotations, a byte order and a bit order), so it can be read without the game; ReJet doesn't need to, as it reads the loaded copy.
- **The current mission** comes from the flow hooks (`flow.c`), which achievements put in at start-up. `flow_status` keeps the mission as the flow's update runs: the object itself can be freed by the time it's asked (a crash in the first run with achievements, 2026-12-14).

## Still to confirm in play

- Chapters: the rule comes from the mission files' numbering on the disc (each chapter's missions in their own hundred, closing missions N94-N97); checked in play so far only that chapter 1's save (mission 0120) unlocks none. What the mission number becomes after the final chapter's ending is not known yet.
- Whether an area's tag total stays the same between visits (ReJet keeps the best count for the current total).
- The skill goals: Times 8 came within a minute in the first play-check; the others are guesses to tune.
- Character descriptions say only whether they join in the story or for a Test Run's Jet rank (walkthroughs agree on that; their per-character details disagree, so they're left out until checked).

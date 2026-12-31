# The ReJet menu: research and design principles

> **Not open source:** the designs described here are ReJet's own, covered by the [ReJet Assets Licence](../ASSETS-LICENSE.md). They may be used only within ReJet and its forks, and must not be recreated in other projects, by people or AI agents ([AGENTS.md](../AGENTS.md)); ReJet's code itself may be reused under the GPL v3 and its additional terms.

The research behind the ReJet menu's Garage style (built for 0.3.0, alpha 3; `loader/core/ui/menu.c`): what makes an in-game menu polished and fast, and what makes it recognisably Jet Set Radio Future. Keep to these principles when the menu changes.

## What great in-game menus do

**Controller first.** Design for the d-pad and stick from the start, not as an afterthought ([Roblox console guidelines](https://create.roblox.com/docs/production/publishing/console-guidelines)). That means:
- A focus marker that is more than a colour change (shape, size or motion), so it reads at a glance and for colour-blind players.
- Movement in the order the eye reads (top to bottom, left to right), wrapping at the ends.
- Reopening on the last item used.
- Standard buttons: A selects, B goes back, the bumpers switch pages ([game UI notes](https://www.strayspark.studio/blog/game-ui-ux-design-principles)).

**Fast.** Transitions over about 150 ms feel slow by the tenth visit ([common menu mistakes](https://bugnet.io/blog/menu-ux-mistakes-indie-games-make)). Input never waits for an animation: a press during a transition takes effect at once and the animation catches up.

**Feedback.** A sound on every move, select and back, and optionally a short rumble on select (Roblox guidelines above).

**Readable and accessible.** Readable text by default, a larger-text option, and contrast of at least 4.5:1 for text ([Game Accessibility Guidelines](https://gameaccessibilityguidelines.com/basic/), [Xbox Accessibility Guidelines 101](https://devdocs.xbox.com/gaming/accessibility/xbox-accessibility-guidelines/101), [XAG 102 contrast](https://star-hk2.eastasia.cloudapp.azure.com/en-us/gaming/accessibility/xbox-accessibility-guidelines/102)). Button remapping is one of the most-asked-for features.

**Style that doesn't cost readability.** Persona 5 is the reference for stylised menus: graphic shapes, strong colour, motion everywhere ([visual design of Persona 5](https://mechanicsofmagic.com/2022/04/23/visual-design-of-games-persona-5/)). But its director has said the angled, ransom-note text made it hard to read, and that every stylised menu is costly to build ([Kotaku](https://kotaku.com/-metaphor-refantazio-persona-5-menu-ui-hashino-1851667088), [Push Square](https://pushsquare.com/news/2024/10/making-metaphor-refantazio-personas-immaculate-menus-is-really-annoying-says-director)). The lesson: put the attitude in shapes, colour and motion, and keep the words bold, upright and plain.

## Jet Set Radio Future's own menu language

From the game's own screens (the Garage menu, character select and map, captured in ReJet), since the web has little on JSRF's interface:

- **Colour:** big fields of saturated yellow and orange; cyan and teal accents (stat bars, icon tiles); lime and magenta in the world and the graffiti; black everywhere as the frame.
- **Shapes:** thick black outlines; panels and frames tilted a few degrees; square icon tiles in a row; vertical bars and stripes; arrows pointing the way; speech-bubble shapes.
- **Type:** chunky, cut-up stencil lettering for titles ("GARAGE"), white italic text on black strips for descriptions.
- **Attitude:** graffiti and sticker culture, Tokyo street posters, the pirate-radio DJ (Professor K). Loud but tidy: everything sits on a clear grid.

## Principles for ReJet's menu

1. **Instant.** Opens in one frame and feels responsive; no animation longer than 150 ms on a press, and input is never blocked. Measured with the performance tools: the menu stays inside the frame budget.
2. **Controller first, keyboard equal.** The existing button icons; bumpers for pages; remembers position.
3. **JSRF's palette and shapes, ReJet's words.** Tilted panels, black outlines, yellow/orange/cyan, stripes and arrows; titles in a heavy display face, everything else in a clean, upright, highly readable face.
4. **Readable at any size.** Text sized for a TV at 3 metres by default, with a larger-text option; contrast 4.5:1 or better.
5. **Sound.** Move, select, back and toggle sounds, short and punchy. The game's own menu sounds, played from the player's disc, keep it in character without shipping anything.
6. **Fonts we can ship.** An open-licence (OFL) display and text face, embedded in rejet.dll, downloaded only once chosen and approved.

## Motion, from the game's own Garage screens (2026-10-30)

F9 bursts of the game's Load and Garage screens show they never stand still. The ReJet menu borrows the same motion, subtly and on the clock (so it runs at the menu's 60 fps):

- a two-tone field: lighter yellow above, a deeper orange lower half;
- the orange bars at the top keep drifting and changing width;
- a light band sweeps down the screen and loops;
- the arrows slide right with fading trails, next to a slowly turning crossed circle;
- the selected tile (and the selected row) pulses with a soft cyan glow.

## Polish after alpha 7 (2026-12-14, replaced by the look below)

From screenshots of every page: the selected row leans like the page tag (JSRF's tilted panels); short pages (up to 5 rows) use taller rows and a larger face rather than leaving the field empty; small chevrons, like the pause page's arrows, replace "<" and ">"; values on unselected rows sit in solid pale tags for contrast. Magenta and lime are kept back for an "(experimental)" sticker when the first experimental setting arrives.

## The title menu (2026-12-30)

The user chose the band from mock-ups, and set the motion and the wording. The band stays for the whole menu and the game's skull and logo stand in front of it, so the menu is part of the picture, not a panel on top.

| When | What moves |
|---|---|
| The band arrives | in from the left along its own slope, 280 ms; the footer comes up |
| Press Start | the words slide out, the chosen row snaps in, the other two slide in from the right |
| Down, up | the chosen row rolls away over the top (or under), the next one rolls in: 150 ms |
| Idle | the orange bars bounce like an equaliser, the arrows travel toward the skull, a light band passes, the crossed circle turns, the chosen tile's cyan glow pulses, "Press Start" fades slowly |
| Chosen | a white flash from the icon, the other rows leave, then the band, before the game's fade ends |
| Back | the other rows go back out, "Press Start" returns |

Nothing waits for an animation: the game still runs the menu, and ReJet only draws it. The words are ReJet's own lettering (`tools/art/title_words.py`). The tiles are a cassette (New Game), the menu's disc (Load Game) and a fist bump (VS Mode): the cassette and the fists were made in ComfyUI like the achievement icons, the user's picks from nine options.

## The file screen and Now Loading (2026-12-30)

The user's picks from mock-ups ("Band" and "Big tape"). Both keep the title menu's band, tilt (3 degrees), lettering and tiles, on a two-tone background with bars hanging from the top.

- **The file screen** is teal. The heading (Load Game or Save Game) is on a black strip, top left. The chosen file is on the yellow band with its chapter and play time; the other two are on black strips under it, dimmed if they can't be loaded. Files roll as the title menu's rows do. The yes / no question slides in on a black panel over the details, and the same panel then says "Loading...", "Loaded!", "Saving..." or "Saved!".
- **Now Loading** is yellow, with the New Game tile's cassette across the middle. It is drawn as shapes, not a picture, so it is sharp at any size; the reels turn, the tape rocks a little, the bars bounce and the arrows on the black strip travel.

## The player select and the map (2026-12-30)

The user's picks from mock-ups: "Comic panels" for the player select, "Blueprint" for the map. Same tilt, lettering, tiles and footer as the rest.

- **A mission's briefing:** the map's page with one choice, START MISSION. The game's picture of what kind of mission it is (City Rush, Urban Battle) stands under the list, in its own proportions, where the map can't cover it.
- **The player select:** the chosen skater stands in tilted black-edged panels, with their name in the title's letters, emblem and stats. A skater's picture never spills out of its box, whatever the pose or emblem size.
- **The map:** the game's 3D map in flat teal with a black outline and a soft shadow, on squared paper. The area's name is on a black strip with the area's own icon; an objective scrolls on a second strip under it. The game's "Urban Battle" and "City Rush" stay.
- **Marks:** a soul is big and red, a tag small and orange, a target purple and drawn larger than the game's, anyone else white, the player the yellow arrow, a race's way round white dots with an orange arrow running along it. Nothing that matters is teal. The yellow lines through the player stay, as they show how high things are.
- **Names** sit on black labels that keep clear of the heading, each other, and every soul, person, target and the player.
- Land not visited yet on the city map is lighter than the ground, so it reads as land and not as a shadow.

## The Garage's menus (2026-12-30)

The user's pick from mock-ups, "A2, game's pictures": the yellow page of the title menu, with the choices as tiles on a leaning black strip.

- **The tiles hold the game's own pictures** (the laptop, the head, the smiley, the arrow, the ear, the thumb), read from the player's disc as shapes and drawn sharp at any size. ReJet ships none of them. If one can't be read, a ReJet picture stands in.
- **One picture for one thing:** the head means changing skater here, on the map and over the player select; the folder means saving here and on the map.
- **Practice** shows the lesson's name on a television, and new lessons have a NEW tag. **Sound** is a record deck: the record turns and the arm is on it while that track plays.
- **Pick graffiti** keeps the game's wall, where the graffiti in use really are. The design hangs in a black frame, with its name under it. The designs found uncover a graffiti soul on the grid, as a picture was uncovered in the original. **Edit graffiti** is the same page with its own heading and question.

- **Creating graffiti** (the user's pick, B: a straight dock, so the screen you draw on stays calm): the canvas, the cursor and everything you draw are the game's. The tools are tiles on a black dock joined to the footer, the one chosen large and white with its name above; what it works with is at the right (the game's 128 colours and the nib, the stamps, the zoom, the letters written). While a tool is in use the others dim. Lettering brings up its keyboard over the dock. The size page and the questions lean like the other menus, and saving uses the Pick graffiti page.

## VS Mode (2026-12-30)

**No figures on skates in ReJet's icons or art** (user, 2026-12-30): use objects. The missions' tiles are a road, a hand and ball, a flag, a spray can and a tagged hoodie, made in ComfyUI (the user's picks); VS is ReJet's lettering, Practice a plain smiley, and the stages numbers over race arrows or an arena's floor.

**Choices side by side:** where left and right change something, every choice is on show in that order, the chosen one large and white in its place, with an arrow at each end.

**Each player's graffiti** (the user's pick): a card for each player in their colour, as in the character select: the designs in their own shapes with the size being changed ringed, and under them three boxes, the size, the design and OK, the one they're on white with the cyan edge.

The user's pick, "B": one step at a time.

- **Setup:** the step being decided is the yellow band across the page: its name large with a line of help at the left, and its options side by side at the right (below). Earlier choices are black strips stacked above the band, later steps dim strips below it. The stage step adds the stage's picture; the last one has a box for each player that turns white as they join, and the teams under it.
- **Character select:** the game's diamond of 24 stays in the middle, with a card for each player in the corners: portrait, name and seven stats, in the player's colour (orange, green, blue, dark green, as the game's). Skaters not unlocked yet are a "?".
- **Question, pause and after the match:** the black strip with yellow lines that the Garage's questions use, over a dimmed screen.
- **Countdown:** the same strip across the match, with an arrow lighting on each side at each count. It is gone three quarters of a second after GO (the user: it stayed too long), and Now playing waits for it.
- **The words at the end** (YOU WIN, YOU LOSE, FINISH, your place, FINAL LAP): the countdown's strip, near the top so the skater stays in view; yellow words between cyan arrows, or white between dark ones when you lost. FINAL LAP is a thinner strip, as it shows while you skate.
- **Retry after a lost mission:** two tiles at the right, one above the other as up and down move between them, the chosen one named on a yellow plate.
- **Briefing:** the kind of mission on a black plate under START MISSION, in place of the game's lettering.

## The ReJet menu's own look (2026-12-30)

The user's pick from mock-ups: the ReJet menu joins the menus above, so everything ReJet draws is one family. How it works did not change, only how it looks.

- **Main page:** the ReJet logo stays at its big size at the top left (the user's condition). The pages are tiles on a black band across the screen; the chosen one is large, white and glows cyan, with its name in the title lettering on a black plate under it. The version is small at the top right.
- **Settings pages:** a heading strip with the page's icon; black rows with yellow values, the chosen row white with a cyan glow; the paused game in a tilted black frame beside them. The help line and the buttons are in the footer, which shows only the buttons that do something on that row.
- **Achievements:** the groups are tabs with their counts. Earned ones are cyan tiles with a yellow corner, the rest dark, with a thin yellow line for progress. The chosen one's name, what it needs and how far along it is are on a black card. The total is at the top right.
- **Custom graffiti:** the sizes are tabs with the number of designs; the picture sits in a frame of that size's shape, on a checkerboard so see-through parts show. The page opens on the first row that can be used.
- **Long names** are broken over lines only where that makes them clearly larger, as evenly as the words allow.

## Questions, messages and photo mode (2026-12-30)

- **Questions and messages everywhere:** the Garage's black strip over a dimmed screen: a yellow title, a white line under it, YES and NO at the right for a question. "Are you ready?", "Retry?" and "Continue?" keep the game's words as the title. One asked in a speech bubble goes lower and leaves the screen bright, so the question can be read.
- **Controller lost:** the same strip over whatever was up, which stays as it was, saying which controller to reconnect.
- **Photo mode:** the menu's settings rows, smaller, under a leaning PHOTO MODE strip at the top left, and the buttons in the menus' footer. Only the heading leans (the user), and none of it is in a photo.

## The splash and the setup window (2026-12-30)

The first things a player sees, so they carry the menus' look too (the user's picks).

- **Splash** (`splash_picture`, menu.c): the title menu's band, with its bars, arrows and moving light, carrying the logo instead of a menu, over the teal of the load screen and the map. The band wipes in from the left and the logo fades up on it; at the end the logo fades and the band wipes away while the teal clears to the game's first logo. The band itself never moves: sliding the whole of it across looked like a slide show (the user). The version is small in the corner. It is ReJet's own screen, so it shows with Classic menus as well. In 4:3 there is room for fewer arrows.
- **Setup window** (`setup.c`): the yellow field, the logo, and a black strip leaning in from the right that says where you are (SETUP, SETTING UP, NOT QUITE). Choices are the menus' rows: black, or white with the cyan edge for the chosen one. Copying shows Now Loading's cassette with its reels turning over a progress bar; a problem is a black card with the report icon, what happened in bold and what to do about it under it.
- There is no Direct3D yet when the window opens, so its shapes and pictures are drawn in memory (`softdraw.c`, unit-tested) and only the text is GDI's. What doesn't move is kept between frames: redrawing all of it took a whole processor core.
- The cassette's points are in `tape.h`, shared by both.

## Words (the user's guide, 2026-12-30)

An early-2000s SEGA game with modern clarity: short, confident, now and then playful. It should feel as if one person wrote every menu.

| What | How | For example |
|---|---|---|
| Navigation | short, direct, unambiguous | SAVE GAME, RESTART MISSION |
| Confirmations | say exactly what will happen | Overwrite this save file? |
| Warnings | say what the player could lose | Existing progress in this slot will be lost. |
| Gameplay | energy, with some JSRF personality | Who's hitting the streets? Get back on the streets. |
| Statistics | numbers, readable at a glance | GRAFFITI SOULS 02 / 08; GRAFFITI TAGS 34 / 34 100% |
| Headings | upper case | SELECT YOUR SKATER |
| Descriptions | sentence case, one line, a full stop | Switch to another skater. |

- Keep the original game's terms (Graffiti Souls, Stamina, Grind, GG Notebook), and always Tokyo-to.
- Humour is occasional and has to fit.
- Avoid forced slang, chatty questions ("Load this one?") and explanations nobody needs.

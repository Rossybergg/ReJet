/* Changing which graffiti the player sprays without going back to the Garage (docs/SUBSYSTEMS.md, "The graffiti
 * you spray"). The game's own code is unchanged: ReJet stores the choice where the Garage's Pick page does and puts
 * the design in its place on the sheet the walls are drawn from. */
#pragma once

#define TAG_PRESETS 28 /* the game's own designs of each size */

/* Whether the graffiti can be changed now: an area of the story is loaded, with its sheets. */
int tags_ready(void);
/* The design in use for a size (0 SS .. 4 XL): the game's own by number (0 to 27), or with *own set the player's,
 * by its GRAFFITI number. */
int tags_now(int size, int *own);
/* Spray this design from now on. 0 if it couldn't be read, with nothing changed. */
int tags_use(int size, int design, int own);

/* The Garage's Pick page (menu_garage_pick), from the map. One step a game tick: what's held, and A and B just pressed.
 * Returns 0 once it's closed; *sound is the menu sound to make, if any. */
enum { TAG_UP = 1, TAG_DOWN, TAG_LEFT, TAG_RIGHT };
struct PickPage;
void tags_page_open(void);
int tags_page_step(int dir, int choose, int back, int *sound);
int tags_page(struct PickPage *p); /* what to draw */

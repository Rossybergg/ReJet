/* Achievements (docs/ACHIEVEMENTS.md): read from the game's progress as it plays, kept in achievements.ini beside
 * rejet.ini. The list and its rules are in achkit.c. */
#pragma once
#include "achkit.h"

/* Loads achievements.ini and puts in the flow hooks (which mission is playing). Once, at start-up. */
void achievements_init(void);
/* Each frame (menu.c): reads the game now and then, and unlocks what's done. */
void achievements_frame(void);
/* The Graffiti Souls of an area (the game's number for it, 2 to 15; -1 for all of them): how many there are. */
int achievements_souls(int area);
/* How many of all of them the player has. The game's own total also counts the 20 designs a new game starts with. */
int achievements_souls_owned(void);
/* What the Achievements page lists: the state, and the last snapshot (for progress). */
void achievements_view(AchState *st, AchSnapshot *s);

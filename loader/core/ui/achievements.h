/* Achievements (docs/ACHIEVEMENTS.md): read from the game's progress as it plays, kept in achievements.ini beside
 * rejet.ini. The list and its rules are in achkit.c. */
#pragma once
#include "achkit.h"

/* Loads achievements.ini and puts in the flow hooks (which mission is playing). Once, at start-up. */
void achievements_init(void);
/* Each frame (menu.c): reads the game now and then, and unlocks what's done. */
void achievements_frame(void);
/* What the Achievements page lists: the state, and the last snapshot (for progress). */
void achievements_view(AchState *st, AchSnapshot *s);

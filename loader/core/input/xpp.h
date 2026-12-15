/* The controller layer (xpp.c) for the rest of ReJet. */
#pragma once

/* Sends each controller the rumble it should have now (none while the ReJet menu is open). The menu calls it as it
 * opens and closes, since the game, paused behind it, doesn't poll. */
void xpp_rumble_refresh(void);

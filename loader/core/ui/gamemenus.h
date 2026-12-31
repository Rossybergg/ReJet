/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* ReJet's versions of the game's menus while playing: the player select (ui/gamemenus.c). */
#pragma once

/* hle.c, once the game is loaded. */
void gamemenus_install(void);
/* Whether this draw method is one now in place of 0xFA1D0 (the map's scrolling line, and the words of the DJ's spoken
 * calls). */
int gamemenus_news_method(unsigned long draw);
/* ReJet's player select was drawn this frame or the last. */
int gamemenus_select_shown(void);

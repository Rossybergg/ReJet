/* REJET_STAGELOG=1: log the game's stage and mission loads (research for the debug menu's area jump). */
#pragma once

int stagetrace_wanted(void);
/* Puts the loggers into the world manager's vtable; returns how many entries it replaced. */
int stagetrace_install(void);
/* The debug menu's Area log: on puts the loggers in (once; they stay), off stops the lines (the loads and the flow's
 * states). */
void stagetrace_set_logging(int on);
int stagetrace_logging(void);

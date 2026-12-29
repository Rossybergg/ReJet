/* REJET_INPUT, the scripted controller presses (docs/TESTING.md): "<seconds>[@<port 1-4>]:<button>[/<seconds held>]
 * ,...", each press held 0.2 s unless it says (the D-pad 0.1: menus take a longer one as two, 2026-12-29). Pure, so the limits are tested: the release gate's route is about 460 presses and 5,400 characters,
 * past the 128 and 4,096 the reader had, so the whole switch was ignored and the gate never left the title's attract
 * demo (found 2026-12-14). */
#pragma once

#define INPUTSCRIPT_MAX 2048   /* presses */
#define INPUTSCRIPT_TEXT 16384 /* characters of REJET_INPUT (Windows holds up to 32,767) */

typedef struct InputPress {
    unsigned long long at_ms;
    unsigned long hold_ms;
    unsigned long port; /* 0 to 3 */
    char button[12];
} InputPress;

/* Parses `text` (changed in place) into at most `cap` presses; `ports` gets a bit per port used. Returns the count. */
int inputscript_parse(char *text, InputPress *out, int cap, unsigned long *ports);

/* REJET_INPUT parsed: the count, 0 when unset, or -1 when it is set but too long to read (never silently ignored). */
int inputscript_from_env(InputPress *out, int cap, unsigned long *ports);

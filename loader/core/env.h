/* ReJet's REJET_* switches: environment variables for testing and debugging (every one is in
 * docs/TESTING.md). One place to read them (env.c), so each switch is one line where it's used. */
#pragma once

/* Set, and fits in buf (cap bytes, counting the terminator): 1 with the value in buf. Otherwise 0,
 * with buf empty. */
int env_get(const char *name, char *buf, unsigned cap);
/* Set at all, whatever its value. */
int env_set(const char *name);
/* The value's first character, or 0 if unset. */
int env_char(const char *name);
/* On: set, and starting with '1' (the usual REJET_X=1). */
int env_flag(const char *name);
/* The value as a decimal number (atol: leading digits, 0 if none), or `unset` if unset. */
long env_long(const char *name, long unset);

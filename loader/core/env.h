/* REJET_* switches: environment variables for testing and debugging (docs/TESTING.md). */
#pragma once

/* 1 with the value in buf if set and it fits; otherwise 0 with buf empty. */
int env_get(const char *name, char *buf, unsigned cap);
int env_present(const char *name);
/* The value's first character, or 0 if unset. */
int env_char(const char *name);
/* Set and starting with '1'. */
int env_flag(const char *name);
/* The value as a decimal number (atol), or `unset` if unset. */
long env_long(const char *name, long unset);

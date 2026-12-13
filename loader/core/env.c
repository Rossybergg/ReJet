/* ReJet's REJET_* switches (env.h). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include "env.h"

int env_get(const char *name, char *buf, unsigned cap)
{
    DWORD n = GetEnvironmentVariableA(name, buf, cap);
    if (n == 0 || n >= cap) { /* unset, or too long (n is then the size it needs) */
        if (cap)
            buf[0] = 0;
        return 0;
    }
    return 1;
}

int env_set(const char *name)
{
    return GetEnvironmentVariableA(name, NULL, 0) > 0;
}

int env_char(const char *name)
{
    char v[64];
    return env_get(name, v, sizeof v) ? (unsigned char)v[0] : 0;
}

int env_flag(const char *name)
{
    return env_char(name) == '1';
}

long env_long(const char *name, long unset)
{
    char v[64];
    return env_get(name, v, sizeof v) ? atol(v) : unset;
}

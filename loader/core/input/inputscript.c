#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "env.h"
#include "input/inputscript.h"

static unsigned long usual_hold_ms(const char *button)
{
    static const char *const dpad[] = {"up", "down", "left", "right"};
    for (int i = 0; i < 4; i++)
        if (!strcmp(button, dpad[i]))
            return 100;
    return 200;
}

int inputscript_parse(char *text, InputPress *out, int cap, unsigned long *ports)
{
    char *tok, *ctx = NULL;
    int n = 0;
    *ports = 0;
    for (tok = strtok_s(text, ",", &ctx); tok && n < cap; tok = strtok_s(NULL, ",", &ctx)) {
        InputPress *p = &out[n];
        char *colon = strchr(tok, ':'), *at = strchr(tok, '@'), *slash;
        if (!colon)
            continue;
        *colon = 0;
        p->port = 0;
        if (at && at < colon) {
            *at = 0;
            p->port = (unsigned long)(atoi(at + 1) - 1) & 3;
        }
        p->at_ms = (unsigned long long)(atof(tok) * 1000.0);
        slash = strchr(colon + 1, '/');
        if (slash)
            *slash = 0;
        snprintf(p->button, sizeof p->button, "%s", colon + 1);
        p->hold_ms = slash ? (unsigned long)(atof(slash + 1) * 1000.0 + 0.5) : usual_hold_ms(p->button);
        *ports |= 1ul << p->port;
        n++;
    }
    return n;
}

int inputscript_from_env(InputPress *out, int cap, unsigned long *ports)
{
    static char text[INPUTSCRIPT_TEXT];
    *ports = 0;
    if (!env_get("REJET_INPUT", text, sizeof text))
        return env_present("REJET_INPUT") ? -1 : 0;
    return inputscript_parse(text, out, cap, ports);
}

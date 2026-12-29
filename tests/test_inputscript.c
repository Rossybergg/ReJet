/* REJET_INPUT (loader/core/input/inputscript.c): the release gate's scripted route must reach the game whole. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "test.h"
#include "input/inputscript.h"

static InputPress g_out[INPUTSCRIPT_MAX];

void test_inputscript(void)
{
    char text[64], route[12000];
    unsigned long ports;
    int n, len = 0;

    snprintf(text, sizeof text, "3:start,5.5:down,9@2:a,bad,7@4:ls_up");
    n = inputscript_parse(text, g_out, INPUTSCRIPT_MAX, &ports);
    CHECK(n == 4);                                        /* "bad" has no time: skipped */
    CHECK(g_out[0].at_ms == 3000 && g_out[0].port == 0 && !strcmp(g_out[0].button, "start"));
    CHECK(g_out[1].at_ms == 5500 && !strcmp(g_out[1].button, "down"));
    CHECK(g_out[2].port == 1 && !strcmp(g_out[2].button, "a"));
    CHECK(g_out[3].port == 3 && !strcmp(g_out[3].button, "ls_up"));
    CHECK(ports == 0xB);
    CHECK(g_out[0].hold_ms == 200 && g_out[1].hold_ms == 100 && g_out[3].hold_ms == 200);

    snprintf(text, sizeof text, "36.83:ls_up/0.94,9:down/0.3"); /* held as long as a recorded press was */
    CHECK(inputscript_parse(text, g_out, INPUTSCRIPT_MAX, &ports) == 2);
    CHECK(!strcmp(g_out[0].button, "ls_up") && g_out[0].hold_ms == 940 && g_out[1].hold_ms == 300);

    /* a route as long as the release gate's (about 460 presses, 5,400 characters) arrives whole, from the
     * environment as the game reads it: it used to be dropped altogether (2026-12-14) */
    for (int i = 0; i < 900; i++)
        len += snprintf(route + len, sizeof route - len, "%s%d.%d:ls_up", i ? "," : "", 90 + i / 5, (i % 5) * 2);
    SetEnvironmentVariableA("REJET_INPUT", route);
    n = inputscript_from_env(g_out, INPUTSCRIPT_MAX, &ports);
    CHECK(n == 900);
    CHECK(n == 900 && g_out[899].at_ms == 269800);

    /* too long to read: said so, not taken as no script */
    {
        static char huge[INPUTSCRIPT_TEXT + 100];
        memset(huge, '1', sizeof huge - 1);
        huge[sizeof huge - 1] = 0;
        SetEnvironmentVariableA("REJET_INPUT", huge);
        CHECK(inputscript_from_env(g_out, INPUTSCRIPT_MAX, &ports) == -1);
    }
    SetEnvironmentVariableA("REJET_INPUT", NULL);
    CHECK(inputscript_from_env(g_out, INPUTSCRIPT_MAX, &ports) == 0);
}

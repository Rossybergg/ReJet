/* ReJet's unit tests: run every group, report, exit non-zero on any failure. Built with the
 * loader (rejet_tests.exe in build\loader); tools/release_check.py runs it. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "test.h"

int g_test_failures, g_test_checks;

/* The loader code under test logs through log_printf; the tests don't need its output. */
void log_printf(const char *fmt, ...)
{
    (void)fmt;
}

void menu_toast_for(unsigned long long ms, const char *fmt, ...)
{
    (void)ms;
    (void)fmt;
}

void log_backtrace(const void *stack, unsigned depth)
{
    (void)stack, (void)depth;
}

/* psh.c compiles through the shader cache; the tests never compile, they only translate. */
void *shader_compile(const char *src, const char *name, const char *profile, char *err, size_t errcap)
{
    (void)src, (void)name, (void)profile, (void)err, (void)errcap;
    return NULL;
}

void shader_dump(const char *kind, unsigned index, const char *src)
{
    (void)kind, (void)index, (void)src;
}

static const struct {
    const char *name;
    void (*run)(void);
} GROUPS[] = {
    {"texture conversion", test_texconv},
    {"pixel shader constants", test_psh},
    {"widescreen", test_widescreen},
    {"draw distance", test_popin},
    {"disc images", test_iso},
    {"settings", test_settings},
    {"platform", test_platform},
    {"CRI ADX lock", test_adx_lock},
    {"vertex programs", test_vsh},
    {"HUD (Velocity)", test_hudkit},
    {"REJET_* switches", test_env},
    {"boost targets", test_boost},
    {"font metrics", test_fontmetrics},
    {"debug menu", test_debugkit},
    {"menu button", test_padkit},
    {"controller kinds and players", test_padmap},
    {"the game's button pictures", test_btnkit},
    {"the ReJet title menu", test_titlekit},
    {"the game's menu pictures", test_pickit},
    {"the setup window's shapes", test_softdraw},
    {"button and key layout", test_bindkit},
    {"3D sound", test_s3dkit},
    {"echo", test_reverbkit},
    {"right-stick camera", test_camkit},
    {"photo mode camera", test_photokit},
    {"photo mode look", test_photokit_look},
    {"disc address tables", test_disc},
    {"achievements", test_achkit},
    {"custom graffiti", test_graffkit},
    {"sound banks", test_sfxbank},
    {"ReJet Radio songs", test_songkit},
    {"texture-stage state", test_xstate},
    {"texture cache lookup", test_ptrmap},
    {"settings sent to Direct3D", test_statecache},
    {"depth from far to near", test_depthkit},
    {"the display's refresh rate", test_pacekit},
    {"whole-file writes", test_filewhole},
    {"portable mode", test_datadir},
    {"scripted input", test_inputscript},
};

int main(void)
{
    size_t groups = sizeof GROUPS / sizeof GROUPS[0];
    for (size_t i = 0; i < groups; i++) {
        int before = g_test_failures, checks = g_test_checks;
        GROUPS[i].run();
        printf("%-24s %s (%d checks)\n", GROUPS[i].name, g_test_failures == before ? "ok" : "FAILED",
               g_test_checks - checks);
    }
    /* The last line is read by tools/release_check.py (and the README's badge): keep its form. */
    if (g_test_failures)
        printf("%d of %d checks failed\n", g_test_failures, g_test_checks);
    else
        printf("all tests passed: %d checks in %u groups\n", g_test_checks, (unsigned)groups);
    return g_test_failures ? 1 : 0;
}

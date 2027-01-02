/* ReJet's unit tests (tests/README.md): a minimal harness. Each test is a function that uses
 * CHECK; a failed CHECK prints where and what, and the run exits non-zero. */
#pragma once
#include <stdio.h>

extern int g_test_failures, g_test_checks;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        g_test_checks++;                                                                 \
        if (!(cond)) {                                                                   \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                     \
            g_test_failures++;                                                           \
        }                                                                                \
    } while (0)

/* CHECK with the values printed (integers). */
#define CHECK_EQ(a, b)                                                                   \
    do {                                                                                 \
        g_test_checks++;                                                                 \
        long long a_ = (long long)(a), b_ = (long long)(b);                              \
        if (a_ != b_) {                                                                  \
            printf("  FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b, a_, b_); \
            g_test_failures++;                                                           \
        }                                                                                \
    } while (0)

/* CHECK for floats, within eps. */
#define CHECK_NEAR(a, b, eps)                                                            \
    do {                                                                                 \
        g_test_checks++;                                                                 \
        double a_ = (double)(a), b_ = (double)(b);                                       \
        if (a_ - b_ > (eps) || b_ - a_ > (eps)) {                                        \
            printf("  FAIL %s:%d: %s ~ %s (%g vs %g)\n", __FILE__, __LINE__, #a, #b, a_, b_); \
            g_test_failures++;                                                           \
        }                                                                                \
    } while (0)

void test_texconv(void);
void test_camkit(void);
void test_photokit(void);
void test_photokit_look(void);
void test_disc(void);
void test_fontmetrics(void);
void test_debugkit(void);
void test_padkit(void);
void test_padmap(void);
void test_btnkit(void);
void test_titlekit(void);
void test_pickit(void);
void test_softdraw(void);
void test_bindkit(void);
void test_s3dkit(void);
void test_reverbkit(void);
void test_achkit(void);
void test_graffkit(void);
void test_sfxbank(void);
void test_songkit(void);
void test_psh(void);
void test_widescreen(void);
void test_popin(void);
void test_iso(void);
void test_settings(void);
void test_platform(void);
void test_adx_lock(void);
void test_vsh(void);
void test_hudkit(void);
void test_env(void);
void test_boost(void);
void test_xstate(void);
void test_ptrmap(void);
void test_statecache(void);
void test_depthkit(void);
void test_pacekit(void);
void test_filewhole(void);
void test_datadir(void);
void test_inputscript(void);

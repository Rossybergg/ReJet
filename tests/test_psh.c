/* Pixel shader (register combiner) constants (loader/core/d3d/psh.c). */
#include <string.h>

#include "d3d/psh.h"
#include "test.h"

/* A definition (D3DPIXELSHADERDEF dwords) set up like JSRF's graffiti combiner: 8 stages,
 * unique C0 per stage, stage 0 mapped to register 1, stage 2 to register 2, stage 5 to
 * register 0, the rest unmapped (F); each stage's own C0 in the definition is distinct. */
static void graffiti_like(DWORD def[64])
{
    memset(def, 0, 64 * sizeof def[0]);
    def[53] = 8 | (0x10 << 8);   /* PSCombinerCount: 8 stages, PS_COMBINERCOUNT_UNIQUE_C0 */
    def[57] = 0xFF0FF2F1;        /* PSC0Mapping, a nibble per stage (stage 0 lowest) */
    def[58] = 0xFFFFFFFF;        /* PSC1Mapping: none */
    def[59] = 0xFF;              /* final combiner constants: unmapped */
    for (int st = 0; st < 8; st++)
        def[10 + st] = 0xFF000000u | (unsigned)(st + 1) * 0x10; /* PSConstant0[st]: blue = (st+1)*16 */
}

/* On the Xbox, SetPixelShader loads the definition's own constants and SetPixelShaderConstant
 * overwrites only the stages mapped to that register (D3D 0x19A6A0). Using the game's
 * register for every mapped stage instead made a register the game never sets read as zero,
 * and sprayed graffiti came out fully transparent (2026-10-29). */
static void constants_follow_the_xbox(void)
{
    DWORD def[64];
    float live[18][4];
    const float zero[4] = {0, 0, 0, 0}, one[4] = {1, 1, 1, 1};
    graffiti_like(def);
    psh_constants(def, NULL, live); /* SetPixelShader */
    for (int st = 0; st < 8; st++)
        CHECK_NEAR(live[st][2], (st + 1) * 16 / 255.0, 1e-6); /* every stage: its own value */
    psh_set_constant(def, 0, zero, live); /* the game sets register 0... */
    CHECK_NEAR(live[5][2], 0.0, 1e-6);   /* ...which only stage 5 maps */
    CHECK_NEAR(live[0][2], 1 * 16 / 255.0, 1e-6);
    CHECK_NEAR(live[2][2], 3 * 16 / 255.0, 1e-6); /* register 2, never set: the definition's value */
    psh_set_constant(def, 1, one, live);
    CHECK_NEAR(live[0][0], 1.0, 1e-6); /* stage 0 maps register 1 */
    CHECK_NEAR(live[1][2], 2 * 16 / 255.0, 1e-6); /* unmapped stages never change */
    psh_constants(def, NULL, live); /* SetPixelShader again: back to the definition */
    CHECK_NEAR(live[5][2], 6 * 16 / 255.0, 1e-6);
}

/* Without UNIQUE_C0 every stage uses stage 0's constant and mapping. */
static void shared_constant(void)
{
    DWORD def[64];
    float live[18][4];
    const float one[4] = {1, 1, 1, 1};
    graffiti_like(def);
    def[53] = 8; /* PS_COMBINERCOUNT_SAME_C0 */
    psh_constants(def, NULL, live);
    for (int st = 0; st < 8; st++)
        CHECK_NEAR(live[st][2], 16 / 255.0, 1e-6);
    psh_set_constant(def, 1, one, live); /* stage 0's register: all stages */
    for (int st = 0; st < 8; st++)
        CHECK_NEAR(live[st][0], 1.0, 1e-6);
}

/* The water (issue 20): stage 1 is looked up where stage 0's texture moves it. Read as black until 2027-01-02. */
static void bump_env_map(void)
{
    static char hlsl[32 * 1024];
    DWORD def[64], state[32] = {0};
    const float game[4] = {0.06f, 0.01f, 0.05f, 0.02f}; /* as the states are kept: 00, 01, 11, 10 */
    float m[4];
    memset(def, 0, sizeof def);
    def[53] = 1;
    def[54] = 1 | 6 << 5; /* PROJECT2D, BUMPENVMAP */
    CHECK(psh_to_hlsl(def, 0, hlsl, sizeof hlsl));
    CHECK(strstr(hlsl, "float4 t1 = tex2Dproj(s1, float4(i.t1.xy + bump") != NULL);
    CHECK(psh_to_hlsl(def, PSH_NO_Q(0) | PSH_NO_Q(1), hlsl, sizeof hlsl)); /* as the water is drawn */
    CHECK(strstr(hlsl, "t0 = tex2D(s0, i.t0.xy)") != NULL);
    CHECK(strstr(hlsl, "t1 = tex2D(s1, i.t1.xy + bump)") != NULL);
    def[54] = 1 | 1 << 5;
    CHECK(psh_to_hlsl(def, 0, hlsl, sizeof hlsl));
    CHECK(strstr(hlsl, "bump") == NULL); /* every other shader is as it was */
    CHECK(psh_mode_known(0, 3) && psh_mode_known(1, 0) && psh_mode_known(6, 1));
    CHECK(!psh_mode_known(6, 2) && !psh_mode_known(7, 1) && !psh_mode_known(17, 1));
    memcpy(&state[22], game, sizeof game);
    psh_bump_matrix(state, m);
    CHECK_NEAR(m[0], 0.06, 1e-6);
    CHECK_NEAR(m[1], 0.01, 1e-6);
    CHECK_NEAR(m[2], 0.02, 1e-6);
    CHECK_NEAR(m[3], 0.05, 1e-6);
}

void test_psh(void)
{
    bump_env_map();
    constants_follow_the_xbox();
    shared_constant();
}

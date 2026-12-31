/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* The ReJet title menu's timing and order (see titlekit.h). */
#include "ui/titlekit.h"

static float ease(double t) /* fast, then settles */
{
    double u = t < 0 ? 1 : t > 1 ? 0 : 1 - t;
    return (float)(1 - u * u * u);
}

int titlekit_step(TitleAnim *a, int state, int sel, int saves, double now)
{
    if (state != TITLE_STATE_START && state != TITLE_STATE_MENU && state != TITLE_STATE_CHOSEN)
        state = 0;
    if (sel < 0 || sel >= TITLE_ROWS)
        sel = 0;
    if (state != a->state) {
        if (!a->state)
            a->t_in = now;
        else if (!state) {
            a->left = a->state;
            a->t_out = now;
        }
        if (state == TITLE_STATE_MENU) { /* the menu comes up on its row: nothing slides between rows */
            a->sel = sel;
            a->dir = 0;
        }
        a->t_state = now;
        a->was = a->state;
        a->state = state;
    }
    if (state && sel != a->sel) {
        /* without a save the game skips Load Game, so the row two below is one press away */
        a->dir = sel == titlekit_below(a->sel, 0) || !saves ? 1 : -1;
        a->prev = a->sel;
        a->sel = sel;
        a->t_sel = now;
    }
    return state || (a->left && now - a->t_out < TITLE_OUT_MS);
}

float titlekit_in(const TitleAnim *a, double now)
{
    if (a->state == TITLE_STATE_CHOSEN && now - a->t_state > TITLE_CHOSEN_MS)
        return 1 - ease((now - a->t_state - TITLE_CHOSEN_MS) / TITLE_OUT_MS);
    if (a->state)
        return ease((now - a->t_in) / TITLE_IN_MS);
    return a->left && a->left != TITLE_STATE_CHOSEN ? 1 - ease((now - a->t_out) / TITLE_OUT_MS) : 0;
}

int titlekit_leaving(const TitleAnim *a, double now)
{
    return !a->state || (a->state == TITLE_STATE_CHOSEN && now - a->t_state > TITLE_CHOSEN_MS);
}

int titlekit_back(int state, const unsigned char pressed[4])
{
    return state == TITLE_STATE_MENU && ((pressed[0] | pressed[1] | pressed[2] | pressed[3]) & TITLE_PRESSED_B) != 0;
}

int titlekit_below(int sel, int i)
{
    return (sel + 1 + i) % TITLE_ROWS;
}

int titlekit_can_pick(int row, int saves)
{
    return row != TITLE_ROW_LOAD || saves;
}

float titlekit_fit(float right)
{
    const float from = 1462, margin = 40;
    float f = (right - from - margin) / (2560 - from - margin);
    return f > 1 ? 1 : f < 0.5f ? 0.5f : f;
}

float titlekit_rows_fit(float right)
{
    float f = (right - 1870) / 600; /* they are 600 wide, against the right edge */
    return f > 1 ? 1 : f < 0.5f ? 0.5f : f;
}

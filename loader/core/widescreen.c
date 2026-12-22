/* Widescreen (Hor+) maths (see widescreen.h). */
#include <math.h>

#include "widescreen.h"
#include "disc.h"

int ws_is_menu_code(DWORD addr)
{
    static const DWORD MENU_CODE[][2] = {
        {PA(0x00110000u), PA(0x00120000u)}, /* the menu block */
        {PA(0x00066D10u), PA(0x00066DA6u)}, /* Now Loading's camera, FUN_00066D10 */
        {PA(0x00120880u), PA(0x00120B3Fu)}, /* Garage pages, FUN_00120880 (703 bytes) */
        {PA(0x00120B50u), PA(0x00120CA6u)}, /* Garage pages, FUN_00120B50 (342 bytes) */
    };
    for (size_t i = 0; i < sizeof MENU_CODE / sizeof MENU_CODE[0]; i++)
        if (addr >= GA(MENU_CODE[i][0]) && addr < GA(MENU_CODE[i][1]))
            return 1;
    return 0;
}

int ws_is_flat_menu_code(DWORD addr)
{
    /* the versus setup screen: FUN_0013ADE0, FUN_0013ACE0 and the panels they draw; nothing
     * outside calls into it (2026-12-14) */
    return addr >= GA(0x001383D0u) && addr < GA(0x0013B010u);
}

int ws_after_call(const unsigned char *p)
{
    return p[-5] == 0xE8 || (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) || (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) ||
           (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10);
}

int ws_call_links(const unsigned char *p, DWORD ret, DWORD inner)
{
    if ((p[-2] == 0xFF && (p[-1] & 0x38) == 0x10) || (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) ||
        (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10))
        return 1; /* through a pointer: the target can't be checked */
    if (p[-5] == 0xE8) {
        DWORD target = ret + (DWORD)(p[-4] | p[-3] << 8 | p[-2] << 16 | (DWORD)p[-1] << 24);
        return inner >= target && inner - target < WS_MAX_FUNCTION;
    }
    return 0;
}

int ws_counts_as_menu(int menu_code_near, int drawing_hud_piece)
{
    return menu_code_near && !drawing_hud_piece;
}

float ws_k(unsigned w, unsigned h)
{
    return ((float)w / (float)h) / (4.0f / 3.0f);
}

void ws_widen_planes(float planes[4], float k)
{
    if (k > 1.01f) {
        float t = planes[3] * k; /* tan of the wider half angle; the other term is 1 / cos */
        planes[0] = planes[2] = sqrtf(1.0f + t * t);
        planes[1] = -t;
        planes[3] = t;
    }
}

void ws_patch_projection(WsProjection *st, D3DMATRIX *m, float k)
{
    if (m->_34 == 0.0f || m->_44 != 0.0f) /* not a perspective projection */
        return;
    if (m->_11 != st->patched || st->patched == 0.0f)
        st->original = m->_11;
    m->_11 = st->original / k;
    st->patched = m->_11;
}

int ws_fit(long cw, long ch, unsigned rw, unsigned rh, RECT *out)
{
    long w = cw, h = ch;
    if (cw <= 0 || ch <= 0 || !rw || !rh) {
        SetRect(out, 0, 0, cw > 0 ? cw : 0, ch > 0 ? ch : 0);
        return 1;
    }
    if ((LONGLONG)cw * rh > (LONGLONG)ch * rw)
        w = (long)((LONGLONG)ch * rw / rh);
    else
        h = (long)((LONGLONG)cw * rh / rw);
    out->left = (cw - w) / 2;
    out->top = (ch - h) / 2;
    out->right = out->left + w;
    out->bottom = out->top + h;
    return w == cw && h == ch;
}

float ws_2d_pivot(long vl, long vr, long w)
{
    return vr > vl ? (float)(vl + vr) * 0.5f : (float)w * 0.5f;
}

void ws_2d_band(long vl, long vr, long w, float k, long *bl, long *br)
{
    long span = vr > vl ? vr - vl : w, band = (long)((float)span / k + 0.5f);
    long left = (long)(ws_2d_pivot(vl, vr, w) + 0.5f) - band / 2;
    *bl = left;
    *br = left + band;
}

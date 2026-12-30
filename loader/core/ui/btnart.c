/* Based on ReJet (https://github.com/Rossybergg/ReJet). HUD and menu designs by the ReJet project.
 * This code is GPL-3.0 with additional terms (LICENSE-ADDITIONAL-TERMS.md): keep this notice. ReJet's artwork,
 * and its designs recreated other than through this code, are not open source (ASSETS-LICENSE.md). */

/* The game shows Xbox buttons in its dialogue boxes and menus. With another controller ReJet draws that
 * controller's over them as the picture is handed to the graphics card: the game's code and files stay as they are.
 * What goes where is in ui/btnkit.c. Controls > Buttons in the game turns it off. */
#include "ui/btnart.h"

#include <stdlib.h>

#include "input/pads.h"
#include "kernel.h"
#include "settings.h"
#include "ui/btnkit.h"
#include "ui/fonts.h"

static IDirect3DTexture9 *g_made; /* the last one made: areas load the picture again, the controller rarely changes */
static unsigned g_made_id;

unsigned btnart_want(unsigned long long name)
{
    PadLook look;
    if (name != BTNKIT_SHEET || !g_settings.game_buttons)
        return 0;
    look = pads_look();
    return btnkit_id(&look);
}

/* The label font's letters, as large as fit */
static void draw_text(const char *s, unsigned char *cover, int w, int h)
{
    BITMAPINFO bi = {{sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB}};
    DWORD *px = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0) : NULL;
    if (bmp && px) {
        HGDIOBJ old_bmp = SelectObject(dc, bmp);
        HFONT font = CreateFontW(-(s[1] ? h * 7 / 10 : h * 9 / 10), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, FONT_FACE_TITLE);
        HGDIOBJ old = SelectObject(dc, font);
        int x0 = w, x1 = -1, y0 = h, y1 = -1;
        SetTextColor(dc, RGB(255, 255, 255));
        SetBkMode(dc, TRANSPARENT);
        SetTextAlign(dc, TA_CENTER | TA_TOP);
        {
            TEXTMETRICW tm;
            GetTextMetricsW(dc, &tm);
            TextOutA(dc, w / 2, (h - tm.tmHeight) / 2, s, lstrlenA(s));
        }
        GdiFlush();
        for (int i = 0; i < w * h; i++) /* the ink's own bounds, to centre it */
            if (px[i] & 0xFF) {
                x0 = min(x0, i % w), x1 = max(x1, i % w);
                y0 = min(y0, i / w), y1 = max(y1, i / w);
            }
        if (x1 >= 0) {
            int dx = (w - (x1 - x0 + 1)) / 2 - x0, dy = (h - (y1 - y0 + 1)) / 2 - y0;
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++)
                    cover[(y + dy) * w + x + dx] = (unsigned char)(px[y * w + x] & 0xFF);
        }
        SelectObject(dc, old);
        DeleteObject(font);
        SelectObject(dc, old_bmp);
    }
    if (bmp)
        DeleteObject(bmp);
    if (dc)
        DeleteDC(dc);
}

IDirect3DTexture9 *btnart_texture(IDirect3DDevice9 *dev, const DWORD *original)
{
    PadLook look = pads_look();
    unsigned id = btnkit_id(&look);
    IDirect3DTexture9 *stage = NULL, *t = NULL;
    D3DLOCKED_RECT lr;

    if (g_made && g_made_id == id) {
        IDirect3DTexture9_AddRef(g_made);
        return g_made;
    }
    fonts_load();
    if (SUCCEEDED(IDirect3DDevice9_CreateTexture(dev, BTNKIT_OUT, BTNKIT_OUT, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM,
                                                 &stage, NULL)) &&
        SUCCEEDED(IDirect3DTexture9_LockRect(stage, 0, &lr, NULL, 0))) {
        btnkit_build((const uint32_t *)original, (uint32_t *)lr.pBits, lr.Pitch / 4, &look, draw_text);
        IDirect3DTexture9_UnlockRect(stage, 0);
        if (SUCCEEDED(IDirect3DDevice9_CreateTexture(dev, BTNKIT_OUT, BTNKIT_OUT, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t,
                                                     NULL)) &&
            FAILED(IDirect3DDevice9_UpdateTexture(dev, (IDirect3DBaseTexture9 *)stage, (IDirect3DBaseTexture9 *)t))) {
            IDirect3DTexture9_Release(t);
            t = NULL;
        }
    }
    if (stage)
        IDirect3DTexture9_Release(stage);
    log_printf("buttons: the game's button pictures for controller kind %d%s\n", (int)look.kind, t ? "" : ": failed");
    if (t) {
        if (g_made)
            IDirect3DTexture9_Release(g_made);
        g_made = t;
        g_made_id = id;
        IDirect3DTexture9_AddRef(t); /* one for here, one for the caller */
    }
    return t;
}

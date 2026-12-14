/* ReJet's fonts: Barlow (SIL Open Font License, loader/res/fonts/OFL.txt), embedded in rejet.dll so the menu, the
 * HUD's words and setup look the same on every machine. Bahnschrift, used before, is a Windows font that Proton (the
 * Steam Deck) doesn't have, so its text came out in a wider fallback that overflowed its boxes (2026-12-14). */
#pragma once
#include <wchar.h>

/* Makes the three faces available to this process (once; private to ReJet, nothing is installed). Returns how
 * many loaded (3); if one is missing GDI falls back to a system face, as before. */
int fonts_load(void);

#define FONT_FACE_TITLE L"Barlow"                       /* with FW_BOLD: titles */
#define FONT_FACE_LABEL L"Barlow Condensed SemiBold"    /* rows and labels */
#define FONT_FACE_TEXT L"Barlow Medium"                 /* help, values, small text */

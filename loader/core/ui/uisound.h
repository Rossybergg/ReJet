/* The game's own menu sounds for ReJet's menu, read from the player's disc copy. docs/SUBSYSTEMS.md, "Sound". */
#pragma once
#include "audio/sfxbank.h"

typedef enum { UI_SOUND_MOVE, UI_SOUND_CHANGE, UI_SOUND_CHOOSE, UI_SOUND_BACK, UI_SOUNDS } UiSound;

void ui_sound(UiSound s);

/* Sound `index` of Media\Sounds\SE\<bank>, whose file stays in memory for good; 0 if it can't be read. */
int ui_sound_load(const wchar_t *bank, const unsigned *index, SfxWave *out, int count);

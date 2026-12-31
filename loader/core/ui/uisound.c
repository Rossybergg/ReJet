/* See uisound.h. */
#include "uisound.h"

#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

#include "audio/dsound.h"
#include "kernel.h"

int ui_sound_load(const wchar_t *bank, const unsigned *index, SfxWave *out, int count)
{
    WCHAR path[MAX_PATH];
    HANDLE h;
    DWORD size, got = 0;
    unsigned char *data = NULL;
    swprintf(path, MAX_PATH, L"%ls\\Media\\Sounds\\SE\\%ls", io_disc_dir(), bank);
    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    size = GetFileSize(h, NULL);
    if (size != INVALID_FILE_SIZE && size < (16u << 20) && (data = (unsigned char *)malloc(size)) != NULL)
        ReadFile(h, data, size, &got, NULL);
    CloseHandle(h);
    for (int i = 0; i < count; i++)
        if (!data || got != size || !sfxbank_find(data, got, index[i], &out[i])) {
            free(data);
            return 0;
        }
    return 1;
}

void ui_sound(UiSound s)
{
    /* se_sys.dat, as the game plays them on its title, file and map screens (matched from play, 2026-12-30) */
    static const unsigned index[UI_SOUNDS] = {3, 8, 0, 2};
    static SfxWave wave[UI_SOUNDS];
    static int state; /* 1 ready, -1 not there */
    if (!state) {
        state = ui_sound_load(L"se_sys.dat", index, wave, UI_SOUNDS) ? 1 : -1;
        log_printf("menu: sounds %s\n", state > 0 ? "ready" : "not found on the disc");
    }
    if (state > 0)
        dsound_play_ui(&wave[s]);
}

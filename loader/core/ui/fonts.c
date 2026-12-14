/* ReJet's embedded fonts (fonts.h). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "kernel.h"
#include "ui/fonts.h"

int fonts_load(void)
{
    static LONG done;
    static int loaded;
    static const WCHAR *const names[] = {L"FONT_BARLOW_BOLD", L"FONT_BARLOW_CONDENSED_SEMIBOLD", L"FONT_BARLOW_MEDIUM"};
    HMODULE self = NULL;
    if (InterlockedExchange(&done, 1))
        return loaded;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)(void *)fonts_load, &self);
    for (unsigned i = 0; i < sizeof names / sizeof *names; i++) {
        HRSRC res = self ? FindResourceW(self, names[i], (LPCWSTR)RT_RCDATA) : NULL;
        HGLOBAL mem = res ? LoadResource(self, res) : NULL;
        void *data = mem ? LockResource(mem) : NULL;
        DWORD count = 0;
        if (data && AddFontMemResourceEx(data, SizeofResource(self, res), NULL, &count) && count)
            loaded++;
        else
            log_printf("fonts: %ls didn't load; a system face is used instead\n", names[i]);
    }
    return loaded;
}

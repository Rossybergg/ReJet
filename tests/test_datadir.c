/* Where the saves live, and portable mode (loader/core/datadir.c, issue 12), in real folders under %TEMP%. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "test.h"
#include "datadir.h"

static WCHAR g_base[MAX_PATH];

static const WCHAR *at(const WCHAR *rel)
{
    static WCHAR p[4][MAX_PATH];
    static int i;
    i = (i + 1) & 3;
    swprintf(p[i], MAX_PATH, L"%ls\\%ls", g_base, rel);
    return p[i];
}

static void put(const WCHAR *rel, const char *text)
{
    DWORD n;
    HANDLE f = CreateFileW(at(rel), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    WriteFile(f, text, (DWORD)strlen(text), &n, NULL);
    CloseHandle(f);
}

static int holds(const WCHAR *rel, const char *text)
{
    char got[32] = {0};
    DWORD n = 0;
    HANDLE f = CreateFileW(at(rel), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    ReadFile(f, got, sizeof got - 1, &n, NULL);
    CloseHandle(f);
    return !strcmp(got, text);
}

static int there(const WCHAR *rel)
{
    return GetFileAttributesW(at(rel)) != INVALID_FILE_ATTRIBUTES;
}

static void clear(const WCHAR *dir) /* only ever the folder this test made */
{
    WCHAR p[MAX_PATH];
    WIN32_FIND_DATAW d;
    HANDLE h;
    swprintf(p, MAX_PATH, L"%ls\\*", dir);
    if ((h = FindFirstFileW(p, &d)) == INVALID_HANDLE_VALUE)
        return;
    do {
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L".."))
            continue;
        swprintf(p, MAX_PATH, L"%ls\\%ls", dir, d.cFileName);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            clear(p);
        else
            DeleteFileW(p);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    RemoveDirectoryW(dir);
}

#define SAVE L"hdd\\Partition1\\UDATA\\49470018\\save.dat"

void test_datadir(void)
{
    WCHAR out[MAX_PATH], tmp[MAX_PATH];
    static const WCHAR *const dirs[] = {L"app", L"app\\hdd", L"app\\hdd\\Partition1", L"app\\hdd\\Partition1\\UDATA",
                                        L"app\\hdd\\Partition1\\UDATA\\49470018", L"app\\graffiti", L"exe", L"new",
                                        L"blocked", L"none"};
    GetTempPathW(MAX_PATH, tmp);
    swprintf(g_base, MAX_PATH, L"%lsrejet-datadir-%lu", tmp, GetCurrentProcessId());
    CreateDirectoryW(g_base, NULL);
    for (int i = 0; i < (int)(sizeof dirs / sizeof *dirs); i++)
        CreateDirectoryW(at(dirs[i]), NULL);
    put(L"app\\" SAVE, "mine");
    put(L"app\\graffiti\\tag.png", "tag");
    put(L"app\\hdd\\Partition5.raw", "cache");

    /* no portable.txt: the usual folder, and nothing made beside ReJet.exe */
    CHECK(datadir_choose(at(L"exe"), at(L"app"), out, MAX_PATH) == DATADIR_USUAL);
    CHECK(!wcscmp(out, at(L"app")) && !there(L"exe\\data"));

    /* the first portable start brings the saves and graffiti, not the disk's cache; the originals stay */
    put(L"exe\\portable.txt", "");
    CHECK(datadir_choose(at(L"exe"), at(L"app"), out, MAX_PATH) == DATADIR_IMPORTED);
    CHECK(!wcscmp(out, at(L"exe\\data")));
    CHECK(holds(L"exe\\data\\" SAVE, "mine") && holds(L"exe\\data\\graffiti\\tag.png", "tag"));
    CHECK(!there(L"exe\\data\\hdd\\Partition5.raw") && !there(L"exe\\data\\hdd.copying"));
    CHECK(holds(L"app\\" SAVE, "mine"));

    /* from then on its own saves are never written over by the old ones */
    put(L"exe\\data\\" SAVE, "newer");
    CHECK(datadir_choose(at(L"exe"), at(L"app"), out, MAX_PATH) == DATADIR_PORTABLE);
    CHECK(holds(L"exe\\data\\" SAVE, "newer") && holds(L"app\\" SAVE, "mine"));

    /* the name Windows gives when it hides .txt, and nothing to bring along */
    put(L"new\\portable.txt.txt", "");
    CHECK(datadir_choose(at(L"new"), at(L"none"), out, MAX_PATH) == DATADIR_PORTABLE);
    CHECK(!wcscmp(out, at(L"new\\data")) && there(L"new\\data"));

    /* a folder that can't be made: the usual one, so the saves are still found */
    put(L"blocked\\portable.txt", "");
    put(L"blocked\\data", "a file in the way");
    CHECK(datadir_choose(at(L"blocked"), at(L"app"), out, MAX_PATH) == DATADIR_CANT_WRITE);
    CHECK(!wcscmp(out, at(L"app")));

    /* a copy that fails (a save held open by another program) is not played from, and works the next time */
    DeleteFileW(at(L"blocked\\data"));
    {
        HANDLE held = CreateFileW(at(L"app\\" SAVE), GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        CHECK(datadir_choose(at(L"blocked"), at(L"app"), out, MAX_PATH) == DATADIR_CANT_WRITE);
        CHECK(!wcscmp(out, at(L"app")) && !there(L"blocked\\data\\hdd"));
        CloseHandle(held);
    }
    CHECK(datadir_choose(at(L"blocked"), at(L"app"), out, MAX_PATH) == DATADIR_IMPORTED);
    CHECK(holds(L"blocked\\data\\" SAVE, "mine"));

    /* a release backs nothing up; a test version does, once, from before it was first run */
    CHECK(datadir_backup(at(L"app"), L"0.12.0") == 0 && !there(L"app\\save-backups"));
    CHECK(datadir_backup(at(L"app"), L"0.13.0-dev") == 1);
    CHECK(holds(L"app\\save-backups\\before-0.13.0-dev\\49470018\\save.dat", "mine"));
    CHECK(!there(L"app\\save-backups\\copying"));
    put(L"app\\" SAVE, "changed");
    CHECK(datadir_backup(at(L"app"), L"0.13.0-dev") == 0);
    CHECK(holds(L"app\\save-backups\\before-0.13.0-dev\\49470018\\save.dat", "mine"));
    CHECK(datadir_backup(at(L"app"), L"0.14.0-dev") == 1);
    CHECK(datadir_backup(at(L"none"), L"0.13.0-dev") == 0 && !there(L"none\\save-backups")); /* no saves yet */
    clear(g_base);
}

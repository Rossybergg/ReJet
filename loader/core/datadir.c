#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

#include "datadir.h"

static int exists(const WCHAR *path)
{
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

/* Windows hides .txt, so a player who types the whole name gets portable.txt.txt. */
static int asked_for(const WCHAR *exe_dir)
{
    static const WCHAR *const names[] = {L"portable.txt", L"portable.txt.txt", L"portable"};
    WCHAR path[MAX_PATH];
    for (int i = 0; i < 3; i++)
        if (swprintf(path, MAX_PATH, L"%ls\\%ls", exe_dir, names[i]) > 0 && exists(path))
            return 1;
    return 0;
}

static int can_write(const WCHAR *dir)
{
    WCHAR path[MAX_PATH];
    HANDLE f;
    if (swprintf(path, MAX_PATH, L"%ls\\.rejet-write-test", dir) < 0)
        return 0;
    f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
                    NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    CloseHandle(f);
    return 1;
}

/* Copies a folder and all in it over `to`. 1 also when there is no `from`. */
static int copy_tree(const WCHAR *from, const WCHAR *to)
{
    WCHAR a[MAX_PATH], b[MAX_PATH];
    WIN32_FIND_DATAW d;
    HANDLE h;
    int ok = 1;
    if (!exists(from))
        return 1;
    if (!CreateDirectoryW(to, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return 0;
    if (swprintf(a, MAX_PATH, L"%ls\\*", from) < 0)
        return 0;
    if ((h = FindFirstFileW(a, &d)) == INVALID_HANDLE_VALUE)
        return 0;
    do {
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L".."))
            continue;
        if (swprintf(a, MAX_PATH, L"%ls\\%ls", from, d.cFileName) < 0 ||
            swprintf(b, MAX_PATH, L"%ls\\%ls", to, d.cFileName) < 0)
            ok = 0;
        else
            ok = d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? copy_tree(a, b) : CopyFileW(a, b, FALSE);
    } while (ok && FindNextFileW(h, &d));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES)
        ok = 0;
    FindClose(h);
    return ok;
}

/* The first portable start brings the player's saves and graffiti along; the originals stay. They are copied under
 * another name and renamed last, so a copy that stops half way is made again, never played from.
 * 1: copied, 0: nothing to copy, -1: failed. */
static int import(const WCHAR *usual, const WCHAR *data)
{
    WCHAR from[MAX_PATH], to[MAX_PATH], hdd[MAX_PATH], part[MAX_PATH];
    int any;
    if (swprintf(hdd, MAX_PATH, L"%ls\\hdd", data) < 0 || swprintf(part, MAX_PATH, L"%ls\\hdd.copying", data) < 0 ||
        swprintf(from, MAX_PATH, L"%ls\\graffiti", usual) < 0 || swprintf(to, MAX_PATH, L"%ls\\graffiti", data) < 0)
        return -1;
    if (exists(hdd))
        return 0;
    any = exists(from);
    if (!copy_tree(from, to))
        return -1;
    if (swprintf(from, MAX_PATH, L"%ls\\hdd\\Partition1\\UDATA", usual) < 0)
        return -1;
    if (!exists(from))
        return any;
    if (!CreateDirectoryW(part, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return -1;
    if (swprintf(to, MAX_PATH, L"%ls\\Partition1", part) < 0 ||
        (!CreateDirectoryW(to, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) ||
        swprintf(to, MAX_PATH, L"%ls\\Partition1\\UDATA", part) < 0 || !copy_tree(from, to) || !MoveFileW(part, hdd))
        return -1;
    return 1;
}

DataDirResult datadir_choose(const wchar_t *exe_dir, const wchar_t *usual, wchar_t *out, unsigned cap)
{
    DataDirResult result = DATADIR_USUAL;
    if (asked_for(exe_dir)) {
        int copied = -1;
        if (swprintf(out, cap, L"%ls\\data", exe_dir) > 0) {
            CreateDirectoryW(out, NULL);
            if (can_write(out))
                copied = import(usual, out);
        }
        if (copied >= 0)
            return copied ? DATADIR_IMPORTED : DATADIR_PORTABLE;
        result = DATADIR_CANT_WRITE;
    }
    wcscpy_s(out, cap, usual);
    CreateDirectoryW(out, NULL);
    return result;
}

int datadir_backup(const wchar_t *data, const wchar_t *version)
{
    WCHAR from[MAX_PATH], dir[MAX_PATH], part[MAX_PATH], done[MAX_PATH];
    if (!wcschr(version, L'-'))
        return 0;
    if (swprintf(from, MAX_PATH, L"%ls\\hdd\\Partition1\\UDATA", data) < 0 ||
        swprintf(dir, MAX_PATH, L"%ls\\save-backups", data) < 0 ||
        swprintf(part, MAX_PATH, L"%ls\\copying", dir) < 0 ||
        swprintf(done, MAX_PATH, L"%ls\\before-%ls", dir, version) < 0)
        return -1;
    if (exists(done) || !exists(from))
        return 0;
    if (!CreateDirectoryW(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return -1;
    return copy_tree(from, part) && MoveFileW(part, done) ? 1 : -1; /* as import: renamed once it's whole */
}

static WCHAR g_dir[MAX_PATH];
static DataDirResult g_result;

const wchar_t *datadir(void)
{
    if (!g_dir[0]) {
        WCHAR exe[MAX_PATH] = L"", local[MAX_PATH] = L"", usual[MAX_PATH], *slash;
        GetModuleFileNameW(NULL, exe, MAX_PATH);
        if ((slash = wcsrchr(exe, L'\\')) != NULL)
            *slash = 0;
        GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH - 8);
        swprintf(usual, MAX_PATH, L"%ls\\rejet", local);
        g_result = datadir_choose(exe, usual, g_dir, MAX_PATH);
    }
    return g_dir;
}

DataDirResult datadir_result(void)
{
    datadir();
    return g_result;
}

int datadir_portable(void)
{
    DataDirResult r = datadir_result();
    return r == DATADIR_PORTABLE || r == DATADIR_IMPORTED;
}

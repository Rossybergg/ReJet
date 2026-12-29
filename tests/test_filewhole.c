/* Files written whole or not at all (loader/core/filewhole.c). */
#include <windows.h>
#include <string.h>

#include "test.h"
#include "filewhole.h"

static int holds(const WCHAR *path, const char *text)
{
    char got[64] = {0};
    DWORD n = 0;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    ReadFile(f, got, sizeof got - 1, &n, NULL);
    CloseHandle(f);
    return n == strlen(text) && !strcmp(got, text);
}

void test_filewhole(void)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH], tmp[MAX_PATH + 16], deep[400];
    HANDLE f;
    GetTempPathW(MAX_PATH, dir);
    CHECK(GetTempFileNameW(dir, L"rjt", 0, path) != 0); /* makes it, empty */
    wcscpy_s(tmp, MAX_PATH + 16, path);
    wcscat_s(tmp, MAX_PATH + 16, L".rejet-new");

    CHECK(file_write_whole(path, "first, the longer one", 21));
    CHECK(holds(path, "first, the longer one"));
    CHECK(file_write_whole(path, "second", 6)); /* over a longer file: nothing of it is left */
    CHECK(holds(path, "second"));
    CHECK(GetFileAttributesW(tmp) == INVALID_FILE_ATTRIBUTES);

    /* it can't be replaced while another program holds it open: the old one stays, the temporary one goes */
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    CHECK(!file_write_whole(path, "third", 5));
    CloseHandle(f);
    CHECK(holds(path, "second"));
    CHECK(GetFileAttributesW(tmp) == INVALID_FILE_ATTRIBUTES);
    DeleteFileW(path);

    CHECK(file_write_whole(path, "new", 3)); /* no file before */
    CHECK(holds(path, "new"));
    DeleteFileW(path);

    for (int i = 0; i < 399; i++)
        deep[i] = L'a';
    deep[399] = 0;
    CHECK(!file_write_whole(deep, "x", 1));
}

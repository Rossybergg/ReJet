/* Whole-file writes (filewhole.h): achievements, graffiti designs. Tested by tests/test_filewhole.c. */
#include "filewhole.h"

#include <windows.h>

int file_write_whole(const wchar_t *path, const void *buf, size_t len)
{
    WCHAR tmp[MAX_PATH];
    HANDLE f;
    DWORD put = 0, error;
    int ok;
    if (wcslen(path) + 11 > MAX_PATH) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return 0;
    }
    wcscpy_s(tmp, MAX_PATH, path);
    wcscat_s(tmp, MAX_PATH, L".rejet-new");
    f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    ok = WriteFile(f, buf, (DWORD)len, &put, NULL) && put == (DWORD)len && FlushFileBuffers(f);
    error = GetLastError();
    CloseHandle(f);
    if (ok) {
        ok = MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        error = GetLastError();
    }
    if (!ok) {
        DeleteFileW(tmp);
        SetLastError(error);
    }
    return ok;
}

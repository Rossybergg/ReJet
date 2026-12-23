/* Files written whole or not at all (filewhole.c). */
#pragma once
#include <stddef.h>
#include <wchar.h>

/* Writes through a temporary file beside it, so a crash, a full disk or a power cut leaves the old file whole.
 * 0 if it couldn't: the old file is as it was, and GetLastError() says why. */
int file_write_whole(const wchar_t *path, const void *buf, size_t len);

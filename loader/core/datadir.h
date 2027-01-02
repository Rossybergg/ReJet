/* Where ReJet keeps what isn't a setting: the Xbox's hard disk (the saves), the shader cache and the custom graffiti.
 * Usually %LOCALAPPDATA%\rejet, shared by every ReJet version. Portable (issue 12): `data` beside ReJet.exe, when a
 * file called portable.txt is there, so the whole install moves by moving its folder. */
#pragma once
#include <wchar.h>

typedef enum DataDirResult {
    DATADIR_USUAL,
    DATADIR_PORTABLE,
    DATADIR_IMPORTED,  /* portable, for the first time: the saves and graffiti in `usual` were copied in */
    DATADIR_CANT_WRITE /* portable was asked for but can't be: the usual folder, so nothing is lost */
} DataDirResult;

/* Picks and makes the folder. `exe_dir`: ReJet.exe's; `usual`: %LOCALAPPDATA%\rejet. No trailing backslashes. */
DataDirResult datadir_choose(const wchar_t *exe_dir, const wchar_t *usual, wchar_t *out, unsigned cap);

/* The folder for this run, chosen on the first call (loader.c, before anything uses it). */
const wchar_t *datadir(void);
DataDirResult datadir_result(void);
int datadir_portable(void);

/* Before a test version's (0.13.0-dev: a nightly) first run, copies the saves to save-backups\before-<version> in
 * `data`: everyone's versions share the saves, so there is a set from before it to go back to. Once per version, and
 * nothing for a release. 1: copied, 0: nothing to do, -1: failed. */
int datadir_backup(const wchar_t *data, const wchar_t *version);

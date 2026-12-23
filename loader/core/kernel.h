/* Kernel import table shared by the generated stubs and the loader. */
#pragma once
#include <wchar.h>

#define KERNEL_DATA_BLOCK 0x1000

typedef struct KernelImport {
    unsigned ordinal;
    const char *name;
    void *target;   /* implementation or stub, or backing block for a data export */
    void *traced;   /* same, wrapped to log every call (REJET_TRACE=1) */
    int is_data;
} KernelImport;

extern const KernelImport g_kernel_imports[];
extern const unsigned g_kernel_import_count;

/* Called by a generated stub when game code reaches a kernel function that has no
 * implementation yet. Logs ordinal, caller and stack arguments, then ends the process. */
__declspec(noreturn) void kernel_unimplemented(unsigned ordinal, void *caller, void *stack);

void log_printf(const char *fmt, ...);

/* Saving blocked for the rest of the session (the debug menu, once a tool is used): opens that would change the saves
 * (ui/debugkit.c, debugkit_blocks_save) are refused as access denied. Reading saves still works. */
void io_block_saves(void);
int io_saves_blocked(void);
/* The game's disc folder on the PC (D:). */
const wchar_t *io_disc_dir(void);
/* The game's save folder on the PC (E:\UDATA), with a trailing backslash. */
const wchar_t *io_udata_dir(void);

/* loader_exit codes for a crash; it then shows the player a message. 0 to 2: a normal end, or one that said why. */
#define EXIT_KERNEL 3 /* a kernel function ReJet doesn't have */
#define EXIT_GAME 4   /* a fault in the game's code */
#define EXIT_HOST 5   /* a fault in ReJet's, Windows' or the driver's, or the game's own stop (KeBugCheck) */

/* Ends the process at once, with the game's threads still running: the log is closed first and
 * no DLL is unloaded under them (ExitProcess did that under Proton, and the game thread then
 * crashed in freed code on every quit, issue 2). The log and the game's files are already
 * written to the OS. */
__declspec(noreturn) void loader_exit(unsigned code);
/* The next loader_exit starts a new ReJet first (the ReJet menu's Restart: back to the title). */
void loader_request_restart(void);

/* Logs one kernel call from a generated trace wrapper. */
void ktrace_call(const char *name, void *caller, int has_result, unsigned long long result);

/* Logs likely return addresses into XBE code found on the stack from `stack` upwards. */
void log_backtrace(const void *stack, unsigned depth);
